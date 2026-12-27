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

#include "browserpages.h"

#include "coverstore.h"

#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>

#include <algorithm>
#include <cmath>
#include <numeric>

using namespace Qt::StringLiterals;

namespace Fooyin::LibraryBrowser {
namespace {
constexpr auto PageTop        = 26;
constexpr auto PageBottom     = 80;
constexpr auto TableHeader    = 37;
constexpr auto TableRow       = 51;
constexpr auto TableThumbnail = 42;
constexpr auto CellPadding    = 10;
constexpr auto ListRow        = 47;
constexpr size_t ListLength   = 18;

QString text(const char* source)
{
    return OverviewPane::tr(source);
}

struct ColumnSpec
{
    const char* title;
    bool number;
    bool dim;
    //! Fixed width, or a share of what the others leave if negative.
    int width;
};

constexpr std::array<ColumnSpec, static_cast<size_t>(TrackColumn::Count)> ColumnSpecs{{
    {"", false, false, 54},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No."), true, true, 52},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Title"), false, false, -29},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Artist"), false, true, -25},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Album"), false, true, -27},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Year"), true, true, 62},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Genre"), false, true, -23},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Time"), true, false, 74},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "kbps"), true, true, 66},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "BPM"), true, true, 62},
    {QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Tags"), false, false, 84},
}};

constexpr std::array<const char*, FlagCount> FlagLabels{
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No track number"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No lyrics"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Lyrics not time-synced"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No MusicBrainz id"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No BPM"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No composer"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No copyright"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No album artist"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Cover under 500 px"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "Possible duplicate (same artist + title)"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No title"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No artist"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No album"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No genre"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No year"),
    QT_TRANSLATE_NOOP("Fooyin::LibraryBrowser::OverviewPane", "No cover art"),
};
} // namespace

QString flagLabel(Flag flag)
{
    return text(FlagLabels[static_cast<size_t>(flag)]);
}

void drawLyricsMark(QPainter& painter, const QRect& rect, const Colours& colours, bool hasLyrics, bool synced)
{
    const int height = lineHeight(Type::Symbol);
    const QRectF line(rect.left(), rect.center().y() - height / 2.0, rect.width(), height);
    drawText(painter, line, synced ? u"♪"_s : u"¶"_s, Type::Symbol, hasLyrics ? colours.ink : colours.ink3,
             Align::Centre);
}

// ---- WallPane

WallPane::WallPane(Context* context, Mode mode, QWidget* parent)
    : Pane{context, parent}
    , m_mode{mode}
{
    setHoverMargin(10);
}

void WallPane::setMode(Mode mode)
{
    m_mode = mode;
}

void WallPane::setItems(std::vector<int> items)
{
    m_items = std::move(items);
    relayout();
}

void WallPane::setEmptyText(const QString& title, const QString& text, const Action& action, const QString& actionText)
{
    m_emptyTitle      = title;
    m_emptyText       = text;
    m_emptyAction     = action;
    m_emptyActionText = actionText;
}

int WallPane::layoutContent(int width)
{
    m_titles.clear();
    m_rowTops.clear();

    if(m_items.empty()) {
        const int y       = PageTop + 60 + lineHeight(Type::Lede) + 6 + 2 * lineHeight(Type::Body) + 12;
        m_emptyActionRect = {Gutter, y, static_cast<int>(std::ceil(textWidth(m_emptyActionText, Type::Body))),
                             lineHeight(Type::Body) + 4};
        return y + 60;
    }

    const bool sheet  = m_mode == Mode::ArtistAlbums;
    const int minimum = sheet ? 168 : 196;
    const int gapX    = sheet ? 18 : 16;
    const int gapY    = sheet ? 30 : 34;
    const int top     = sheet ? 24 : PageTop;
    const int bottom  = sheet ? 44 : PageBottom;
    const int space   = std::max(minimum, width - 2 * Gutter);
    m_columns         = std::max(1, (space + gapX) / (minimum + gapX));
    m_pitch           = static_cast<double>(space + gapX) / m_columns;
    m_cell            = static_cast<int>(m_pitch) - gapX;

    const int rows
        = static_cast<int>((m_items.size() + static_cast<size_t>(m_columns) - 1) / static_cast<size_t>(m_columns));
    m_rowTops.reserve(static_cast<size_t>(rows) + 1);

    const int title = lineHeight(Type::ItemTitle);
    const int meta  = lineHeight(Type::Small);
    int y{top};

    if(!sheet) {
        const int pitch = m_cell + 10 + title + lineHeight(Type::ItemArtist) + meta + gapY;
        for(int row{0}; row <= rows; ++row) {
            m_rowTops.push_back(y + row * pitch);
        }
        return m_rowTops.back() - gapY + bottom;
    }

    for(const int index : m_items) {
        auto lines = wrapText(library().albums[static_cast<size_t>(index)].title, Type::ItemTitle, m_cell);
        if(lines.size() > 2) {
            QString rest;
            for(size_t i{1}; i < lines.size(); ++i) {
                rest += (i > 1 ? u" "_s : QString{}) + lines[i];
            }
            lines = {lines.front(), rest};
        }
        m_titles.push_back(std::move(lines));
    }
    for(int row{0}; row < rows; ++row) {
        m_rowTops.push_back(y);
        size_t lines{1};
        for(int column{0}; column < m_columns; ++column) {
            if(const auto index = static_cast<size_t>(row * m_columns + column); index < m_titles.size()) {
                lines = std::max(lines, m_titles[index].size());
            }
        }
        y += m_cell + 10 + static_cast<int>(lines) * title + meta + gapY;
    }
    m_rowTops.push_back(y);
    return y - gapY + bottom;
}

