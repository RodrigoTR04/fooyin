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

#include "browsersheet.h"

#include "coverstore.h"

#include <QClipboard>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QStyleHints>
#include <QTextBlock>
#include <QTextEdit>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace Fooyin::LibraryBrowser {
namespace {
constexpr auto SheetTop        = 18;
constexpr auto OpenDurationMs  = 320;
constexpr auto WidenDurationMs = 360;
constexpr auto ToneDurationMs  = 450;
constexpr auto TrackPadding    = 9;
constexpr auto MaxLyricsHeight = 360;
constexpr qint64 MaxLyricsFile = 1024LL * 1024;

QEasingCurve gateEasing()
{
    QEasingCurve curve{QEasingCurve::BezierSpline};
    curve.addCubicBezierSegment({0.2, 0.7}, {0.2, 1.0}, {1.0, 1.0});
    return curve;
}

QString lrcPath(const Track& track)
{
    return track.path() + u'/' + track.filename() + u".lrc"_s;
}

QString outOf(const QString& number, const QString& total)
{
    if(number.isEmpty()) {
        return {};
    }
    return total.isEmpty() ? number : DetailsPane::tr("%1 of %2").arg(number, total);
}
} // namespace

// ---- SleevePane

SleevePane::SleevePane(Context* context, QWidget* parent)
    : DocumentPane{context, parent}
{
    m_toneAnimation.setDuration(ToneDurationMs);
    m_toneAnimation.setEasingCurve(QEasingCurve::InOutQuad);
    QObject::connect(&m_toneAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        m_background = value.value<QColor>();
        viewport()->update();
    });
}

void SleevePane::showAlbum(int album, int backToArtist)
{
    m_album        = album;
    m_artist       = -1;
    m_backToArtist = backToArtist;
    relayout();
}

void SleevePane::showArtist(int artist)
{
    m_artist       = artist;
    m_album        = -1;
    m_backToArtist = -1;
    relayout();
}

void SleevePane::updateTone(bool animate)
{
    QColor tone;
    if(m_album >= 0) {
        tone = library().albums[static_cast<size_t>(m_album)].colour.colour;
    }
    else if(m_artist >= 0) {
        for(const int album : library().artistAlbums(m_artist)) {
            if(tone = library().albums[static_cast<size_t>(album)].colour.colour; tone.isValid()) {
                break;
            }
        }
    }

    const QColor target = colours().tint(tone);
    m_toneAnimation.stop();
    if(animate && m_background.isValid() && target != m_background && animationsEnabled(this)) {
        m_toneAnimation.setStartValue(m_background);
        m_toneAnimation.setEndValue(target);
        m_toneAnimation.start();
        return;
    }
    m_background = target;
    viewport()->update();
}

QColor SleevePane::background() const
{
    return m_background.isValid() ? m_background : colours().sleeve;
}

int SleevePane::layoutTop(int width)
{
    TextOptions options;
    options.underline = Underline::Always;
    options.action    = {.kind = Action::Kind::CloseSheet, .id = -1, .text = {}};
    options.align     = Align::Right;
    const QRect closeAt
        = addLine(Gutter, SheetTop + 4, width - 2 * Gutter, tr("Close"), Type::Body, colours().ink, options);

    if(m_backToArtist >= 0) {
        options.align  = Align::Left;
        options.action = {.kind = Action::Kind::BackToArtist, .id = m_backToArtist, .text = {}};
        addLine(Gutter, SheetTop + 4, closeAt.left() - Gutter - 14,
                tr("Back to %1").arg(library().artists[static_cast<size_t>(m_backToArtist)].name), Type::Body,
                colours().ink, options);
    }
    return SheetTop + 4 + lineHeight(Type::Body) + 4 + SheetTop;
}

