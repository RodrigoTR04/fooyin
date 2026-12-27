/*
 * Fooyin
 * Copyright © 2026, Luke Taylor <luket@pm.me>
 *
 * Fooyin is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Fooyin is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Fooyin.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "coverindex.h"

#include <core/engine/audioloader.h>

#include <QBuffer>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_set>

Q_LOGGING_CATEGORY(LIB_BROWSER, "fy.librarybrowser")

using namespace Qt::StringLiterals;

namespace Fooyin::LibraryBrowser {
namespace {
constexpr quint32 IndexMagic      = 0x46594c42;
constexpr quint32 IndexVersion    = 1;
constexpr auto ThumbnailSize      = 512;
constexpr auto ThumbnailQuality   = 82;
constexpr auto ColourSampleSize   = 64;
constexpr auto PaletteSize        = 8;
constexpr auto ProgressIntervalMs = 250;

int workerCount()
{
    return std::clamp(QThread::idealThreadCount() - 2, 2, 8);
}

QString folderOf(const Track& track)
{
    return track.isInArchive() ? QFileInfo{track.archivePath()}.path() : track.path();
}

struct Sample
{
    std::array<uint8_t, 3> rgb;
};
} // namespace

struct CoverIndex::Folder
{
    std::mutex mutex;
    bool listed{false};
    int64_t modified{0};
    //! Lower-case names of images and lyrics to their real names.
    QHash<QString, QString> files;
    QString path;

    bool artRead{false};
    FileInfo art;
};

struct CoverIndex::Run
{
    std::atomic_bool cancelled{false};
    std::atomic_int active{0};
    TrackList tracks;

    std::mutex mutex;
    bool collected{false};
    std::condition_variable ready;
    std::deque<Track> queue;
    std::vector<Track> urgent;
    QSet<QString> remaining;
    QHash<QString, std::shared_ptr<Folder>> folders;
    QElapsedTimer sinceProgress;
};

CoverIndex::CoverIndex(std::shared_ptr<AudioLoader> audioLoader, QString cacheDir, QObject* parent)
    : QObject{parent}
    , m_audioLoader{std::move(audioLoader)}
    , m_cacheDir{std::move(cacheDir)}
{
    m_pool.setMaxThreadCount(workerCount());
    m_pool.setThreadPriority(QThread::LowPriority);
}

CoverIndex::~CoverIndex()
{
    stop();
    m_pool.waitForDone();
}

QString CoverIndex::thumbnailPath(const QString& hash) const
{
    return m_cacheDir + u"/covers/"_s + hash + u".jpg"_s;
}

void CoverIndex::load()
{
    const std::scoped_lock lock{m_mutex};
    if(std::exchange(m_loaded, true)) {
        return;
    }

    QDir{}.mkpath(m_cacheDir + u"/covers"_s);

    QFile file{m_cacheDir + u"/index"_s};
    if(!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray data = file.readAll();
    QDataStream stream{data};
    stream.setVersion(QDataStream::Qt_6_4);

    quint32 magic{0};
    quint32 version{0};
    stream >> magic >> version;
    if(magic != IndexMagic || version != IndexVersion) {
        return;
    }

    // The cache can be emptied behind our back
    QSet<QString> thumbnails;
    QDirIterator it{m_cacheDir + u"/covers"_s, {u"*.jpg"_s}, QDir::Files};
    while(it.hasNext()) {
        it.next();
        thumbnails.insert(it.fileInfo().completeBaseName());
    }

    qint32 count{0};
    stream >> count;
    for(qint32 i{0}; i < count && stream.status() == QDataStream::Ok; ++i) {
        QString hash;
        QRgb rgb{0};
        CoverColour colour;
        QSize size;
        stream >> hash >> rgb >> colour.key >> size;
        colour.colour = QColor::fromRgb(rgb);
        if(thumbnails.contains(hash)) {
            m_colours.insert(hash, colour);
            m_sizes.insert(hash, size);
        }
    }

    stream >> count;
    m_entries.reserve(std::clamp(count, 0, 1000000));
    for(qint32 i{0}; i < count && stream.status() == QDataStream::Ok; ++i) {
        QString path;
        Entry entry;
        quint64 modified{0};
        qint64 folderModified{0};
        quint8 source{0};
        stream >> path >> modified >> folderModified >> source >> entry.info.hasLrc >> entry.info.hash
            >> entry.info.bytes;
        entry.modified       = modified;
        entry.folderModified = folderModified;
        entry.info.source    = static_cast<FileInfo::Source>(source);
        entry.info.known     = true;
        if(!entry.info.hash.isEmpty()) {
            const auto colour = m_colours.constFind(entry.info.hash);
            if(colour == m_colours.cend()) {
                continue;
            }
            // Equal hashes share one string
            entry.info.hash   = colour.key();
            const QSize size  = m_sizes.value(entry.info.hash);
            entry.info.width  = size.width();
            entry.info.height = size.height();
        }
        m_entries.insert(path, entry);
    }

    if(stream.status() != QDataStream::Ok) {
        qCWarning(LIB_BROWSER) << "The cover index is damaged and will be made again";
        m_entries.clear();
    }
}

void CoverIndex::save(const Run& run)
{
    QByteArray data;
    QDataStream stream{&data, QIODevice::WriteOnly};
    stream.setVersion(QDataStream::Qt_6_4);
    stream << IndexMagic << IndexVersion;

    {
        const std::scoped_lock lock{m_mutex};
        if(!std::exchange(m_changed, false)) {
            return;
        }

        std::vector<std::pair<QString, const Entry*>> entries;
        QSet<QString> used;
        QSet<QString> seen;
        for(const Track& track : run.tracks) {
            const QString path = track.filepath();
            const auto it      = m_entries.constFind(path);
            if(it != m_entries.cend() && !seen.contains(path)) {
                seen.insert(path);
                entries.emplace_back(path, &it.value());
                if(!it->info.hash.isEmpty()) {
                    used.insert(it->info.hash);
                }
            }
        }

        stream << static_cast<qint32>(used.size());
        for(const QString& hash : std::as_const(used)) {
            const CoverColour colour = m_colours.value(hash);
            stream << hash << colour.colour.rgb() << colour.key << m_sizes.value(hash);
        }
        stream << static_cast<qint32>(entries.size());
        for(const auto& [path, entry] : entries) {
            stream << path << static_cast<quint64>(entry->modified) << static_cast<qint64>(entry->folderModified)
                   << static_cast<quint8>(entry->info.source) << entry->info.hasLrc << entry->info.hash
                   << entry->info.bytes;
        }
    }

    QSaveFile file{m_cacheDir + u"/index"_s};
    if(!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        qCWarning(LIB_BROWSER) << "Could not save the cover index:" << file.errorString();
    }
}

FileInfo CoverIndex::fileInfo(const Track& track) const
{
    const std::scoped_lock lock{m_mutex};
    const auto it = m_entries.constFind(track.filepath());
    if(it == m_entries.cend() || it->modified != track.modifiedTime()) {
        return {};
    }
    return it->info;
}

CoverColour CoverIndex::colour(const QString& hash) const
{
    const std::scoped_lock lock{m_mutex};
    return m_colours.value(hash);
}

void CoverIndex::forget(const QString& hash)
{
    const std::scoped_lock lock{m_mutex};
    m_colours.remove(hash);
    m_sizes.remove(hash);
    m_entries.removeIf([&hash](const auto& entry) { return entry->info.hash == hash; });
    m_changed = true;
}

void CoverIndex::update(const TrackList& tracks)
{
    stop();

    auto run    = std::make_shared<Run>();
    run->tracks = tracks;
    run->sinceProgress.start();
    m_run = run;

    const int workers = m_pool.maxThreadCount();
    run->active       = workers;
    for(int i{0}; i < workers; ++i) {
        m_pool.start([this, run, i]() {
            if(i == 0) {
                load();
                collect(*run);
            }
            work(run);
        });
    }
}

void CoverIndex::prioritise(const TrackList& tracks)
{
    if(!m_run || !isRunning()) {
        return;
    }
    const std::scoped_lock lock{m_run->mutex};
    m_run->urgent.assign(tracks.crbegin(), tracks.crend());
}

bool CoverIndex::isRunning() const
{
    return m_run && m_run->active > 0;
}

void CoverIndex::stop()
{
    if(m_run) {
        m_run->cancelled = true;
        m_run->ready.notify_all();
        m_run.reset();
    }
}

void CoverIndex::collect(Run& run)
{
    // Look at folders instead of files, there are far fewer of them
    QHash<QString, int64_t> modified;
    std::deque<Track> queue;
    QSet<QString> remaining;

    for(const Track& track : run.tracks) {
        if(run.cancelled) {
            break;
        }
        const QString path   = track.filepath();
        const QString folder = folderOf(track);

        auto folderTime = modified.constFind(folder);
        if(folderTime == modified.cend()) {
            const QFileInfo info{folder};
            folderTime = modified.insert(folder, info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0);
        }

        bool upToDate{false};
        {
            const std::scoped_lock lock{m_mutex};
            const auto entry = m_entries.constFind(path);
            upToDate         = entry != m_entries.cend() && entry->modified == track.modifiedTime()
                            && entry->folderModified == folderTime.value();
        }
        if(!upToDate && !remaining.contains(path)) {
            remaining.insert(path);
            queue.push_back(track);
        }
    }

    const std::scoped_lock lock{run.mutex};
    run.queue     = std::move(queue);
    run.remaining = std::move(remaining);
    run.collected = true;
    run.ready.notify_all();
}

bool CoverIndex::nextTrack(Run& run, Track& track)
{
    std::unique_lock lock{run.mutex};
    run.ready.wait(lock, [&run]() { return run.collected || run.cancelled; });

    while(!run.cancelled) {
        if(!run.urgent.empty()) {
            track = std::move(run.urgent.back());
            run.urgent.pop_back();
        }
        else if(!run.queue.empty()) {
            track = std::move(run.queue.front());
            run.queue.pop_front();
        }
        else {
            return false;
        }
        if(run.remaining.remove(track.filepath())) {
            return true;
        }
    }
    return false;
}

void CoverIndex::work(const std::shared_ptr<Run>& run)
{
    Track track;
    while(nextTrack(*run, track)) {
        readTrack(*run, track);
        notifyProgress(*run);
    }

    if(--run->active == 0) {
        save(*run);
        if(!run->cancelled) {
            Q_EMIT finished();
        }
    }
}

void CoverIndex::notifyProgress(Run& run)
{
    {
        const std::scoped_lock lock{run.mutex};
        if(run.sinceProgress.elapsed() < ProgressIntervalMs) {
            return;
        }
        run.sinceProgress.restart();
    }
    Q_EMIT progressed();
}

std::shared_ptr<CoverIndex::Folder> CoverIndex::folder(Run& run, const QString& path) const
{
    std::shared_ptr<Folder> folder;
    {
        const std::scoped_lock lock{run.mutex};
        auto& entry = run.folders[path];
        if(!entry) {
            entry = std::make_shared<Folder>();
        }
        folder = entry;
    }

    const std::scoped_lock lock{folder->mutex};
    if(!std::exchange(folder->listed, true)) {
        const QFileInfo info{path};
        folder->path     = path;
        folder->modified = info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0;
        QDirIterator it{path, {u"*.jpg"_s, u"*.jpeg"_s, u"*.png"_s, u"*.webp"_s, u"*.lrc"_s}, QDir::Files};
        while(it.hasNext()) {
            it.next();
            const QString name = it.fileName();
            folder->files.insert(name.toLower(), name);
        }
    }
    return folder;
}

QString CoverIndex::folderArt(const Folder& folder)
{
    for(const auto stem : {"cover"_L1, "folder"_L1, "front"_L1, "album"_L1, "albumart"_L1, "artwork"_L1}) {
        for(const auto extension : {".jpg"_L1, ".jpeg"_L1, ".png"_L1, ".webp"_L1}) {
            const auto it = folder.files.constFind(QString{stem} + extension);
            if(it != folder.files.cend()) {
                return folder.path + u'/' + it.value();
            }
        }
    }
    return {};
}

void CoverIndex::readTrack(Run& run, const Track& track)
{
    static const QRegularExpression discFolder{uR"(^(cd|disc|disk|vol(ume)?)[\s._-]*\d+\b)"_s,
                                               QRegularExpression::CaseInsensitiveOption};

    Entry entry;
    entry.modified   = track.modifiedTime();
    entry.info.known = true;

    const auto dir       = folder(run, folderOf(track));
    entry.folderModified = dir->modified;
    entry.info.hasLrc    = dir->files.contains(QFileInfo{track.filename()}.fileName().toLower() + ".lrc"_L1);

    QByteArray data = m_audioLoader->readTrackCover(track, Track::Cover::Front);
    if(!data.isEmpty()) {
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
        if(const QSize size = addImage(data, hash); size.isValid()) {
            entry.info.source = FileInfo::Source::Embedded;
            entry.info.hash   = hash;
            entry.info.bytes  = data.size();
            entry.info.width  = size.width();
            entry.info.height = size.height();
        }
    }
    else {
        auto artDir = dir;
        if(folderArt(*artDir).isEmpty() && discFolder.match(QFileInfo{dir->path}.fileName()).hasMatch()) {
            artDir = folder(run, QFileInfo{dir->path}.path());
        }

        const std::scoped_lock lock{artDir->mutex};
        if(!std::exchange(artDir->artRead, true)) {
            QFile file{folderArt(*artDir)};
            if(!file.fileName().isEmpty() && file.open(QIODevice::ReadOnly)) {
                data = file.readAll();
                const QString hash
                    = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
                if(const QSize size = addImage(data, hash); size.isValid()) {
                    artDir->art.source = FileInfo::Source::Folder;
                    artDir->art.hash   = hash;
                    artDir->art.bytes  = data.size();
                    artDir->art.width  = size.width();
                    artDir->art.height = size.height();
                }
            }
        }
        const bool hasLrc = entry.info.hasLrc;
        entry.info        = artDir->art;
        entry.info.known  = true;
        entry.info.hasLrc = hasLrc;
    }

    const std::scoped_lock lock{m_mutex};
    m_entries.insert(track.filepath(), entry);
    m_changed = true;
}

QSize CoverIndex::addImage(const QByteArray& data, const QString& hash)
{
    {
        // Tracks of an album are read at the same time and usually carry the same image
        std::unique_lock lock{m_mutex};
        m_made.wait(lock, [this, &hash]() { return !m_making.contains(hash); });
        if(const auto it = m_sizes.constFind(hash); it != m_sizes.cend()) {
            return it.value();
        }
        m_making.insert(hash);
    }

    QBuffer buffer;
    buffer.setData(data);
    QImageReader reader{&buffer};
    reader.setDecideFormatFromContent(true);

    QSize size = reader.size();
    if(size.isValid() && std::max(size.width(), size.height()) > ThumbnailSize) {
        reader.setScaledSize(size.scaled(ThumbnailSize, ThumbnailSize, Qt::KeepAspectRatio).expandedTo({1, 1}));
    }
    QImage image = reader.read();
    if(!size.isValid()) {
        size = image.size();
    }

    bool saved{false};
    CoverColour colour;
    if(!image.isNull()) {
        if(std::max(image.width(), image.height()) > ThumbnailSize) {
            image = image.scaled(ThumbnailSize, ThumbnailSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        image  = image.convertToFormat(QImage::Format_RGB32);
        colour = dominantColour(image);

        // Not a QSaveFile, which waits for the disk every time. An incomplete file is noticed when it's loaded.
        const QString path      = thumbnailPath(hash);
        const QString temporary = path + u".tmp"_s;
        if(image.save(temporary, "JPG", ThumbnailQuality)) {
            QFile::remove(path);
            saved = QFile::rename(temporary, path);
        }
        if(!saved) {
            qCWarning(LIB_BROWSER) << "Could not save the thumbnail" << path;
        }
    }

    {
        const std::scoped_lock lock{m_mutex};
        if(saved) {
            m_colours.insert(hash, colour);
            m_sizes.insert(hash, size);
        }
        m_making.remove(hash);
    }
    m_made.notify_all();

    return saved ? size : QSize{};
}

CoverColour CoverIndex::dominantColour(const QImage& cover)
{
    const QImage image = cover.scaled(ColourSampleSize, ColourSampleSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGB32);
    if(image.isNull()) {
        return {};
    }

    std::vector<Sample> samples;
    samples.reserve(static_cast<size_t>(image.width()) * static_cast<size_t>(image.height()));
    for(int y{0}; y < image.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for(int x{0}; x < image.width(); ++x) {
            samples.push_back({{static_cast<uint8_t>(qRed(line[x])), static_cast<uint8_t>(qGreen(line[x])),
                                static_cast<uint8_t>(qBlue(line[x]))}});
        }
    }

    // Median cut: keep halving the fullest box along its longest side
    using Box = std::pair<size_t, size_t>;
    std::vector<Box> boxes{{0, samples.size()}};
    std::vector<Box> done;

    while(!boxes.empty() && boxes.size() + done.size() < PaletteSize) {
        const auto largest = std::ranges::max_element(boxes, {}, [](const Box& box) { return box.second - box.first; });
        const auto [begin, end] = *largest;
        boxes.erase(largest);

        std::array<uint8_t, 3> low{255, 255, 255};
        std::array<uint8_t, 3> high{0, 0, 0};
        for(size_t i{begin}; i < end; ++i) {
            for(size_t c{0}; c < 3; ++c) {
                low[c]  = std::min(low[c], samples[i].rgb[c]);
                high[c] = std::max(high[c], samples[i].rgb[c]);
            }
        }
        size_t axis{0};
        for(size_t c{1}; c < 3; ++c) {
            if(high[c] - low[c] > high[axis] - low[axis]) {
                axis = c;
            }
        }
        if(high[axis] == low[axis]) {
            done.emplace_back(begin, end);
            continue;
        }

        const auto first = samples.begin() + static_cast<std::ptrdiff_t>(begin);
        const auto last  = samples.begin() + static_cast<std::ptrdiff_t>(end);
        const auto value = [axis](const Sample& sample) {
            return sample.rgb[axis];
        };
        const auto middle = first + (last - first) / 2;
        std::ranges::nth_element(first, middle, last, {}, value);

        // Equal values stay together
        const uint8_t pivot = value(*middle);
        auto split          = std::partition(first, last, [&](const Sample& sample) { return value(sample) < pivot; });
        if(split == first) {
            split = std::partition(first, last, [&](const Sample& sample) { return value(sample) <= pivot; });
        }
        const auto cut = static_cast<size_t>(split - samples.begin());
        boxes.emplace_back(begin, cut);
        boxes.emplace_back(cut, end);
    }
    boxes.insert(boxes.end(), done.cbegin(), done.cend());

    CoverColour best;
    double bestScore{-1.0};
    for(const auto& [begin, end] : boxes) {
        std::array<double, 3> sum{};
        for(size_t i{begin}; i < end; ++i) {
            for(size_t c{0}; c < 3; ++c) {
                sum[c] += samples[i].rgb[c];
            }
        }
        const auto count = static_cast<double>(end - begin);
        const QColor colour{static_cast<int>(std::lround(sum[0] / count)),
                            static_cast<int>(std::lround(sum[1] / count)),
                            static_cast<int>(std::lround(sum[2] / count))};

        const double saturation = colour.hslSaturationF();
        const double lightness  = colour.lightnessF();
        const double score      = count / static_cast<double>(samples.size()) * (0.15 + saturation)
                                * std::max(0.05, 1.0 - std::abs(lightness - 0.5) * 1.6);
        if(score > bestScore) {
            bestScore   = score;
            best.colour = colour;
            best.key    = saturation < 0.12 ? lightness : 10.0 + std::max(0.0F, colour.hslHueF()) * 360.0 + lightness;
        }
    }
    return best;
}
} // namespace Fooyin::LibraryBrowser

#include "moc_coverindex.cpp"