int WallPane::rowAt(int y) const
{
    const auto it = std::ranges::upper_bound(m_rowTops, y);
    return std::clamp(static_cast<int>(std::distance(m_rowTops.cbegin(), it)) - 1, 0,
                      std::max(0, static_cast<int>(m_rowTops.size()) - 2));
}

QRect WallPane::itemRect(int index) const
{
    const int row    = index / m_columns;
    const int column = index % m_columns;
    const int gap    = m_mode == Mode::ArtistAlbums ? 30 : 34;
    const int top    = m_rowTops[static_cast<size_t>(row)];
    return {Gutter + static_cast<int>(std::lround(column * m_pitch)), top, m_cell,
            m_rowTops[static_cast<size_t>(row) + 1] - top - gap};
}

void WallPane::paintContent(QPainter& painter, const QRect& visible)
{
    if(m_items.empty()) {
        int y = PageTop + 60;
        drawText(painter, QRectF(Gutter, y, visibleRect().width() - 2 * Gutter, lineHeight(Type::Heading)),
                 m_emptyTitle, Type::Heading, colours().ink);
        y += lineHeight(Type::Lede) + 6;
        for(const QString& line :
            wrapText(m_emptyText, Type::Body, std::min(400, visibleRect().width() - 2 * Gutter))) {
            drawText(painter, QRectF(Gutter, y, visibleRect().width() - 2 * Gutter, lineHeight(Type::Body)), line,
                     Type::Body, colours().ink2);
            y += lineHeight(Type::Body);
        }
        if(m_emptyAction) {
            drawText(painter, m_emptyActionRect, m_emptyActionText, Type::Body, colours().ink);
            painter.fillRect(m_emptyActionRect.left(), m_emptyActionRect.top() + lineHeight(Type::Body) - 2,
                             m_emptyActionRect.width(), 1, colours().ink);
        }
        return;
    }

    const int firstRow = rowAt(visible.top());
    const int lastRow  = rowAt(visible.bottom());
    const int last     = std::min(static_cast<int>(m_items.size()), (lastRow + 1) * m_columns);

    for(int index{firstRow * m_columns}; index < last; ++index) {
        // The hover marker sticks out at the bottom of the cover, not of the item
        if(const QRect rect = itemRect(index); rect.intersects(visible)) {
            paintItem(painter, index, rect);
        }
    }

    if(hovered().action) {
        paintMarker(painter, hovered().rect);
    }
    prefetch(firstRow, lastRow);
}

void WallPane::paintItem(QPainter& painter, int index, const QRect& rect) const
{
    const QRect cover{rect.topLeft(), QSize{m_cell, m_cell}};
    const auto id = static_cast<size_t>(m_items[static_cast<size_t>(index)]);

    int y           = cover.bottom() + 1 + 10;
    const auto line = [&](const QString& text, Type type, const QColor& colour, int x = 0) {
        drawText(painter, QRectF(rect.left() + x, y, rect.width() - x, lineHeight(type)), text, type, colour);
    };

    QString meta;
    QString badge;

    if(m_mode == Mode::Artists) {
        const Artist& artist = library().artists[id];
        drawMosaic(painter, cover, artist, colours().sleeve);
        if(!artist.coverKnown) {
            context()->unreadAlbums.insert(
                artist.albums.begin(), artist.albums.begin() + std::min<std::ptrdiff_t>(4, std::ssize(artist.albums)));
        }
        line(artist.name, Type::ItemTitle, colours().ink);
        y += lineHeight(Type::ItemTitle);
        line(albumsText(static_cast<int>(artist.albums.size())) + u", "_s + tracksText(artist.trackCount),
             Type::ItemArtist, colours().ink2);
        y += lineHeight(Type::ItemArtist);
        meta  = formatLongDuration(artist.duration);
        badge = context()->badge(artist.source);
        line(meta, Type::Small, colours().ink3);
        if(!badge.isEmpty()) {
            line(badge, Type::SmallSemi, colours().mark, static_cast<int>(textWidth(meta, Type::Small)) + 12);
        }
        return;
    }

    const Album& album = library().albums[id];
    drawCover(painter, cover, album.cover, album.coverKnown, album.title, CoverStore::AllCorners);
    if(!album.coverKnown) {
        context()->unreadAlbums.insert(static_cast<int>(id));
    }

    if(m_mode == Mode::ArtistAlbums) {
        for(const QString& title : m_titles[static_cast<size_t>(index)]) {
            line(title, Type::ItemTitle, colours().ink);
            y += lineHeight(Type::ItemTitle);
        }
    }
    else {
        line(album.title, Type::ItemTitle, colours().ink);
        y += lineHeight(Type::ItemTitle);
        line(album.artist, Type::ItemArtist, colours().ink2);
        y += lineHeight(Type::ItemArtist);
    }

    int x{0};
    if(album.year > 0) {
        const QString year = QString::number(album.year);
        line(year, Type::Small, colours().ink3);
        x = static_cast<int>(textWidth(year, Type::Small)) + 12;
    }
    meta = tracksText(static_cast<int>(album.tracks.size()));
    line(meta, Type::Small, colours().ink3, x);
    if(badge = context()->badge(album.source); !badge.isEmpty()) {
        line(badge, Type::SmallSemi, colours().mark, x + static_cast<int>(textWidth(meta, Type::Small)) + 12);
    }
}