int SleevePane::layoutContent(int width)
{
    clearNodes();
    if(m_album < 0 && m_artist < 0) {
        return 0;
    }

    const Library& lib = library();
    const int space    = width - 2 * Gutter;
    const QColor ink   = colours().ink;
    const QColor ink2  = colours().ink2;
    int y              = layoutTop(width);

    const auto addGenres = [&](const QStringList& genres) {
        if(genres.isEmpty()) {
            return;
        }
        y += 4;
        int x = Gutter;
        for(const QString& genre : genres) {
            const int needed = std::min(space, static_cast<int>(std::ceil(textWidth(genre, Type::Body))));
            if(x > Gutter && x + needed > Gutter + space) {
                x = Gutter;
                y += lineHeight(Type::Body);
            }
            TextOptions options;
            options.underline = Underline::Faint;
            options.action    = {.kind = Action::Kind::Genre, .id = -1, .text = genre};
            addLine(x, y, space, genre, Type::Body, ink, options);
            x += needed + 14;
        }
        y += lineHeight(Type::Body) + 10;
    };
    const auto addSmall = [&](const QString& text) {
        if(!text.isEmpty()) {
            y += addText(Gutter, y, space, text, Type::Small, ink2) + 6;
        }
    };

    if(m_album >= 0) {
        const Album& album   = lib.albums[static_cast<size_t>(m_album)];
        const Artist& artist = lib.artists[static_cast<size_t>(album.artistIndex)];

        Node cover;
        cover.kind       = Node::Kind::Cover;
        cover.rect       = {Gutter, y, space, space};
        cover.cover      = album.cover;
        cover.coverKnown = album.coverKnown;
        cover.text       = album.title;
        addNode(std::move(cover));
        y += space + SheetTop;

        y += addText(Gutter, y, space, album.title, Type::SheetTitle, ink) + 6;

        TextOptions options;
        if(artist.albums.size() > 1) {
            options.underline = Underline::Faint;
            options.action    = {.kind = Action::Kind::OpenArtist, .id = album.artistIndex, .text = {}};
        }
        y += addText(Gutter, y, space, album.artist, Type::Medium, ink, options) + 14;

        QStringList facts;
        if(album.year > 0) {
            facts.append(QString::number(album.year));
        }
        facts << tracksText(static_cast<int>(album.tracks.size())) << formatLongDuration(album.duration)
              << formatSize(album.fileSize);
        y += addText(Gutter, y, space, facts.join(u", "_s), Type::Body, ink) + 6;

        addGenres(album.genres);
        addSmall(album.copyright);
        if(!album.label.isEmpty()) {
            addSmall(tr("Label: %1").arg(album.label));
        }
        const QString source = lib.sources[static_cast<size_t>(album.source)].label;
        addSmall(QStringList{source, album.folder}.filter(QRegularExpression{u"."_s}).join(u'/'));
        return y + 22;
    }

    const Artist& artist = lib.artists[static_cast<size_t>(m_artist)];

    Node mosaic;
    mosaic.kind = Node::Kind::Mosaic;
    mosaic.rect = {Gutter, y, space, space};
    mosaic.id   = m_artist;
    addNode(std::move(mosaic));
    y += space + SheetTop;

    y += addText(Gutter, y, space, artist.name, Type::SheetTitle, ink) + 6;
    y += addText(Gutter, y, space,
                 QStringList{albumsText(static_cast<int>(artist.albums.size())), tracksText(artist.trackCount),
                             formatLongDuration(artist.duration)}
                     .join(u", "_s),
                 Type::Body, ink)
       + 6;

    std::vector<std::pair<QString, int>> genres;
    for(const int index : lib.artistAlbums(m_artist)) {
        for(const QString& genre : lib.albums[static_cast<size_t>(index)].genres) {
            const auto it = std::ranges::find(genres, genre, &std::pair<QString, int>::first);
            if(it != genres.end()) {
                ++it->second;
            }
            else {
                genres.emplace_back(genre, 1);
            }
        }
    }
    std::ranges::stable_sort(genres, std::ranges::greater{}, &std::pair<QString, int>::second);
    QStringList names;
    for(const auto& [genre, count] : genres) {
        if(names.size() < 6) {
            names.append(genre);
        }
    }
    addGenres(names);
    if(lib.sources.size() > 1) {
        addSmall(lib.sources[static_cast<size_t>(artist.source)].label);
    }
    return y + 22;
}

// ---- TrackListPane

void TrackListPane::showAlbum(int album)
{
    m_album    = album;
    m_selected = -1;
    relayout();
}

void TrackListPane::setSelected(int track)
{
    m_selected = track;
    viewport()->update();
}

const std::vector<int>* TrackListPane::tracks() const
{
    return m_album >= 0 ? &library().albums[static_cast<size_t>(m_album)].tracks : nullptr;
}

QColor TrackListPane::background() const
{
    return colours().sleeve;
}

int TrackListPane::layoutContent(int width)
{
    m_titles.clear();
    m_rowTops.assign(1, 0);
    m_showDiscs = false;
    if(!tracks()) {
        return 0;
    }

    const Album& album   = library().albums[static_cast<size_t>(m_album)];
    const int titleWidth = std::max(80, width - 63 - 160);
    int y{0};
    for(const int index : album.tracks) {
        const TrackRow& track = library().tracks[static_cast<size_t>(index)];
        m_showDiscs           = m_showDiscs || track.discTotal > 1 || track.discNumber > 1;

        auto lines = wrapText(track.title, Type::BodyMedium, titleWidth);
        y += 2 * TrackPadding + static_cast<int>(lines.size()) * lineHeight(Type::BodyMedium) + 1;
        if(!track.artist.isEmpty() && track.artist != album.artist) {
            y += lineHeight(Type::SubArtist);
        }
        m_titles.push_back(std::move(lines));
        m_rowTops.push_back(y);
    }
    return y;
}

