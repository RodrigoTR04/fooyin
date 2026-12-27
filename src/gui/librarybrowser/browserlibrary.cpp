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

#include "browserlibrary.h"

#include <QByteArrayMatcher>
#include <QCollator>
#include <QHash>
#include <QRegularExpression>

#include <algorithm>
#include <map>
#include <numeric>
#include <ranges>
#include <unordered_map>

using namespace Qt::StringLiterals;

namespace Fooyin::LibraryBrowser {
namespace {
constexpr auto Separator        = "; "_L1;
constexpr auto MinCoverSize     = 500;
constexpr auto LastTrackNumber  = 10000;
constexpr auto FolderLayoutPart = 0.6;

//! Counts values and remembers the order they were first seen in, which decides ties.
template <typename Key>
class Counter
{
public:
    void add(const Key& key)
    {
        const auto it = m_index.constFind(key);
        if(it != m_index.cend()) {
            ++m_counts[static_cast<size_t>(it.value())].second;
            return;
        }
        m_index.insert(key, static_cast<int>(m_counts.size()));
        m_counts.emplace_back(key, 1);
    }

    [[nodiscard]] bool empty() const
    {
        return m_counts.empty();
    }

    [[nodiscard]] size_t size() const
    {
        return m_counts.size();
    }

    [[nodiscard]] std::pair<Key, int> top() const
    {
        std::pair<Key, int> best{};
        for(const auto& entry : m_counts) {
            if(entry.second > best.second) {
                best = entry;
            }
        }
        return best;
    }

    [[nodiscard]] std::vector<std::pair<Key, int>> sorted() const
    {
        auto counts = m_counts;
        std::ranges::stable_sort(counts, std::ranges::greater{}, &std::pair<Key, int>::second);
        return counts;
    }

private:
    QHash<Key, int> m_index;
    std::vector<std::pair<Key, int>> m_counts;
};

//! Per-track values only needed while grouping.
struct Draft
{
    TrackRow row;
    QString albumArtist;
    QString copyright;
    QString publisher;
    QString composer;
    QString filename;
    QStringList genreNames;
    QStringList folder;
    QString fullFolder;
    int source{0};
};

struct AlbumDraft
{
    int source{0};
    QStringList folder;
    QString artist;
    bool split{false};
    std::vector<int> tracks;