void WallPane::paintMarker(QPainter& painter, const QRect& itemRect) const
{
    painter.fillRect(itemRect.left(), itemRect.top() + m_cell + 4, m_cell, 3, colours().mark);
}

void WallPane::paintFocus(QPainter& painter, const Hit& hit)
{
    if(m_items.empty()) {
        Pane::paintFocus(painter, hit);
        return;
    }
    paintMarker(painter, hit.rect);
}

void WallPane::prefetch(int firstRow, int lastRow)
{
    if(m_mode == Mode::Artists) {
        return;
    }
    const int rows   = lastRow - firstRow + 1;
    const double dpr = devicePixelRatioF();
    const auto load  = [&](int row) {
        for(int column{0}; column < m_columns; ++column) {
            const auto index = static_cast<size_t>(row) * static_cast<size_t>(m_columns) + static_cast<size_t>(column);
            if(row >= 0 && index < m_items.size()) {
                covers().prefetch(library().albums[static_cast<size_t>(m_items[index])].cover, {m_cell, m_cell}, dpr);
            }
        }
    };
    for(int i{1}; i <= rows; ++i) {
        load(lastRow + i);
        load(firstRow - i);
    }
}

Hit WallPane::hitTest(const QPoint& pos) const
{
    if(m_items.empty()) {
        return m_emptyActionRect.contains(pos) ? item(0) : Hit{};
    }
    const int column = static_cast<int>((pos.x() - Gutter) / m_pitch);
    const int index  = rowAt(pos.y()) * m_columns + column;
    if(pos.x() < Gutter || column >= m_columns || index >= static_cast<int>(m_items.size())) {
        return {};
    }
    const Hit hit = item(index);
    return hit.rect.contains(pos) ? hit : Hit{};
}

QColor WallPane::background() const
{
    return m_mode == Mode::ArtistAlbums ? colours().sleeve : colours().ground;
}

int WallPane::itemCount() const
{
    return m_items.empty() ? (m_emptyAction ? 1 : 0) : static_cast<int>(m_items.size());
}

Hit WallPane::item(int index) const
{
    if(m_items.empty()) {
        return m_emptyAction ? Hit{.action = m_emptyAction, .rect = m_emptyActionRect, .toolTip = {}} : Hit{};
    }
    const int id = m_items[static_cast<size_t>(index)];
    Hit hit;
    hit.rect = itemRect(index);
    if(m_mode == Mode::Artists) {
        hit.action = {.kind = Action::Kind::OpenArtist, .id = id, .text = {}};
    }
    else {
        hit.action  = {.kind = Action::Kind::OpenAlbum, .id = id, .text = {}};
        hit.toolTip = library().albums[static_cast<size_t>(id)].title;
    }
    return hit;
}

int WallPane::itemInDirection(int index, int key) const
{
    switch(key) {
        case Qt::Key_Down:
            return index + m_columns < static_cast<int>(m_items.size()) ? index + m_columns : index;
        case Qt::Key_Up:
            return index >= m_columns ? index - m_columns : index;
        default:
            return Pane::itemInDirection(index, key);
    }
}

int WallPane::firstVisibleItem() const
{
    if(m_items.empty()) {
        return 0;
    }
    const int row  = rowAt(visibleRect().top());
    const bool cut = m_rowTops[static_cast<size_t>(row)] < visibleRect().top();
    return std::min(static_cast<int>(m_items.size()) - 1, (row + (cut ? 1 : 0)) * m_columns);
}

// ---- TracksPane

TracksPane::TracksPane(Context* context, QWidget* parent)
    : Pane{context, parent}
{
    setHoverMargin(1);
}

void TracksPane::setTracks(std::vector<int> tracks)
{
    m_tracks = std::move(tracks);
    relayout();
}

void TracksPane::setSort(TrackColumn column, bool ascending)
{
    m_sort      = column;
    m_ascending = ascending;
}

int TracksPane::layoutContent(int width)
{
    const int space = std::max(400, width - 2 * Gutter);

    int fixed{0};
    int shares{0};
    for(const auto& spec : ColumnSpecs) {
        (spec.width > 0 ? fixed : shares) += std::abs(spec.width);
    }
    const double unit = static_cast<double>(std::max(0, space - fixed)) / shares;

    double x = Gutter;
    for(size_t i{0}; i < ColumnSpecs.size(); ++i) {
        const double columnWidth = ColumnSpecs[i].width > 0 ? ColumnSpecs[i].width : -ColumnSpecs[i].width * unit;
        m_columns[i]
            = {static_cast<int>(std::lround(x)), static_cast<int>(std::lround(x + columnWidth) - std::lround(x))};
        x += columnWidth;
    }
    return PageTop + TableHeader + static_cast<int>(m_tracks.size()) * TableRow + PageBottom;
}