void TrackListPane::paintContent(QPainter& painter, const QRect& visible)
{
    if(!tracks()) {
        return;
    }
    const Album& album = library().albums[static_cast<size_t>(m_album)];
    const int body     = lineHeight(Type::Body);

    for(size_t i{0}; i < album.tracks.size(); ++i) {
        const QRect rect = item(static_cast<int>(i)).rect;
        if(!rect.intersects(visible)) {
            continue;
        }
        const int index       = album.tracks[i];
        const TrackRow& track = library().tracks[static_cast<size_t>(index)];

        if(index == m_selected || (hovered().action && hovered().action.id == index)) {
            painter.fillRect(rect, colours().wash);
        }
        painter.fillRect(rect.left(), rect.bottom(), rect.width(), 1, colours().rule);

        QString number = track.trackNumber > 0 ? QString::number(track.trackNumber) : QString{};
        if(m_showDiscs) {
            number.prepend(u"%1."_s.arg(std::max(1, track.discNumber)));
        }
        const int middle = rect.top() + (rect.height() - 1 - body) / 2;
        drawText(painter, QRectF(4, middle, 39, body), number, Type::Body, colours().ink3, Align::Right);

        int y = rect.top() + TrackPadding;
        for(const QString& line : m_titles[i]) {
            drawText(painter, QRectF(63, y, rect.width() - 63 - 160, body), line, Type::BodyMedium, colours().ink);
            y += lineHeight(Type::BodyMedium);
        }
        if(!track.artist.isEmpty() && track.artist != album.artist) {
            drawText(painter, QRectF(63, y, rect.width() - 63 - 160, lineHeight(Type::SubArtist)), track.artist,
                     Type::SubArtist, colours().ink2);
        }

        const int right = rect.width() - Gutter;
        drawText(painter, QRectF(right - 70, middle, 70, body), formatDuration(track.duration), Type::Body,
                 colours().ink, Align::Right);
        const bool hasLrc = library().fileInfo(track).hasLrc;
        drawLyricsMark(painter, {right - 104, rect.top(), 24, rect.height() - 1}, colours(), track.hasLyrics || hasLrc,
                       track.lyricsSynced);
        if(track.bpm > 0 && rect.width() > 460) {
            drawText(painter, QRectF(right - 200, middle, 86, body), tr("%1 bpm").arg(track.bpm), Type::Body,
                     colours().ink2, Align::Right);
        }
    }
}

Hit TrackListPane::hitTest(const QPoint& pos) const
{
    const auto it = std::ranges::upper_bound(m_rowTops, pos.y());
    if(it == m_rowTops.cbegin() || it == m_rowTops.cend()) {
        return {};
    }
    return item(static_cast<int>(std::distance(m_rowTops.cbegin(), it)) - 1);
}

int TrackListPane::itemCount() const
{
    return static_cast<int>(m_titles.size());
}

Hit TrackListPane::item(int index) const
{
    const auto row = static_cast<size_t>(index);
    return {.action  = {.kind = Action::Kind::OpenTrack, .id = (*tracks())[row], .text = {}},
            .rect    = {0, m_rowTops[row], visibleRect().width(), m_rowTops[row + 1] - m_rowTops[row]},
            .toolTip = {}};
}

void TrackListPane::paintFocus(QPainter& painter, const Hit& hit)
{
    painter.setPen(QPen{colours().mark, 2});
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(hit.rect.adjusted(1, 1, -1, -2));
}

// ---- DetailsPane

DetailsPane::DetailsPane(Context* context, QWidget* parent)
    : DocumentPane{context, parent}
    , m_lyricsView{new QTextEdit(viewport())}
{
    m_lyricsView->setReadOnly(true);
    m_lyricsView->setFrameShape(QFrame::NoFrame);
    m_lyricsView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_lyricsView->setFont(Faces::instance()[Type::Body].font);
    m_lyricsView->document()->setDocumentMargin(0);
    m_lyricsView->setTabChangesFocus(true);
    m_lyricsView->setCursorWidth(0);
    m_lyricsView->hide();
}

void DetailsPane::showTrack(int track)
{
    m_track          = track;
    m_showTimestamps = false;
    m_lyricsFromFile = false;
    m_lyrics         = {};

    if(track >= 0) {
        const TrackRow& row = library().tracks[static_cast<size_t>(track)];
        m_lyrics            = lyricsFromTags(row.track);
        if(m_lyrics.text.isEmpty() && library().fileInfo(row).hasLrc) {
            QFile file{lrcPath(row.track)};
            if(file.open(QIODevice::ReadOnly)) {
                m_lyrics.text    = QString::fromUtf8(file.read(MaxLyricsFile));
                m_lyricsFromFile = !m_lyrics.text.trimmed().isEmpty();
            }
        }
        m_lyrics.text.replace("\r\n"_L1, "\n"_L1);
        m_lyrics.text.replace(u'\r', u'\n');
    }
    updateLyrics();
    scrollToTop();
    relayout();
}

void DetailsPane::toggleTimestamps()
{
    m_showTimestamps = !m_showTimestamps;
    updateLyrics();
    relayout();
}

void DetailsPane::coloursChanged()
{
    updateLyrics();
    DocumentPane::coloursChanged();
}

QColor DetailsPane::background() const
{
    return colours().sleeve;
}