    QString artistKey;
    QString folderKey;
};

int leadingNumber(const QString& text)
{
    qsizetype i{0};
    while(i < text.size() && text.at(i).isSpace()) {
        ++i;
    }
    int number{0};
    for(; i < text.size() && text.at(i).isDigit() && number < 100000000; ++i) {
        number = number * 10 + text.at(i).digitValue();
    }
    return number;
}

QString joined(const QStringList& values)
{
    if(values.size() == 1) {
        return values.front().trimmed();
    }
    QStringList cleaned;
    for(const QString& value : values) {
        if(const QString trimmed = value.trimmed(); !trimmed.isEmpty()) {
            cleaned.append(trimmed);
        }
    }
    return cleaned.join(Separator);
}

QString normalised(const QString& text)
{
    return text.toLower().simplified();
}

QString primaryArtist(const QString& artist)
{
    return normalised(artist.section(u';', 0, 0));
}

bool isDiscFolder(const QString& name)
{
    static const QRegularExpression regex{uR"(^(cd|disc|disk|vol(ume)?)[\s._-]*\d+\b)"_s,
                                          QRegularExpression::CaseInsensitiveOption};
    return regex.match(name).hasMatch();
}

QStringList albumFolder(const QString& folder)
{
    QStringList parts = folder.split(u'/', Qt::SkipEmptyParts);
    if(parts.size() > 1 && isDiscFolder(parts.back())) {
        parts.removeLast();
    }
    return parts;
}

struct ExtraFields
{
    QString bpm;
    QString copyright;
    std::array<QString, 3> publisher;
    bool musicBrainz{false};
    bool lyrics{false};
    bool synced{false};
};

ExtraFields readExtraTags(const Track& track)
{
    ExtraFields fields;

    // One pass over the tags, looking each one up would copy the whole map every time
    const auto tags = track.extraTags();
    QString lyrics;
    int lyricsPriority{99};

    for(const auto& [key, values] : tags) {
        if(values.isEmpty() || key.isEmpty()) {
            continue;
        }
        switch(key.front().unicode()) {
            case 'B':
                if(key == "BPM"_L1) {
                    fields.bpm = values.front();
                }
                break;
            case 'C':
                if(key == "COPYRIGHT"_L1) {
                    fields.copyright = joined(values);
                }
                break;
            case 'L':
                if(key == "LABEL"_L1) {
                    fields.publisher[0] = joined(values);
                }
                break;
            case 'M':
                if(key == "MUSICBRAINZ_RELEASETRACKID"_L1 || key == "MUSICBRAINZ_TRACKID"_L1) {
                    fields.musicBrainz = true;
                }
                break;
            case 'O':
                if(key == "ORGANIZATION"_L1) {
                    fields.publisher[1] = joined(values);
                }
                break;
            case 'P':
                if(key == "PUBLISHER"_L1) {
                    fields.publisher[2] = joined(values);
                }
                break;
            default:
                break;
        }

        const int priority = key == "LYRICS"_L1                                        ? 0
                           : key.startsWith("LYRICS:"_L1)                              ? 1
                           : key == "UNSYNCEDLYRICS"_L1 || key == "UNSYNCED LYRICS"_L1 ? 2
                           : key == "SYNCEDLYRICS"_L1 || key == "SYNCED LYRICS"_L1     ? 3
                                                                                       : 99;
        if(priority < lyricsPriority && !values.front().trimmed().isEmpty()) {
            lyricsPriority = priority;
            lyrics         = values.front();
        }
    }

    fields.lyrics = !lyrics.isEmpty();
    fields.synced = fields.lyrics && hasTimestamps(lyrics);
    return fields;
}

Draft makeDraft(const Track& track, int source, const QString& root)
{
    Draft draft;
    TrackRow& row = draft.row;

    row.track  = track;
    row.artist = joined(track.artists());
    row.album  = track.album().trimmed();

    // Some files keep several genres in a single value
    const QStringList genres = track.genres().join(u';').split(u';');
    for(const QString& genre : genres) {
        if(const QString name = genre.trimmed(); !name.isEmpty() && !draft.genreNames.contains(name)) {
            draft.genreNames.append(name);
        }
    }
    row.genre = draft.genreNames.join(Separator);

    draft.source      = source;
    draft.albumArtist = joined(track.albumArtists());
    draft.composer    = joined(track.composers());
    draft.filename    = track.filenameExt();

    // Archives stand in for the folder their tracks would be in
    QString folder = track.isInArchive() ? track.archivePath() : track.path();
    if(!root.isEmpty() && folder.startsWith(root)) {
        folder.remove(0, root.size());
    }
    while(folder.startsWith(u'/')) {
        folder.remove(0, 1);
    }
    draft.fullFolder = folder;
    draft.folder     = albumFolder(folder);

    const ExtraFields extra = readExtraTags(track);
    draft.copyright         = extra.copyright;
    for(const QString& publisher : extra.publisher) {
        if(!publisher.isEmpty()) {
            draft.publisher = publisher;
            break;
        }
    }

    const QString title = track.title().trimmed();
    row.title           = title.isEmpty() ? track.filename() : title;
    row.trackNumber     = leadingNumber(track.trackNumber());
    row.discNumber      = leadingNumber(track.discNumber());
    row.discTotal       = leadingNumber(track.discTotal());
    row.year            = std::max(0, track.year());
    row.bpm             = leadingNumber(extra.bpm);
    row.bitrate         = std::max(0, track.bitrate());
    row.duration        = static_cast<double>(track.duration()) / 1000.0;
    row.hasLyrics       = extra.lyrics;
    row.lyricsSynced    = extra.synced;
    row.hasMusicBrainz  = extra.musicBrainz;

    const auto flagIf = [&row](bool applies, Flag flag) {
        if(applies) {
            row.flags |= flagBit(flag);
        }
    };
    flagIf(row.trackNumber == 0, Flag::NoTrackNumber);
    flagIf(row.hasLyrics && !row.lyricsSynced, Flag::UnsyncedLyrics);
    flagIf(!row.hasMusicBrainz, Flag::NoMusicBrainz);
    flagIf(row.bpm == 0, Flag::NoBpm);
    flagIf(draft.composer.isEmpty(), Flag::NoComposer);
    flagIf(draft.copyright.isEmpty(), Flag::NoCopyright);
    flagIf(draft.albumArtist.isEmpty(), Flag::NoAlbumArtist);
    flagIf(title.isEmpty(), Flag::NoTitle);
    flagIf(row.artist.isEmpty(), Flag::NoArtist);
    flagIf(row.album.isEmpty(), Flag::NoAlbum);
    flagIf(row.genre.isEmpty(), Flag::NoGenre);
    flagIf(row.year == 0, Flag::NoYear);

    return draft;
}

QString albumArtistOf(const std::vector<Draft>& drafts, const AlbumDraft& album, bool folderLayout)
{
    if(folderLayout && album.folder.size() == 2) {
        return album.folder.front();
    }

    Counter<QString> named;
    Counter<QString> artists;
    for(const int index : album.tracks) {
        const Draft& draft = drafts[static_cast<size_t>(index)];
        if(!draft.albumArtist.isEmpty()) {
            named.add(draft.albumArtist);
        }
        if(!draft.row.artist.isEmpty()) {
            artists.add(primaryArtist(draft.row.artist));
        }
    }

    if(!named.empty()) {
        return named.top().first;
    }
    if(!artists.empty()) {
        const auto [top, count] = artists.top();
        if(artists.size() > 1 && count < 0.6 * static_cast<double>(album.tracks.size())) {
            return u"Various Artists"_s;
        }
        Counter<QString> spellings;
        for(const int index : album.tracks) {
            const QString& artist = drafts[static_cast<size_t>(index)].row.artist;
            if(!artist.isEmpty() && primaryArtist(artist) == top) {
                spellings.add(artist);
            }
        }
        return spellings.top().first;
    }
    return !album.folder.isEmpty() && !album.split ? album.folder.front() : u"Unknown artist"_s;
}

QCollator makeCollator()
{
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    return collator;
}

//! Maps texts to their position in collation order; texts that compare equal share one.
class Ranks
{
public:
    void add(const QString& text)
    {
        m_ranks.insert(text, 0);
    }