int TracksPane::headerTop() const
{
    return std::max(0, PageTop - visibleRect().top());
}

int TracksPane::stickyHeight() const
{
    return headerTop() + TableHeader;
}

QRect TracksPane::rowRect(int row) const
{
    return {Gutter, PageTop + TableHeader + row * TableRow, visibleRect().width() - 2 * Gutter, TableRow};
}

void TracksPane::paintContent(QPainter& painter, const QRect& visible)
{
    const int top   = PageTop + TableHeader;
    const int first = std::max(0, (visible.top() - top) / TableRow);
    const int last  = std::min(static_cast<int>(m_tracks.size()) - 1, (visible.bottom() - top) / TableRow);
    const int text  = (TableRow - 1 - lineHeight(Type::Body)) / 2;

    for(int row{first}; row <= last; ++row) {
        const QRect rect      = rowRect(row);
        const TrackRow& track = library().tracks[static_cast<size_t>(m_tracks[static_cast<size_t>(row)])];
        const FileInfo& info  = library().fileInfo(track);

        if(hovered().action.kind == Action::Kind::OpenTrack && hovered().rect == rect) {
            painter.fillRect(rect, colours().wash);
        }
        painter.fillRect(rect.left(), rect.bottom(), rect.width(), 1, colours().rule);

        const QRect thumbnail{rect.left() + 4, rect.top() + 4, TableThumbnail, TableThumbnail};
        if(!info.hash.isEmpty()) {
            drawCover(painter, thumbnail, info.hash, true, track.album, CoverStore::AllCorners);
        }
        else if(!info.known) {
            painter.fillRect(thumbnail, colours().wash);
            context()->unreadAlbums.insert(track.albumIndex);
        }

        const auto cell = [&](TrackColumn column, const QString& value) {
            const auto index       = static_cast<size_t>(column);
            const ColumnSpec& spec = ColumnSpecs[index];
            const auto [x, width]  = m_columns[index];
            drawText(painter,
                     QRectF(x + CellPadding, rect.top() + text, width - 2 * CellPadding, lineHeight(Type::Body)), value,
                     column == TrackColumn::Title ? Type::BodyMedium : Type::Body,
                     spec.dim ? colours().ink2 : colours().ink, spec.number ? Align::Right : Align::Left);
        };
        const auto number = [](int value) {
            return value > 0 ? QString::number(value) : QString{};
        };

        cell(TrackColumn::Number, number(track.trackNumber));
        cell(TrackColumn::Title, track.title);
        cell(TrackColumn::Artist, track.artist);
        cell(TrackColumn::Album, track.album);
        cell(TrackColumn::Year, number(track.year));
        cell(TrackColumn::Genre, track.genre);
        cell(TrackColumn::Duration, formatDuration(track.duration));
        cell(TrackColumn::Bitrate, number(track.bitrate));
        cell(TrackColumn::Bpm, number(track.bpm));

        const int tags = m_columns[static_cast<size_t>(TrackColumn::Tags)].first + CellPadding;
        drawLyricsMark(painter, {tags, rect.top(), 24, TableRow - 1}, colours(), track.hasLyrics, track.lyricsSynced);
        const int symbol = lineHeight(Type::Symbol);
        drawText(painter, QRectF(tags + 24, rect.top() + (TableRow - 1 - symbol) / 2.0, 24, symbol), u"◈"_s,
                 Type::Symbol, track.hasMusicBrainz ? colours().ink : colours().ink3, Align::Centre);
    }
}

void TracksPane::paintOverlay(QPainter& painter)
{
    const int top   = headerTop();
    const int width = visibleRect().width();
    painter.fillRect(0, 0, width, top + TableHeader, colours().ground);
    painter.fillRect(Gutter, top + TableHeader - 1, width - 2 * Gutter, 1, colours().ink3);

    for(size_t i{1}; i < ColumnSpecs.size(); ++i) {
        const auto [x, columnWidth] = m_columns[i];
        const bool sorted           = m_sort == static_cast<TrackColumn>(i);
        const bool hot
            = hovered().action.kind == Action::Kind::SortColumn && hovered().action.id == static_cast<int>(i);
        QString title = text(ColumnSpecs[i].title);
        if(sorted) {
            title += m_ascending ? u" ▲"_s : u" ▼"_s;
        }
        // Numbers are right-aligned, so there's room to the left for the arrow
        const int extra = ColumnSpecs[i].number ? 18 : 0;
        drawText(painter,
                 QRectF(x + CellPadding - extra, top + 8, columnWidth - 2 * CellPadding + extra,
                        lineHeight(Type::SmallSemi)),
                 title, Type::SmallSemi, sorted || hot ? colours().ink : colours().ink2,
                 ColumnSpecs[i].number ? Align::Right : Align::Left);
    }
}