void DetailsPane::updateLyrics()
{
    if(m_lyrics.text.trimmed().isEmpty()) {
        m_lyricsView->hide();
        m_lyricsView->clear();
        return;
    }

    static const QRegularExpression stamp{uR"(^\s*(\[\d+:\d+(?:\.\d+)?\])+)"_s};

    QTextDocument* document = m_lyricsView->document();
    document->clear();

    QTextBlockFormat blockFormat;
    blockFormat.setLineHeight(Faces::instance()[Type::Body].font.pointSizeF() > 0 ? 16.5 * 1.75 : 29.0,
                              QTextBlockFormat::FixedHeight);
    QTextCharFormat plain;
    plain.setForeground(colours().ink);
    QTextCharFormat dim;
    dim.setForeground(colours().ink3);

    QTextCursor cursor{document};
    cursor.beginEditBlock();
    cursor.setBlockFormat(blockFormat);

    bool first{true};
    const QStringList lines = m_lyrics.text.split(u'\n');
    for(const QString& line : lines) {
        if(!std::exchange(first, false)) {
            cursor.insertBlock(blockFormat);
        }
        const auto match = m_lyrics.synced ? stamp.match(line) : QRegularExpressionMatch{};
        if(match.hasMatch()) {
            if(m_showTimestamps) {
                cursor.insertText(match.captured().trimmed() + u"  "_s, dim);
            }
            cursor.insertText(line.mid(match.capturedLength()).trimmed(), plain);
        }
        else {
            cursor.insertText(line, plain);
        }
    }
    cursor.endEditBlock();

    QPalette palette = m_lyricsView->palette();
    palette.setColor(QPalette::Base, colours().ground);
    palette.setColor(QPalette::Text, colours().ink);
    m_lyricsView->setPalette(palette);
    m_lyricsView->setStyleSheet({});
    m_lyricsView->verticalScrollBar()->setValue(0);
}

int DetailsPane::addSection(int y, int width, const QString& title,
                            const std::vector<std::pair<QString, QString>>& rows)
{
    const int space = width - 2 * Gutter;
    addLine(Gutter, y, space, title, Type::SubHeading, colours().ink);
    y += lineHeight(Type::SubHeading) + 6;
    addFill({Gutter, y, space, 1}, colours().ink3);
    y += 1 + 10;

    constexpr int Label = 160;
    constexpr int Gap   = 18;
    for(const auto& [label, value] : rows) {
        if(value.isEmpty()) {
            continue;
        }
        addText(Gutter, y, Label, label, Type::Body, colours().ink2);
        y += addText(Gutter + Label + Gap, y, space - Label - Gap, value, Type::Body, colours().ink) + 6;
    }
    return y - 6 + 26;
}