    void finish()
    {
        const QCollator collator = makeCollator();

        std::vector<std::pair<QCollatorSortKey, QString>> keys;
        keys.reserve(static_cast<size_t>(m_ranks.size()));
        for(auto it = m_ranks.cbegin(); it != m_ranks.cend(); ++it) {
            keys.emplace_back(collator.sortKey(it.key()), it.key());
        }
        std::ranges::sort(keys, [](const auto& a, const auto& b) { return a.first < b.first; });

        int rank{0};
        for(size_t i{0}; i < keys.size(); ++i) {
            if(i > 0 && keys[i - 1].first < keys[i].first) {
                ++rank;
            }
            m_ranks[keys[i].second] = rank;
        }
    }

    [[nodiscard]] int of(const QString& text) const
    {
        return m_ranks.value(text);
    }

private:
    QHash<QString, int> m_ranks;
};

template <typename T>
int compare(const T& a, const T& b)
{
    return a < b ? -1 : b < a ? 1 : 0;
}

std::vector<bool> usedIndexes(const std::vector<TrackRow>& tracks, const std::vector<int>& indexes, int TrackRow::* id,
                              size_t count)
{
    std::vector<bool> used(count, false);
    for(const int index : indexes) {
        used[static_cast<size_t>(tracks[static_cast<size_t>(index)].*id)] = true;
    }
    return used;
}

std::vector<int> collectIndexes(const std::vector<bool>& used)
{
    std::vector<int> indexes;
    for(size_t i{0}; i < used.size(); ++i) {
        if(used[i]) {
            indexes.push_back(static_cast<int>(i));
        }
    }
    return indexes;
}
} // namespace

bool hasTimestamps(const QString& text)
{
    qsizetype pos{0};
    const qsizetype size = text.size();

    while(pos < size) {
        while(pos < size && text.at(pos).isSpace()) {
            ++pos;
        }
        if(pos < size && text.at(pos) == u'[') {
            qsizetype i = pos + 1;
            while(i < size && text.at(i).isDigit()) {
                ++i;
            }
            if(i > pos + 1 && i + 1 < size && text.at(i) == u':' && text.at(i + 1).isDigit()) {
                return true;
            }
        }
        const qsizetype next = text.indexOf(u'\n', pos);
        if(next < 0) {
            break;
        }
        pos = next + 1;
    }
    return false;
}

Lyrics lyricsFromTags(const Track& track)
{
    static const QStringList keys{u"LYRICS"_s, u"UNSYNCEDLYRICS"_s, u"UNSYNCED LYRICS"_s, u"SYNCEDLYRICS"_s,
                                  u"SYNCED LYRICS"_s};

    Lyrics lyrics;
    lyrics.text = firstExtraTag(track, keys);
    if(lyrics.text.isEmpty()) {
        const auto tags = track.extraTags();
        for(const auto& [key, values] : tags) {
            if(key.startsWith("LYRICS:"_L1) && !values.isEmpty() && !values.front().trimmed().isEmpty()) {
                lyrics.text = values.front();
                break;
            }
        }
    }
    lyrics.synced = hasTimestamps(lyrics.text);
    return lyrics;
}

QString firstExtraTag(const Track& track, const QStringList& names)
{
    for(const QString& name : names) {
        if(const QString value = joined(track.extraTag(name)); !value.isEmpty()) {
            return value;
        }
    }
    return {};
}

Library Library::build(const TrackList& tracks, const LibraryInfoMap& libraries)
{
    Library library;

    // Libraries in the order they were added, leaving out the empty ones
    std::map<int, int> sourceIndexes;
    for(const Track& track : tracks) {
        sourceIndexes.try_emplace(track.libraryId(), 0);
    }
    std::vector<QString> roots;
    for(auto& [id, index] : sourceIndexes) {
        index = static_cast<int>(library.sources.size());
        Source source;
        source.libraryId = id;
        QString root;
        if(const auto it = libraries.find(id); it != libraries.cend()) {
            source.label = it->second.name;
            root         = it->second.path;
        }
        library.sources.push_back(source);
        roots.push_back(root);
    }

    std::vector<Draft> drafts;
    drafts.reserve(tracks.size());
    QHash<QString, int> fileIndexes;

    for(const Track& track : tracks) {
        const int source = sourceIndexes.at(track.libraryId());
        Draft draft      = makeDraft(track, source, roots[static_cast<size_t>(source)]);

        // Tracks of a cue sheet share one file
        const QString path = track.filepath();
        const auto it      = fileIndexes.constFind(path);
        if(it != fileIndexes.cend()) {
            draft.row.fileIndex = it.value();
        }
        else {
            draft.row.fileIndex = static_cast<int>(library.files.size());
            fileIndexes.insert(path, draft.row.fileIndex);
            library.files.push_back({.track = track, .info = {}});
        }
        drafts.push_back(std::move(draft));
    }

    // Possible duplicates, only when both artist and title are known
    {
        QHash<QString, std::vector<int>> seen;
        for(size_t i{0}; i < drafts.size(); ++i) {
            const TrackRow& row = drafts[i].row;
            if(!(row.flags & (flagBit(Flag::NoArtist) | flagBit(Flag::NoTitle)))) {
                seen[row.artist.toLower() + u'\x1f' + row.title.toLower()].push_back(static_cast<int>(i));
            }
        }
        for(const auto& group : std::as_const(seen)) {
            if(group.size() > 1) {
                for(const int index : group) {
                    drafts[static_cast<size_t>(index)].row.flags |= flagBit(Flag::Duplicate);
                }
            }
        }
    }

    // Artist/Album/tracks, or anything else
    std::vector<bool> folderLayout(library.sources.size(), false);
    {
        std::vector<std::pair<int, int>> depths(library.sources.size());
        for(const Draft& draft : drafts) {
            auto& [two, total] = depths[static_cast<size_t>(draft.source)];
            ++total;
            two += draft.folder.size() == 2 ? 1 : 0;
        }
        for(size_t i{0}; i < depths.size(); ++i) {
            folderLayout[i] = depths[i].first >= FolderLayoutPart * std::max(1, depths[i].second);
        }
    }

    std::vector<AlbumDraft> albumDrafts;
    {
        std::vector<AlbumDraft> folders;
        QHash<std::pair<int, QString>, int> folderIndexes;
        for(size_t i{0}; i < drafts.size(); ++i) {
            const Draft& draft = drafts[i];
            const std::pair key{draft.source, draft.folder.join(u'/')};
            auto it = folderIndexes.find(key);
            if(it == folderIndexes.end()) {
                it = folderIndexes.insert(key, static_cast<int>(folders.size()));
                AlbumDraft folder;
                folder.source = draft.source;
                folder.folder = draft.folder;
                folders.push_back(std::move(folder));
            }
            folders[static_cast<size_t>(it.value())].tracks.push_back(static_cast<int>(i));
        }

        for(AlbumDraft& folder : folders) {
            // A folder that mixes several albums is split by the album tag
            if(!folderLayout[static_cast<size_t>(folder.source)]) {
                Counter<QString> albums;
                for(const int index : folder.tracks) {
                    if(const QString& album = drafts[static_cast<size_t>(index)].row.album; !album.isEmpty()) {
                        albums.add(normalised(album));
                    }
                }
                folder.split
                    = albums.size() > 1 && albums.top().second < 0.8 * static_cast<double>(folder.tracks.size());
            }
            if(!folder.split) {
                albumDrafts.push_back(std::move(folder));
                continue;
            }

            QHash<QString, int> parts;
            for(const int index : folder.tracks) {
                const QString key = normalised(drafts[static_cast<size_t>(index)].row.album);
                auto it           = parts.find(key);
                if(it == parts.end()) {
                    it = parts.insert(key, static_cast<int>(albumDrafts.size()));
                    AlbumDraft part;
                    part.source = folder.source;
                    part.folder = folder.folder;
                    part.split  = true;
                    albumDrafts.push_back(std::move(part));
                }
                albumDrafts[static_cast<size_t>(it.value())].tracks.push_back(index);
            }
        }
    }

    for(AlbumDraft& album : albumDrafts) {
        album.artist    = albumArtistOf(drafts, album, folderLayout[static_cast<size_t>(album.source)]);
        album.artistKey = album.artist.toLower();
        album.folderKey = album.folder.join(u'/').toLower();
    }
    std::ranges::stable_sort(albumDrafts, [](const AlbumDraft& a, const AlbumDraft& b) {
        return std::forward_as_tuple(a.source, a.artistKey, a.folderKey, a.tracks.size())
             < std::forward_as_tuple(b.source, b.artistKey, b.folderKey, b.tracks.size());
    });

    // Genres
    QHash<QString, int> genreIndexes;
    for(Draft& draft : drafts) {
        for(const QString& name : std::as_const(draft.genreNames)) {
            auto it = genreIndexes.find(name);
            if(it == genreIndexes.end()) {
                it = genreIndexes.insert(name, static_cast<int>(library.genres.size()));
                library.genres.push_back({.name = name, .trackCount = 0, .rank = 0, .albums = {}});
            }
            draft.row.genres.push_back(it.value());
            ++library.genres[static_cast<size_t>(it.value())].trackCount;
        }
    }

    // Albums and artists. Tracks are stored album by album, so opening one touches adjacent memory.
    QCollator fileCollator = makeCollator();
    std::map<int, Year> years;
    library.tracks.reserve(drafts.size());
    library.albums.reserve(albumDrafts.size());

    for(size_t i{0}; i < albumDrafts.size(); ++i) {
        AlbumDraft& draft    = albumDrafts[i];
        const int albumIndex = static_cast<int>(i);

        if(i == 0 || albumDrafts[i - 1].source != draft.source || albumDrafts[i - 1].artistKey != draft.artistKey) {
            Artist artist;
            artist.source = draft.source;
            artist.name   = draft.artist;
            library.artists.push_back(std::move(artist));
        }
        const int artistIndex = static_cast<int>(library.artists.size()) - 1;
        Artist& artist        = library.artists.back();

        std::ranges::stable_sort(draft.tracks, [&drafts, &fileCollator](int a, int b) {
            const Draft& left  = drafts[static_cast<size_t>(a)];
            const Draft& right = drafts[static_cast<size_t>(b)];
            const auto discOf  = [](const Draft& d) {
                return d.row.discNumber > 0 ? d.row.discNumber : 1;
            };
            const auto trackOf = [](const Draft& d) {
                return d.row.trackNumber > 0 ? d.row.trackNumber : LastTrackNumber;
            };
            if(const int order = compare(discOf(left), discOf(right)); order != 0) {
                return order < 0;
            }
            if(const int order = compare(trackOf(left), trackOf(right)); order != 0) {
                return order < 0;
            }
            return fileCollator.compare(left.filename, right.filename) < 0;
        });

        Album album;
        album.artistIndex = artistIndex;
        album.source      = draft.source;
        album.folder      = draft.folder.join(u'/');

        Counter<QString> titles;
        Counter<QString> albumArtists;
        Counter<QString> copyrights;
        Counter<QString> labels;
        Counter<QString> genreCounts;

        int position{0};
        for(const int index : draft.tracks) {
            Draft& track  = drafts[static_cast<size_t>(index)];
            TrackRow& row = track.row;

            row.albumIndex  = albumIndex;
            row.artistIndex = artistIndex;
            row.albumPos    = ++position;

            const auto count = [](Counter<QString>& counter, const QString& value) {
                if(!value.isEmpty()) {
                    counter.add(value);
                }
            };
            count(titles, row.album);
            count(albumArtists, track.albumArtist);
            count(copyrights, track.copyright);
            count(labels, track.publisher);
            for(const QString& genre : std::as_const(track.genreNames)) {
                genreCounts.add(genre);
            }
            for(const int genre : row.genres) {
                auto& genreAlbums = library.genres[static_cast<size_t>(genre)].albums;
                if(genreAlbums.empty() || genreAlbums.back() != albumIndex) {
                    genreAlbums.push_back(albumIndex);
                }
            }

            if(row.year > 0) {
                album.year = album.year == 0 ? row.year : std::min(album.year, row.year);
                Year& year = years[row.year];
                year.year  = row.year;
                ++year.trackCount;
                if(year.albums.empty() || year.albums.back() != albumIndex) {
                    year.albums.push_back(albumIndex);
                }
            }

            QStringList search;
            for(const QString& text : {row.title, row.artist, row.album, track.albumArtist, row.genre, track.composer,
                                       track.copyright, track.publisher, draft.artist, track.fullFolder,
                                       row.year > 0 ? QString::number(row.year) : QString{}, track.filename}) {
                if(!text.isEmpty()) {
                    search.append(text);
                }
            }
            row.search = search.join(u'\n').toLower().toUtf8();

            album.duration += row.duration;
            album.fileSize += row.track.fileSize();
            album.modified = std::max(album.modified, row.track.modifiedTime());

            album.tracks.push_back(static_cast<int>(library.tracks.size()));
            library.tracks.push_back(std::move(row));
        }

        album.title     = !titles.empty()         ? titles.top().first
                        : draft.split             ? u"Unknown album"_s
                        : !draft.folder.isEmpty() ? draft.folder.back()
                                                  : library.sources[static_cast<size_t>(draft.source)].label;
        album.artist    = albumArtists.empty() ? artist.name : albumArtists.top().first;
        album.copyright = copyrights.top().first;
        album.label     = labels.top().first;
        for(const auto& [genre, count] : genreCounts.sorted()) {
            album.genres.append(genre);
        }

        artist.trackCount += static_cast<int>(album.tracks.size());
        artist.duration += album.duration;
        artist.albums.push_back(albumIndex);

        Source& source = library.sources[static_cast<size_t>(draft.source)];
        source.trackCount += static_cast<int>(album.tracks.size());
        source.duration += album.duration;
        library.duration += album.duration;
        library.fileSize += album.fileSize;

        library.albums.push_back(std::move(album));
    }

    for(auto& year : years | std::views::values) {
        library.years.push_back(std::move(year));
    }

    int64_t bitrates{0};
    int withBitrate{0};
    Ranks ranks;
    for(const TrackRow& row : library.tracks) {
        if(row.bitrate > 0) {
            bitrates += row.bitrate;
            ++withBitrate;
        }
        ranks.add(row.title);
        ranks.add(row.artist);
        ranks.add(row.album);
        ranks.add(row.genre);
    }
    library.averageBitrate = withBitrate > 0 ? static_cast<double>(bitrates) / withBitrate : 0.0;

    for(const Album& album : library.albums) {
        ranks.add(album.title);
        ranks.add(album.artist);
    }
    for(const Artist& artist : library.artists) {
        ranks.add(artist.name);
    }
    for(const Genre& genre : library.genres) {
        ranks.add(genre.name);
    }
    ranks.finish();

    for(TrackRow& row : library.tracks) {
        row.titleRank  = ranks.of(row.title);
        row.artistRank = ranks.of(row.artist);
        row.albumRank  = ranks.of(row.album);
        row.genreRank  = ranks.of(row.genre);
    }
    for(Album& album : library.albums) {
        album.titleRank  = ranks.of(album.title);
        album.artistRank = ranks.of(album.artist);
    }
    for(Artist& artist : library.artists) {
        artist.nameRank = ranks.of(artist.name);
    }
    for(Genre& genre : library.genres) {
        genre.rank = ranks.of(genre.name);
    }

    library.applyFiles({}, {});
    return library;
}

void Library::applyFiles(const FileLookup& lookup, const ColourLookup& colours)
{
    unknownFiles = 0;
    for(File& file : files) {
        if(lookup) {
            file.info = lookup(file.track);
        }
        unknownFiles += file.info.known ? 0 : 1;
    }

    flagCounts.fill(0);
    constexpr uint32_t fileFlags = flagBit(Flag::NoLyrics) | flagBit(Flag::SmallCover) | flagBit(Flag::NoCover);

    for(TrackRow& row : tracks) {
        const FileInfo& info = fileInfo(row);
        row.flags &= ~fileFlags;
        if(!row.hasLyrics && !info.hasLrc) {
            row.flags |= flagBit(Flag::NoLyrics);
        }
        if(info.known && info.hash.isEmpty()) {
            row.flags |= flagBit(Flag::NoCover);
        }
        if(!info.hash.isEmpty() && std::min(info.width, info.height) < MinCoverSize) {
            row.flags |= flagBit(Flag::SmallCover);
        }
        for(size_t bit{0}; bit < FlagCount; ++bit) {
            flagCounts[bit] += (row.flags >> bit) & 1U;
        }
    }

    for(Album& album : albums) {
        Counter<QString> covers;
        album.coverKnown = true;
        for(const int index : album.tracks) {
            const FileInfo& info = fileInfo(tracks[static_cast<size_t>(index)]);
            if(!info.known) {
                album.coverKnown = false;
            }
            if(!info.hash.isEmpty()) {
                covers.add(info.hash);
            }
        }
        album.cover  = covers.top().first;
        album.colour = album.cover.isEmpty() || !colours ? CoverColour{} : colours(album.cover);
        if(!album.cover.isEmpty()) {
            album.coverKnown = true;
        }
    }

    for(Artist& artist : artists) {
        artist.covers.clear();
        artist.coverKnown = true;
        for(const int index : artist.albums) {
            const Album& album = albums[static_cast<size_t>(index)];
            if(!album.coverKnown) {
                artist.coverKnown = false;
            }
            if(artist.covers.size() < 4 && !album.cover.isEmpty() && !artist.covers.contains(album.cover)) {
                artist.covers.append(album.cover);
            }
        }
    }

    const auto byColour = [this](int a, int b) {
        const double left  = albums[static_cast<size_t>(a)].colour.key;
        const double right = albums[static_cast<size_t>(b)].colour.key;
        return left != right ? left < right : a < b;
    };
    for(Genre& genre : genres) {
        std::ranges::sort(genre.albums, byColour);
    }
    for(Year& year : years) {
        std::ranges::sort(year.albums, byColour);
    }
}

std::vector<int> Library::filterTracks(const Filter& filter) const
{
    int genre{-1};
    if(!filter.genre.isEmpty()) {
        const auto it = std::ranges::find(genres, filter.genre, &Genre::name);
        if(it == genres.cend()) {
            return {};
        }
        genre = static_cast<int>(std::distance(genres.cbegin(), it));
    }

    std::vector<QByteArrayMatcher> terms;
    const QStringList words = filter.text.toLower().simplified().split(u' ', Qt::SkipEmptyParts);
    for(const QString& word : words) {
        terms.emplace_back(word.toUtf8());
    }

    const uint32_t flags = filter.flag ? flagBit(*filter.flag) : 0;

    std::vector<int> result;
    result.reserve(tracks.size());
    for(size_t i{0}; i < tracks.size(); ++i) {
        const TrackRow& row = tracks[i];
        if(genre >= 0 && std::ranges::find(row.genres, genre) == row.genres.cend()) {
            continue;
        }
        if(filter.years && (row.year < filter.years->first || row.year > filter.years->second)) {
            continue;
        }
        if(flags && !(row.flags & flags)) {
            continue;
        }
        if(!std::ranges::all_of(terms, [&row](const auto& term) { return term.indexIn(row.search) >= 0; })) {
            continue;
        }
        result.push_back(static_cast<int>(i));
    }
    return result;
}

std::vector<int> Library::albumsOf(const std::vector<int>& trackIndexes, AlbumSort sort) const
{
    auto result = collectIndexes(usedIndexes(tracks, trackIndexes, &TrackRow::albumIndex, albums.size()));

    const auto yearOr = [](const Album& album, int fallback) {
        return album.year > 0 ? album.year : fallback;
    };
    std::ranges::stable_sort(result, [this, sort, &yearOr](int left, int right) {
        const Album& a = albums[static_cast<size_t>(left)];
        const Album& b = albums[static_cast<size_t>(right)];
        switch(sort) {
            case AlbumSort::Artist:
                return std::tuple{a.artistRank, a.year, a.titleRank} < std::tuple{b.artistRank, b.year, b.titleRank};
            case AlbumSort::Title:
                return a.titleRank < b.titleRank;
            case AlbumSort::Newest:
                return std::tuple{-a.year, a.titleRank} < std::tuple{-b.year, b.titleRank};
            case AlbumSort::Oldest:
                return std::tuple{yearOr(a, 9999), a.titleRank} < std::tuple{yearOr(b, 9999), b.titleRank};
            case AlbumSort::Tracks:
                return a.tracks.size() > b.tracks.size();
            case AlbumSort::Duration:
                return a.duration > b.duration;
            case AlbumSort::Added:
                return a.modified > b.modified;
        }
        return false;
    });
    return result;
}

std::vector<int> Library::artistsOf(const std::vector<int>& trackIndexes, ArtistSort sort) const
{
    auto result = collectIndexes(usedIndexes(tracks, trackIndexes, &TrackRow::artistIndex, artists.size()));

    std::ranges::stable_sort(result, [this, sort](int left, int right) {
        const Artist& a = artists[static_cast<size_t>(left)];
        const Artist& b = artists[static_cast<size_t>(right)];
        switch(sort) {
            case ArtistSort::Name:
                return a.nameRank < b.nameRank;
            case ArtistSort::Albums:
                return a.albums.size() != b.albums.size() ? a.albums.size() > b.albums.size() : a.nameRank < b.nameRank;
            case ArtistSort::Tracks:
                return a.trackCount != b.trackCount ? a.trackCount > b.trackCount : a.nameRank < b.nameRank;
            case ArtistSort::Duration:
                return a.duration > b.duration;
        }
        return false;
    });
    return result;
}

void Library::sortTracks(std::vector<int>& trackIndexes, TrackColumn column, bool ascending) const
{
    // Blank values go last whichever way the column is sorted
    const auto order = [this, column](const TrackRow& a, const TrackRow& b, bool& blank) {
        const auto numbers = [&blank](auto x, auto y) {
            blank = (x == 0) != (y == 0);
            return blank ? (x == 0 ? 1 : -1) : compare(x, y);
        };
        const auto texts = [&blank](const QString& x, int xRank, const QString& y, int yRank) {
            blank = x.isEmpty() != y.isEmpty();
            return blank ? (x.isEmpty() ? 1 : -1) : compare(xRank, yRank);
        };
        const auto tags = [this](const TrackRow& row) {
            return (row.hasLyrics || fileInfo(row).hasLrc ? 1 : 0) + (row.hasMusicBrainz ? 1 : 0);
        };
        switch(column) {
            case TrackColumn::Number:
                return numbers(a.trackNumber, b.trackNumber);
            case TrackColumn::Title:
                return texts(a.title, a.titleRank, b.title, b.titleRank);
            case TrackColumn::Artist:
                return texts(a.artist, a.artistRank, b.artist, b.artistRank);
            case TrackColumn::Album:
                return texts(a.album, a.albumRank, b.album, b.albumRank);
            case TrackColumn::Year:
                return numbers(a.year, b.year);
            case TrackColumn::Genre:
                return texts(a.genre, a.genreRank, b.genre, b.genreRank);
            case TrackColumn::Duration:
                return compare(a.duration, b.duration);
            case TrackColumn::Bitrate:
                return numbers(a.bitrate, b.bitrate);
            case TrackColumn::Bpm:
                return numbers(a.bpm, b.bpm);
            case TrackColumn::Tags:
                return compare(tags(a), tags(b));
            case TrackColumn::Cover:
            case TrackColumn::Count:
                break;
        }
        return 0;
    };

    std::ranges::sort(trackIndexes, [this, ascending, &order](int left, int right) {
        const TrackRow& a = tracks[static_cast<size_t>(left)];
        const TrackRow& b = tracks[static_cast<size_t>(right)];

        bool blank{false};
        if(const int result = order(a, b, blank); result != 0) {
            return blank || ascending ? result < 0 : result > 0;
        }
        return std::tie(a.artistRank, a.albumRank, a.albumIndex, a.albumPos)
             < std::tie(b.artistRank, b.albumRank, b.albumIndex, b.albumPos);
    });
}

std::vector<int> Library::artistAlbums(int artistIndex) const
{
    auto result       = artists[static_cast<size_t>(artistIndex)].albums;
    const auto yearOf = [](const Album& album) {
        return album.year > 0 ? album.year : 9999;
    };
    std::ranges::stable_sort(result, [this, &yearOf](int left, int right) {
        const Album& a = albums[static_cast<size_t>(left)];
        const Album& b = albums[static_cast<size_t>(right)];
        return std::tuple{yearOf(a), a.titleRank} < std::tuple{yearOf(b), b.titleRank};
    });
    return result;
}

TrackList Library::tracksOfAlbum(int albumIndex) const
{
    TrackList result;
    for(const int index : albums[static_cast<size_t>(albumIndex)].tracks) {
        result.push_back(tracks[static_cast<size_t>(index)].track);
    }
    return result;
}

TrackList Library::tracksOfArtist(int artistIndex) const
{
    TrackList result;
    for(const int album : artistAlbums(artistIndex)) {
        std::ranges::move(tracksOfAlbum(album), std::back_inserter(result));
    }
    return result;
}

const FileInfo& Library::fileInfo(const TrackRow& row) const
{
    return files[static_cast<size_t>(row.fileIndex)].info;
}
} // namespace Fooyin::LibraryBrowser