Hit TracksPane::hitTest(const QPoint& pos) const
{
    const int row = (pos.y() - PageTop - TableHeader) / TableRow;
    if(pos.y() < PageTop + TableHeader || row >= static_cast<int>(m_tracks.size()) || !rowRect(row).contains(pos)) {
        return {};
    }
    Hit hit = item(row);

    const int tags = m_columns[static_cast<size_t>(TrackColumn::Tags)].first + CellPadding;
    if(pos.x() >= tags && pos.x() < tags + 48) {
        const TrackRow& track = library().tracks[static_cast<size_t>(hit.action.id)];
        if(pos.x() >= tags + 24) {
            hit.toolTip = track.hasMusicBrainz ? tr("Has MusicBrainz ids") : tr("No MusicBrainz ids");
        }
        else {
            hit.toolTip = !track.hasLyrics   ? tr("No lyrics")
                        : track.lyricsSynced ? tr("Time-synced lyrics")
                                             : tr("Plain lyrics");
        }
    }
    return hit;
}

Hit TracksPane::overlayHitTest(const QPoint& viewportPos) const
{
    const int top = headerTop();
    for(size_t i{1}; i < ColumnSpecs.size(); ++i) {
        const QRect rect{m_columns[i].first, top, m_columns[i].second, TableHeader};
        if(rect.contains(viewportPos)) {
            return {.action  = {.kind = Action::Kind::SortColumn, .id = static_cast<int>(i), .text = {}},
                    .rect    = rect.translated(0, visibleRect().top()),
                    .toolTip = {}};
        }
    }
    return {};
}

int TracksPane::itemCount() const
{
    return static_cast<int>(m_tracks.size());
}

Hit TracksPane::item(int index) const
{
    return {.action  = {.kind = Action::Kind::OpenTrack, .id = m_tracks[static_cast<size_t>(index)], .text = {}},
            .rect    = rowRect(index),
            .toolTip = {}};
}

int TracksPane::firstVisibleItem() const
{
    return std::clamp((visibleRect().top() - PageTop + TableRow - 1) / TableRow, 0, std::max(0, itemCount() - 1));
}

void TracksPane::paintFocus(QPainter& painter, const Hit& hit)
{
    painter.setPen(QPen{colours().mark, 2});
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(hit.rect.adjusted(1, 1, -1, -2));
}

// ---- DocumentPane

void DocumentPane::coloursChanged()
{
    // Nodes hold their colours
    relayout();
}

void DocumentPane::clearNodes()
{
    m_nodes.clear();
    m_focusable.clear();
}

DocumentPane::Node& DocumentPane::addNode(Node node)
{
    if(node.action && (m_nodes.empty() || m_nodes.back().action != node.action)) {
        m_focusable.push_back(static_cast<int>(m_nodes.size()));
    }
    return m_nodes.emplace_back(std::move(node));
}

QRect DocumentPane::addLine(int x, int y, int width, const QString& text, Type type, const QColor& colour,
                            const TextOptions& options)
{
    const int used = std::min(width, static_cast<int>(std::ceil(textWidth(text, type))));

    Node node;
    node.rect      = {options.align == Align::Right    ? x + width - used
                      : options.align == Align::Centre ? x + (width - used) / 2
                                                       : x,
                      y, used, lineHeight(type)};
    node.type      = type;
    node.align     = options.align;
    node.underline = options.underline;
    node.colour    = colour;
    node.text      = text;
    node.toolTip   = options.toolTip;
    node.action    = options.action;
    addNode(node);
    return node.rect;
}

int DocumentPane::addText(int x, int y, int width, const QString& text, Type type, const QColor& colour,
                          const TextOptions& options)
{
    const auto lines    = wrapText(text, type, width);
    const double height = Faces::instance()[type].lineHeight;
    for(size_t i{0}; i < lines.size(); ++i) {
        addLine(x, y + static_cast<int>(std::lround(static_cast<double>(i) * height)), width, lines[i], type, colour,
                options);
    }
    return static_cast<int>(std::lround(static_cast<double>(lines.size()) * height));
}

void DocumentPane::addFill(const QRect& rect, const QColor& colour)
{
    Node node;
    node.kind   = Node::Kind::Fill;
    node.rect   = rect;
    node.colour = colour;
    addNode(node);
}

QString DocumentPane::textAt(const QPoint& pos) const
{
    for(const Node& node : m_nodes) {
        if(node.kind == Node::Kind::Text && node.rect.contains(pos)) {
            return node.text;
        }
    }
    return {};
}

void DocumentPane::paintContent(QPainter& painter, const QRect& visible)
{
    const Node* outlined{nullptr};

    for(const Node& node : m_nodes) {
        if(!node.rect.adjusted(0, 0, 0, 8).intersects(visible)) {
            continue;
        }
        const bool hot = node.action && node.action == hovered().action;

        switch(node.kind) {
            case Node::Kind::Text: {
                drawText(painter, node.rect, node.text, node.type, node.colour);
                if(node.underline == Underline::Always || (node.underline != Underline::None && hot)
                   || node.underline == Underline::Faint) {
                    const Face& face = Faces::instance()[node.type];
                    QColor colour    = node.colour;
                    if(node.underline == Underline::Faint && !hot) {
                        colour = withAlpha(colour, 0.35);
                    }
                    painter.fillRect(QRect{node.rect.left(),
                                           node.rect.top() + static_cast<int>(std::lround(face.baseline)) + 3,
                                           node.rect.width(), 1},
                                     colour);
                }
                break;
            }
            case Node::Kind::Fill:
                painter.fillRect(node.rect, node.colour);
                if(node.outlineOnHover && hot && node.rect == hovered().rect) {
                    outlined = &node;
                }
                break;
            case Node::Kind::Cover:
                drawCover(painter, node.rect, node.cover, node.coverKnown, node.text, CoverStore::AllCorners);
                break;
            case Node::Kind::Mosaic:
                drawMosaic(painter, node.rect, library().artists[static_cast<size_t>(node.id)], colours().sleeve);
                break;
        }
    }

    if(outlined) {
        painter.setPen(QPen{colours().ink, 2});
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF{outlined->rect}.adjusted(-2, -2, 2, 2));
    }
}