int DetailsPane::layoutContent(int width)
{
    clearNodes();
    m_lyricsRect = {};
    if(m_track < 0) {
        return 0;
    }

    const TrackRow& row  = library().tracks[static_cast<size_t>(m_track)];
    const Track& track   = row.track;
    const FileInfo& file = library().fileInfo(row);
    const int space      = width - 2 * Gutter;
    int y                = SheetTop + 4;

    addLine(Gutter, y, space, tr("Close details"), Type::Body, colours().ink,
            {.align     = Align::Left,
             .underline = Underline::Always,
             .action    = {.kind = Action::Kind::CloseDetails, .id = -1, .text = {}},
             .toolTip   = {}});
    y += lineHeight(Type::Body) + 4 + 10;

    y += addText(Gutter, y, space, row.title, Type::TrackTitle, colours().ink) + 2;
    if(!row.artist.isEmpty()) {
        y += addText(Gutter, y, space, row.artist, Type::Body, colours().ink2) + 4;
    }
    QString album = row.album;
    if(row.year > 0) {
        album += (album.isEmpty() ? QString{} : u", "_s) + QString::number(row.year);
    }
    if(!album.isEmpty()) {
        y += addText(Gutter, y, space, album, Type::Body, colours().ink2) + 4;
    }
    y += 26;

    const auto extra = [&track](const QStringList& names) {
        return firstExtraTag(track, names);
    };

    y = addSection(y, width, tr("Tags"),
                   {{tr("Title"), track.title()},
                    {tr("Artist"), row.artist},
                    {tr("Album"), row.album},
                    {tr("Album artist"), track.albumArtistsJoined(u"; "_s)},
                    {tr("Track"), outOf(track.trackNumber(), track.trackTotal())},
                    {tr("Disc"), outOf(track.discNumber(), track.discTotal())},
                    {tr("Date"), track.date()},
                    {tr("Original date"), extra({u"ORIGINALDATE"_s, u"ORIGINALYEAR"_s})},
                    {tr("Genre"), row.genre},
                    {tr("Composer"), track.composers().join(u"; "_s)},
                    {tr("BPM"), row.bpm > 0 ? QString::number(row.bpm) : QString{}},
                    {tr("Key"), extra({u"INITIALKEY"_s, u"KEY"_s})},
                    {tr("Publisher"), extra({u"LABEL"_s, u"ORGANIZATION"_s, u"PUBLISHER"_s})}});

    const QLocale locale;
    QString bitrate;
    if(row.bitrate > 0) {
        bitrate = tr("%1 kbps").arg(row.bitrate);
        if(const QString profile = track.codecProfile(); !profile.isEmpty()) {
            bitrate += u' ' + profile;
        }
    }
    QString sampleRate;
    if(track.sampleRate() > 0) {
        sampleRate = tr("%1 Hz").arg(track.sampleRate());
        if(track.bitDepth() > 0) {
            sampleRate += tr(", %1 bit").arg(track.bitDepth());
        }
    }
    QStringList format;
    for(const QString& part : {track.codec(), track.tagType(u", "_s)}) {
        if(!part.isEmpty()) {
            format.append(part);
        }
    }

    y = addSection(
        y, width, tr("Audio"),
        {{tr("Format"), format.join(u", "_s)},
         {tr("Duration"), tr("%1 (%2 s)").arg(formatDuration(row.duration), locale.toString(row.duration, 'f', 2))},
         {tr("Bitrate"), bitrate},
         {tr("Sample rate"), sampleRate},
         {tr("Channels"), track.channels() == 2   ? tr("Stereo")
                          : track.channels() == 1 ? tr("Mono")
                          : track.channels() > 0  ? QString::number(track.channels())
                                                  : QString{}},
         {tr("Encoder"), track.tool()}});

    QString cover;
    if(!file.known) {
        cover = tr("Not read yet");
    }
    else if(file.hash.isEmpty()) {
        cover = tr("None");
    }
    else {
        cover = u"%1 × %2, %3"_s.arg(file.width).arg(file.height).arg(formatSize(static_cast<uint64_t>(file.bytes)));
        if(file.source == FileInfo::Source::Folder) {
            cover += tr(", image file in the folder");
        }
    }
    const QString lyrics = row.hasLyrics ? (row.lyricsSynced ? tr("Embedded, time-synced") : tr("Embedded, plain"))
                         : file.hasLrc   ? tr("Only as a .lrc file next to the track")
                                         : tr("None");
    const auto modified  = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(track.modifiedTime()));

    y = addSection(
        y, width, tr("File"),
        {{tr("Library"),
          library().sources.size() > 1
              ? library()
                    .sources[static_cast<size_t>(library().albums[static_cast<size_t>(row.albumIndex)].source)]
                    .label
              : QString{}},
         {tr("Name"), track.filenameExt()},
         {tr("Size"), formatSize(track.fileSize())},
         {tr("Modified"), track.modifiedTime() > 0 ? locale.toString(modified, QLocale::ShortFormat) : QString{}},
         {tr("Cover art"), cover},
         {tr("Lyrics"), lyrics},
         {tr(".lrc file"), file.hasLrc ? tr("Yes") : QString{}}});

    if(track.hasRGInfo()) {
        const auto gain = [&locale](bool has, float value) {
            return has ? locale.toString(value, 'f', 2) + u" dB"_s : QString{};
        };
        const auto peak = [&locale](bool has, float value) {
            return has ? locale.toString(value, 'f', 6) : QString{};
        };
        y = addSection(y, width, tr("ReplayGain"),
                       {{tr("Track gain"), gain(track.hasTrackGain(), track.rgTrackGain())},
                        {tr("Track peak"), peak(track.hasTrackPeak(), track.rgTrackPeak())},
                        {tr("Album gain"), gain(track.hasAlbumGain(), track.rgAlbumGain())},
                        {tr("Album peak"), peak(track.hasAlbumPeak(), track.rgAlbumPeak())}});
    }

    if(!m_lyrics.text.trimmed().isEmpty()) {
        y = addSection(y, width, m_lyricsFromFile ? tr("Lyrics from the .lrc file") : tr("Lyrics"), {}) - 20;
        if(m_lyrics.synced && !m_lyricsFromFile) {
            addLine(Gutter, y + 8, space, m_showTimestamps ? tr("Hide timestamps") : tr("Show timestamps"), Type::Body,
                    colours().ink2,
                    {.align     = Align::Left,
                     .underline = Underline::Always,
                     .action    = {.kind = Action::Kind::ToggleTimestamps, .id = -1, .text = {}},
                     .toolTip   = {}});
            y += lineHeight(Type::Body) + 16;
        }

        m_lyricsView->document()->setTextWidth(space - 32 - 14);
        const int height = std::min(MaxLyricsHeight, static_cast<int>(m_lyricsView->document()->size().height()) + 28);
        m_lyricsRect     = {Gutter, y, space, height};
        addFill(m_lyricsRect, colours().ground);
        y += height;
    }
    placeLyrics();
    return y + 70;
}

void DetailsPane::placeLyrics()
{
    if(m_lyricsRect.isEmpty()) {
        m_lyricsView->hide();
        return;
    }
    m_lyricsView->setGeometry(m_lyricsRect.adjusted(16, 14, -2, -14).translated(0, -visibleRect().top()));
    m_lyricsView->show();
}

void DetailsPane::scrollContentsBy(int dx, int dy)
{
    DocumentPane::scrollContentsBy(dx, dy);
    placeLyrics();
}