Hit DocumentPane::hitTest(const QPoint& pos) const
{
    for(const Node& node : m_nodes) {
        if(node.action && node.rect.contains(pos)) {
            return {.action = node.action, .rect = node.rect, .toolTip = node.toolTip};
        }
    }
    return {};
}

int DocumentPane::itemCount() const
{
    return static_cast<int>(m_focusable.size());
}

Hit DocumentPane::item(int index) const
{
    const Node& node = m_nodes[static_cast<size_t>(m_focusable[static_cast<size_t>(index)])];
    return {.action = node.action, .rect = node.rect, .toolTip = node.toolTip};
}

bool DocumentPane::tabStopsAtItems() const
{
    return true;
}

// ---- OverviewPane

int OverviewPane::layoutContent(int width)
{
    clearNodes();

    const Library& lib = library();
    const int space    = width - 2 * Gutter;
    const auto& ink2   = colours().ink2;
    int y              = PageTop;

    const QString lede
        = tr("%1 on %2 by %3, %4 and %5.")
              .arg(tracksText(static_cast<int>(lib.tracks.size())), albumsText(static_cast<int>(lib.albums.size())),
                   artistsText(static_cast<int>(lib.artists.size())), formatLongDuration(lib.duration),
                   formatSize(lib.fileSize));

    QStringList facts;
    if(lib.sources.size() > 1) {
        QStringList parts;
        for(const Source& source : lib.sources) {
            parts.append(tr("%1 in %2").arg(formatLongDuration(source.duration), source.label));
        }
        const QString last = parts.takeLast();
        facts.append(tr("That is %1 and %2.").arg(parts.join(u", "_s), last));
    }
    if(!lib.years.empty()) {
        const int first = lib.years.front().year;
        const int last  = lib.years.back().year;
        facts.append(lib.averageBitrate > 0 ? tr("Files average %1 kbps, and release years run from %2 to %3.")
                                                  .arg(std::lround(lib.averageBitrate))
                                                  .arg(first)
                                                  .arg(last)
                                            : tr("Release years run from %1 to %2.").arg(first).arg(last));
    }
    else if(lib.averageBitrate > 0) {
        facts.append(tr("Files average %1 kbps.").arg(std::lround(lib.averageBitrate)));
    }

    if(width > 900) {
        constexpr int Gap = 64;
        const int left    = (space - Gap) * 3 / 5;
        const int right   = space - Gap - left;
        // Lines of about equal length look better at this size
        const auto lines = wrapText(lede, Type::Lede, left);
        double balanced  = left;
        while(lines.size() > 1 && balanced > 200 && wrapText(lede, Type::Lede, balanced - 20).size() == lines.size()) {
            balanced -= 20;
        }
        const QString factText = facts.join(u' ');
        const int factWidth    = std::min(right, 490);
        const auto factLines   = static_cast<int>(wrapText(factText, Type::Body, factWidth).size());
        const int ledeHeight   = addText(Gutter, y, static_cast<int>(balanced), lede, Type::Lede, colours().ink);
        const int factHeight   = factLines * lineHeight(Type::Body);
        const int height       = std::max(ledeHeight, factHeight);
        addText(Gutter + left + Gap, y + height - factHeight, factWidth, factText, Type::Body, ink2);
        y += height;
    }
    else {
        y += addText(Gutter, y, space, lede, Type::Lede, colours().ink) + 18;
        y += addText(Gutter, y, std::min(space, 490), facts.join(u' '), Type::Body, ink2);
    }
    y += 56;

    if(!lib.years.empty()) {
        y = layoutYears(y, space) + 60;
    }

    if(width >= 1100) {
        constexpr int Gap = 72;
        const int column  = (space - Gap) / 2;
        const int left    = layoutGenres(Gutter, y, column);
        const int right   = layoutArtists(Gutter + column + Gap, y, column);
        y                 = std::max(left, right) + 60;
    }
    else {
        y = layoutGenres(Gutter, y, space) + 60;
        y = layoutArtists(Gutter, y, space) + 60;
    }

    return layoutGaps(y, space) + 60 + PageBottom;
}

void OverviewPane::addSwatch(const QRect& rect, int album)
{
    const Album& info = library().albums[static_cast<size_t>(album)];
    Node node;
    node.kind           = Node::Kind::Fill;
    node.rect           = rect;
    node.colour         = info.colour.colour.isValid() ? info.colour.colour : QColor{0x88, 0x88, 0x88};
    node.outlineOnHover = true;
    node.action         = {.kind = Action::Kind::OpenAlbum, .id = album, .text = {}};
    node.toolTip        = tr("%1 by %2").arg(info.title, info.artist);
    addNode(std::move(node));
}

int OverviewPane::layoutYears(int y, int width)
{
    const Library& lib = library();
    const auto& peak   = *std::ranges::max_element(lib.years, {}, [](const Year& year) { return year.albums.size(); });

    addLine(Gutter, y, width, tr("Albums by year, in the color of their cover"), Type::Heading, colours().ink);
    y += lineHeight(Type::Heading) + 4;
    y += addText(Gutter, y, std::min(width, 640),
                 tr("One block per album. The busiest year is %1, with %2. Select a block to open the album, or a "
                    "decade to list its albums.")
                     .arg(peak.year)
                     .arg(albumsText(static_cast<int>(peak.albums.size()))),
                 Type::Body, colours().ink2);
    y += 20;

    const int most       = static_cast<int>(peak.albums.size());
    const int blockPitch = std::clamp(280 / std::max(1, most), 3, 15);
    const int height     = std::max(117, most * blockPitch);
    const int bottom     = y + height;

    const int first    = lib.years.front().year;
    const int last     = lib.years.back().year;
    const double pitch = static_cast<double>(width + 3) / (last - first + 1);

    for(const Year& year : lib.years) {
        const int left  = Gutter + static_cast<int>(std::lround((year.year - first) * pitch));
        const int right = Gutter + static_cast<int>(std::lround((year.year - first + 1) * pitch)) - (pitch > 5 ? 3 : 1);
        int blockBottom = bottom;
        for(const int album : year.albums) {
            addSwatch({left, blockBottom - blockPitch + 1, std::max(1, right - left), blockPitch - 1}, album);
            blockBottom -= blockPitch;
        }
    }
    addFill({Gutter, bottom + 3, width, 1}, colours().ink3);

    y = bottom + 4 + 8;
    int lastLabelEnd{-100};
    for(int decade{(first + 9) / 10 * 10}; decade <= last; decade += 10) {
        const int x = Gutter + static_cast<int>(std::lround((decade - first) * pitch));
        if(x < lastLabelEnd + 8) {
            continue;
        }
        TextOptions options;
        options.underline = Underline::Always;
        options.action    = {.kind = Action::Kind::Decade, .id = decade, .text = {}};
        lastLabelEnd      = addLine(x, y, 60, QString::number(decade), Type::Small, colours().ink2, options).right();
    }
    return y + lineHeight(Type::Small);
}