void DetailsPane::contextMenuEvent(QContextMenuEvent* event)
{
    const QString text = textAt(viewport()->mapFromGlobal(event->globalPos()) + QPoint{0, visibleRect().top()});
    if(text.isEmpty()) {
        return;
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(tr("Copy “%1”").arg(text.size() > 40 ? text.left(40) + u'…' : text), this,
                    [text]() { QGuiApplication::clipboard()->setText(text); });
    menu->popup(event->globalPos());
}

// ---- Sheet

Sheet::Sheet(Context* context, std::function<void(QPainter&)> paintBackdrop, QWidget* parent)
    : QWidget{parent}
    , m_context{context}
    , m_paintBackdrop{std::move(paintBackdrop)}
    , m_gate{new QWidget(this)}
    , m_sleeve{new SleevePane(context, m_gate)}
    , m_tracks{new TrackListPane(context, m_gate)}
    , m_albums{new WallPane(context, WallPane::Mode::ArtistAlbums, m_gate)}
    , m_detailsFrame{new QWidget(m_gate)}
    , m_details{new DetailsPane(context, m_detailsFrame)}
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    hide();

    m_backdropTimer.setSingleShot(true);
    m_backdropTimer.setInterval(200);
    QObject::connect(&m_backdropTimer, &QTimer::timeout, this, &Sheet::updateBackdrop);

    m_transition.setDuration(OpenDurationMs);
    m_transition.setStartValue(0.0);
    m_transition.setEndValue(1.0);
    QObject::connect(&m_transition, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    QObject::connect(&m_transition, &QVariantAnimation::finished, this, &Sheet::finishTransition);

    m_widen.setDuration(WidenDurationMs);
    m_widen.setEasingCurve(gateEasing());
    m_widen.setStartValue(0.0);
    m_widen.setEndValue(1.0);
    QObject::connect(&m_widen, &QVariantAnimation::valueChanged, this, [this]() {
        placePanes();
        update();
    });
    QObject::connect(&m_widen, &QVariantAnimation::finished, this, [this]() {
        m_detailsFrame->setVisible(m_wide);
        if(!m_wide) {
            m_details->showTrack(-1);
        }
        placePanes();
    });

    for(Pane* pane : std::initializer_list<Pane*>{m_sleeve, m_tracks, m_albums, m_details}) {
        QObject::connect(pane, &Pane::activated, this, &Sheet::activated);
        QObject::connect(pane, &Pane::doubleActivated, this, [this](const Action& action) {
            // The sheet can open under the pointer between two clicks on a track of the page
            Q_EMIT doubleActivated(justOpened() && m_track >= 0
                                       ? Action{.kind = Action::Kind::OpenTrack, .id = m_track, .text = {}}
                                       : action);
        });
        QObject::connect(pane, &Pane::contextMenuRequested, this, &Sheet::contextMenuRequested);
    }
}

bool Sheet::isOpen() const
{
    return m_open;
}

int Sheet::album() const
{
    return m_album;
}

int Sheet::artist() const
{
    return m_artist;
}

int Sheet::track() const
{
    return m_track;
}

int Sheet::backToArtist() const
{
    return m_backToArtist;
}

Sheet::Geometry Sheet::geometryFor(double wide) const
{
    const double viewWidth  = width();
    const double viewHeight = height();

    Geometry geometry;
    double narrowWidth = std::min(1180.0, viewWidth * 0.95);
    double wideWidth   = std::min(1560.0, viewWidth * 0.98);
    int gateHeight     = static_cast<int>(std::min(viewHeight * 0.88, 900.0));

    if(viewWidth <= 1320.0) {
        geometry.sleeve         = viewWidth <= 900.0 ? 280 : 340;
        geometry.detailsOverlap = true;
        geometry.details        = static_cast<int>(std::min(520.0, 0.74 * narrowWidth));
        wideWidth               = narrowWidth;
    }
    if(viewWidth <= 900.0) {
        narrowWidth = viewWidth;
        wideWidth   = viewWidth;
        gateHeight  = height();
    }

    const int gateWidth = static_cast<int>(std::lround(narrowWidth + (wideWidth - narrowWidth) * wide));
    geometry.gate       = {(width() - gateWidth) / 2, (height() - gateHeight) / 2, gateWidth, gateHeight};
    return geometry;
}

void Sheet::placePanes()
{
    const double wide
        = m_widen.state() == QAbstractAnimation::Running ? m_widen.currentValue().toDouble() : (m_wide ? 1.0 : 0.0);
    const Geometry geometry = geometryFor(wide);
    const int gateWidth     = geometry.gate.width();
    const int gateHeight    = geometry.gate.height();
    const int shown         = static_cast<int>(std::lround(geometry.details * wide));

    m_gate->setGeometry(geometry.gate);
    m_sleeve->setGeometry(0, 0, geometry.sleeve, gateHeight);

    const int middle = gateWidth - geometry.sleeve - (geometry.detailsOverlap ? 0 : shown);
    m_tracks->setGeometry(geometry.sleeve, 0, middle, gateHeight);
    m_albums->setGeometry(geometry.sleeve, 0, middle, gateHeight);

    // The details keep their width while they fold out
    m_detailsFrame->setGeometry(gateWidth - shown, 0, shown, gateHeight);
    m_details->setGeometry(1, 0, geometry.details - 1, gateHeight);

    QPalette palette;
    palette.setColor(QPalette::Window, m_context->colours.rule);
    m_detailsFrame->setPalette(palette);
    m_detailsFrame->setAutoFillBackground(true);
}

void Sheet::present(const QRect& origin, int direction)
{
    if(m_open) {
        m_sleeve->updateTone(true);
        m_sleeve->slideIn(15 * direction);
        m_tracks->slideIn(30 * direction);
        m_albums->slideIn(30 * direction);
        return;
    }

    m_open = true;
    m_sinceOpened.start();
    setGeometry(parentWidget()->rect());
    m_sleeve->updateTone(false);
    placePanes();
    updateBackdrop();

    m_origin = origin.isValid() ? QPointF(mapFromGlobal(origin.center())) : QPointF(rect().center());
    raise();
    startTransition(true);
    show();
    m_sleeve->setFocus(Qt::OtherFocusReason);
}

void Sheet::startTransition(bool opening)
{
    m_transition.stop();
    if(!animationsEnabled(this)) {
        m_transition.setDirection(opening ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
        finishTransition();
        return;
    }

    // The sheet is drawn once and then only scaled
    m_gatePixmap = m_gate->grab();
    m_gate->hide();
    m_transition.setDirection(opening ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
    m_transition.setDuration(opening ? OpenDurationMs : OpenDurationMs * 2 / 3);
    m_transition.start();
}

void Sheet::finishTransition()
{
    m_gatePixmap = {};
    if(m_transition.direction() == QAbstractAnimation::Forward) {
        m_gate->show();
        if(!m_gate->isAncestorOf(focusWidget())) {
            m_sleeve->setFocus(Qt::OtherFocusReason);
        }
        update();
        return;
    }
    hide();
    m_backdrop = {};
    // Indexes don't outlive the library they belong to
    m_sleeve->showAlbum(-1, -1);
    m_tracks->showAlbum(-1);
    m_albums->setItems({});
    m_details->showTrack(-1);
}

void Sheet::openAlbum(int album, const QRect& origin, int backToArtist, int direction)
{
    m_album        = album;
    m_artist       = -1;
    m_track        = -1;
    m_backToArtist = backToArtist;

    m_sleeve->scrollToTop();
    m_tracks->scrollToTop();
    m_sleeve->showAlbum(album, backToArtist);
    m_tracks->showAlbum(album);
    m_tracks->show();
    m_albums->hide();
    m_albums->setItems({});
    m_details->showTrack(-1);
    setWide(false, false);
    present(origin, direction);
}

void Sheet::openArtist(int artist, const QRect& origin, int direction)
{
    m_artist       = artist;
    m_album        = -1;
    m_track        = -1;
    m_backToArtist = -1;

    m_sleeve->scrollToTop();
    m_albums->scrollToTop();
    m_sleeve->showArtist(artist);
    m_albums->setItems(m_context->library->artistAlbums(artist));
    m_albums->show();
    m_tracks->hide();
    m_tracks->showAlbum(-1);
    m_details->showTrack(-1);
    setWide(false, false);
    present(origin, direction);
}

void Sheet::openTrack(int track)
{
    const int album = m_context->library->tracks[static_cast<size_t>(track)].albumIndex;
    if(!m_open || m_album != album) {
        openAlbum(album, {}, m_backToArtist);
    }
    m_track = track;
    m_tracks->setSelected(track);
    m_details->showTrack(track);
    setWide(true, m_transition.state() != QAbstractAnimation::Running);
}

void Sheet::setWide(bool wide, bool animate)
{
    if(!wide) {
        m_track = -1;
        m_tracks->setSelected(-1);
    }
    if(wide == m_wide) {
        return;
    }
    m_wide = wide;
    m_widen.stop();
    if(wide) {
        m_detailsFrame->show();
        m_detailsFrame->raise();
    }

    if(!animate || !animationsEnabled(this)) {
        m_detailsFrame->setVisible(wide);
        placePanes();
        if(m_transition.state() == QAbstractAnimation::Running) {
            m_gatePixmap = m_gate->grab();
        }
        update();
        return;
    }
    m_widen.setDirection(wide ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
    m_widen.start();
}

void Sheet::closeDetails()
{
    setWide(false, true);
    m_tracks->setFocus(Qt::OtherFocusReason);
}

void Sheet::close()
{
    if(!m_open) {
        return;
    }
    m_open = false;
    m_widen.stop();
    startTransition(false);
    m_wide  = false;
    m_album = m_artist = m_track = m_backToArtist = -1;
    Q_EMIT closed();
}

void Sheet::goBack()
{
    if(m_track >= 0) {
        closeDetails();
    }
    else if(m_backToArtist >= 0) {
        openArtist(m_backToArtist, {}, -1);
    }
    else {
        close();
    }
}

void Sheet::toggleTimestamps()
{
    m_details->toggleTimestamps();
}

void Sheet::restore(int album, int artist, int track, int backToArtist)
{
    if(!m_open) {
        return;
    }
    m_album        = album;
    m_artist       = artist;
    m_track        = track;
    m_backToArtist = backToArtist;

    if(album >= 0) {
        m_sleeve->showAlbum(album, backToArtist);
        m_tracks->showAlbum(album);
        m_tracks->setSelected(track);
    }
    else {
        m_sleeve->showArtist(artist);
        m_albums->setItems(m_context->library->artistAlbums(artist));
    }
    if(track >= 0) {
        m_details->showTrack(track);
    }
    else {
        m_details->showTrack(-1);
        setWide(false, false);
    }
    m_sleeve->updateTone(false);
    updateBackdrop();
}

void Sheet::contentChanged()
{
    if(!m_open) {
        return;
    }
    m_sleeve->relayout();
    m_sleeve->updateTone(true);
    m_tracks->viewport()->update();
    m_albums->viewport()->update();
    if(m_track >= 0) {
        m_details->relayout();
    }
    updateBackdrop();
}

void Sheet::coloursChanged()
{
    if(!m_open) {
        return;
    }
    for(Pane* pane : std::initializer_list<Pane*>{m_sleeve, m_tracks, m_albums, m_details}) {
        pane->coloursChanged();
    }
    m_sleeve->updateTone(false);
    placePanes();
    updateBackdrop();
}

void Sheet::coversLoaded()
{
    if(!m_open) {
        return;
    }
    for(Pane* pane : std::initializer_list<Pane*>{m_sleeve, m_tracks, m_albums, m_details}) {
        pane->viewport()->update();
    }
    if(!m_backdropTimer.isActive()) {
        m_backdropTimer.start();
    }
}

void Sheet::updateBackdrop()
{
    if(!m_open || m_paintingBackdrop) {
        return;
    }
    const QScopedValueRollback painting{m_paintingBackdrop, true};

    const double dpr = devicePixelRatioF();
    if(m_backdrop.size() != size() * dpr) {
        m_backdrop = QPixmap{size() * dpr};
        m_backdrop.setDevicePixelRatio(dpr);
    }
    QPainter painter{&m_backdrop};
    m_paintBackdrop(painter);
    update();
}

void Sheet::paintEvent(QPaintEvent* event)
{
    QPainter painter{this};
    const double dpr = m_backdrop.devicePixelRatio();
    const QRect area = event->rect();
    painter.drawPixmap(area, m_backdrop, QRectF(QPointF(area.topLeft()) * dpr, QSizeF(area.size()) * dpr).toRect());

    const bool moving     = m_transition.state() == QAbstractAnimation::Running && !m_gatePixmap.isNull();
    const double progress = moving ? m_transition.currentValue().toDouble() : 1.0;
    // The scrim and the sheet's opacity are done before the sheet has reached its size
    const double fade = std::min(1.0, progress * OpenDurationMs / 200.0);

    painter.fillRect(area, QColor{20, 22, 28, static_cast<int>(127 * fade)});

    if(!moving) {
        drawShadow(painter, m_gate->geometry(), 30, 90, 0.45);
        return;
    }

    static const QEasingCurve easing = gateEasing();
    const double scale               = 0.5 + 0.5 * easing.valueForProgress(progress);
    painter.setOpacity(fade);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.translate(m_origin);
    painter.scale(scale, scale);
    painter.translate(-m_origin);
    painter.drawPixmap(m_gate->geometry(), m_gatePixmap);
}

void Sheet::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if(m_open) {
        placePanes();
        updateBackdrop();
    }
}

bool Sheet::justOpened() const
{
    return m_open && m_sinceOpened.elapsed() < QGuiApplication::styleHints()->mouseDoubleClickInterval();
}

void Sheet::mousePressEvent(QMouseEvent* event)
{
    if(!justOpened()) {
        close();
    }
    else if(event->button() == Qt::LeftButton && m_track >= 0) {
        Q_EMIT doubleActivated({.kind = Action::Kind::OpenTrack, .id = m_track, .text = {}});
    }
}

void Sheet::mouseDoubleClickEvent(QMouseEvent* event)
{
    mousePressEvent(event);
}

void Sheet::wheelEvent(QWheelEvent* event)
{
    event->accept();
}

bool Sheet::focusNextPrevChild(bool next)
{
    // Stay inside the sheet
    std::vector<QWidget*> panes{m_sleeve};
    panes.push_back(m_album >= 0 ? static_cast<QWidget*>(m_tracks) : m_albums);
    if(m_track >= 0) {
        panes.push_back(m_details);
    }

    int current{0};
    for(size_t i{0}; i < panes.size(); ++i) {
        if(panes[i] == focusWidget() || panes[i]->isAncestorOf(focusWidget())) {
            current = static_cast<int>(i);
        }
    }
    const int count = static_cast<int>(panes.size());
    panes[static_cast<size_t>((current + (next ? 1 : count - 1)) % count)]->setFocus(next ? Qt::TabFocusReason
                                                                                          : Qt::BacktabFocusReason);
    return true;
}
} // namespace Fooyin::LibraryBrowser

#include "moc_browsersheet.cpp"