int OverviewPane::layoutGenres(int x, int y, int width)
{
    const auto& genres = library().genres;

    std::vector<int> order(genres.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::stable_sort(order, [&genres](int a, int b) {
        const Genre& left  = genres[static_cast<size_t>(a)];
        const Genre& right = genres[static_cast<size_t>(b)];
        return left.trackCount != right.trackCount ? left.trackCount > right.trackCount : left.rank < right.rank;
    });

    addLine(x, y, width, tr("Genres"), Type::Heading, colours().ink);
    y += lineHeight(Type::Heading) + 4;

    const QString which = order.empty() ? tr("No genre tags were found.")
                        : order.size() > ListLength
                            ? tr("The %1 largest of %2, by track count. Each block is an album.")
                                  .arg(ListLength)
                                  .arg(formatNumber(static_cast<int64_t>(order.size())))
                            : tr("All %1, by track count. Each block is an album.").arg(order.size());
    y += addText(x, y, std::min(width, 640), which, Type::Body, colours().ink2) + 20;
    addFill({x, y, width, 1}, colours().ink3);
    ++y;

    const int nameWidth  = std::clamp(width / 3, 110, 210);
    const int stripLeft  = x + nameWidth + 16;
    const int stripWidth = width - nameWidth - 16 - 16 - 48;

    for(size_t i{0}; i < std::min(ListLength, order.size()); ++i) {
        const Genre& genre = genres[static_cast<size_t>(order[i])];
        const int textTop  = y + (ListRow - 1 - lineHeight(Type::Name)) / 2;

        TextOptions options;
        options.underline = Underline::Hover;
        options.action    = {.kind = Action::Kind::Genre, .id = -1, .text = genre.name};
        options.toolTip   = genre.name;
        addLine(x, textTop, nameWidth, genre.name, Type::Name, colours().ink, options);

        // Blocks shrink to fit, down to one pixel
        const auto count   = static_cast<double>(genre.albums.size());
        const double pitch = std::clamp(stripWidth / count, 1.0, 9.0);
        const int gap      = pitch >= 3.0 ? 1 : 0;
        for(size_t block{0}; block < genre.albums.size(); ++block) {
            const int left  = static_cast<int>(std::lround(static_cast<double>(block) * pitch));
            const int right = static_cast<int>(std::lround(static_cast<double>(block + 1) * pitch)) - gap;
            if(right > stripWidth) {
                break;
            }
            addSwatch({stripLeft + left, y + 11, std::max(1, right - left), 24}, genre.albums[block]);
        }

        addLine(x + width - 60, textTop, 60, formatNumber(genre.trackCount), Type::Body, colours().ink2,
                {.align = Align::Right, .underline = Underline::None, .action = {}, .toolTip = {}});
        y += ListRow;
        addFill({x, y - 1, width, 1}, colours().rule);
    }
    return y;
}

int OverviewPane::layoutArtists(int x, int y, int width)
{
    const auto& artists = library().artists;

    std::vector<int> order(artists.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::stable_sort(order, std::ranges::greater{},
                             [&artists](int index) { return artists[static_cast<size_t>(index)].trackCount; });

    addLine(x, y, width, tr("Most tracks"), Type::Heading, colours().ink);
    y += lineHeight(Type::Heading) + 4;
    y += addText(x, y, std::min(width, 640),
                 order.size() > ListLength
                     ? tr("The %1 artists with the biggest share of the library, with their covers.").arg(ListLength)
                     : tr("The artists with the biggest share of the library, with their covers."),
                 Type::Body, colours().ink2)
       + 20;
    addFill({x, y, width, 1}, colours().ink3);
    ++y;

    const int nameWidth = std::clamp(width / 3, 110, 210);
    for(size_t i{0}; i < std::min(ListLength, order.size()); ++i) {
        const int index      = order[i];
        const Artist& artist = artists[static_cast<size_t>(index)];
        const int textTop    = y + (ListRow - 1 - lineHeight(Type::Name)) / 2;

        TextOptions options;
        options.underline = Underline::Hover;
        options.action    = {.kind = Action::Kind::OpenArtist, .id = index, .text = {}};
        options.toolTip   = artist.name;
        addLine(x, textTop, nameWidth, artist.name, Type::Name, colours().ink, options);

        int left = x + nameWidth + 16;
        for(const QString& cover : artist.covers) {
            Node node;
            node.kind  = Node::Kind::Cover;
            node.rect  = {left, y + 6, 34, 34};
            node.cover = cover;
            addNode(std::move(node));
            left += 37;
        }

        addLine(x + width - 60, textTop, 60, formatNumber(artist.trackCount), Type::Body, colours().ink2,
                {.align = Align::Right, .underline = Underline::None, .action = {}, .toolTip = {}});
        y += ListRow;
        addFill({x, y - 1, width, 1}, colours().rule);
    }
    return y;
}

int OverviewPane::layoutGaps(int y, int width)
{
    const Library& lib = library();

    std::vector<size_t> gaps;
    for(size_t i{0}; i < FlagCount; ++i) {
        if(lib.flagCounts[i] > 0) {
            gaps.push_back(i);
        }
    }

    addLine(Gutter, y, width, tr("Gaps in the tags"), Type::Heading, colours().ink);
    y += lineHeight(Type::Heading) + 4;
    y += addText(Gutter, y, std::min(width, 700),
                 gaps.empty() ? tr("Every track has all the tags that are checked for.")
                              : tr("How many tracks are missing each piece of information. Select a row to list those "
                                   "tracks."),
                 Type::Body, colours().ink2)
       + 20;
    addFill({Gutter, y, width, 1}, colours().ink3);
    ++y;

    constexpr int Gap    = 72;
    const size_t columns = width >= 2 * 440 + Gap ? 2 : 1;
    const int column     = columns == 2 ? (width - Gap) / 2 : width;
    const size_t rows    = (gaps.size() + columns - 1) / columns;
    const int nameWidth  = std::clamp(column / 3, 130, 250);
    const auto total     = static_cast<double>(std::max<size_t>(1, lib.tracks.size()));

    for(size_t i{0}; i < gaps.size(); ++i) {
        const int x     = Gutter + static_cast<int>(i / rows) * (column + Gap);
        const int top   = y + static_cast<int>(i % rows) * ListRow;
        const int count = lib.flagCounts[gaps[i]];
        const auto lines
            = static_cast<int>(wrapText(flagLabel(static_cast<Flag>(gaps[i])), Type::Name, nameWidth).size());
        const int nameTop = top + (ListRow - 1 - std::min(2, lines) * 21) / 2;

        TextOptions options;
        options.underline  = Underline::Hover;
        options.action     = {.kind = Action::Kind::Gap, .id = static_cast<int>(gaps[i]), .text = {}};
        const auto wrapped = wrapText(flagLabel(static_cast<Flag>(gaps[i])), Type::Name, nameWidth);
        for(size_t l{0}; l < wrapped.size(); ++l) {
            addLine(x, nameTop - 2 + static_cast<int>(l) * 21, nameWidth, wrapped[l], Type::Name, colours().ink,
                    options);
        }

        const int percentRight = x + column;
        const int countRight   = percentRight - 40 - 16;
        const int barLeft      = x + nameWidth + 16;
        const int barWidth     = std::max(10, countRight - 52 - 16 - barLeft);
        addFill({barLeft, top + 18, barWidth, 10}, colours().wash);
        addFill({barLeft, top + 18, std::max(1, static_cast<int>(std::lround(barWidth * count / total))), 10},
                colours().gap);

        const int textTop = top + (ListRow - 1 - lineHeight(Type::Body)) / 2;
        const TextOptions right{.align = Align::Right, .underline = Underline::None, .action = {}, .toolTip = {}};
        addLine(countRight - 60, textTop, 60, formatNumber(count), Type::Body, colours().ink2, right);
        addLine(percentRight - 48, textTop, 48, u"%1%"_s.arg(std::lround(count / total * 100.0)), Type::Body,
                colours().ink2, right);
        addFill({x, top + ListRow - 1, column, 1}, colours().rule);
    }
    return y + static_cast<int>(rows) * ListRow;
}
} // namespace Fooyin::LibraryBrowser

#include "moc_browserpages.cpp"
