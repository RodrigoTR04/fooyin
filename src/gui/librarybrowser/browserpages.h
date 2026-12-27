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

#pragma once

#include "browserpane.h"

namespace Fooyin::LibraryBrowser {
QString flagLabel(Flag flag);
//! A note for time-synced lyrics, a pilcrow for plain or no lyrics.
void drawLyricsMark(QPainter& painter, const QRect& rect, const Colours& colours, bool hasLyrics, bool synced);

//! Covers in a grid with their titles below.
class WallPane : public Pane
{
    Q_OBJECT

public:
    enum class Mode : uint8_t
    {
        Albums = 0,
        Artists,
        //! Albums of the artist whose sheet is open.
        ArtistAlbums
    };

    WallPane(Context* context, Mode mode, QWidget* parent);

    void setMode(Mode mode);
    void setItems(std::vector<int> items);
    //! Shown if there are no items, with a link to clear the filters if @p clearable.
    void setEmptyText(const QString& title, const QString& text, const Action& action, const QString& actionText);

protected:
    int layoutContent(int width) override;
    void paintContent(QPainter& painter, const QRect& visible) override;
    [[nodiscard]] Hit hitTest(const QPoint& pos) const override;
    [[nodiscard]] QColor background() const override;
    [[nodiscard]] int itemCount() const override;
    [[nodiscard]] Hit item(int index) const override;
    [[nodiscard]] int itemInDirection(int index, int key) const override;
    [[nodiscard]] int firstVisibleItem() const override;
    void paintFocus(QPainter& painter, const Hit& hit) override;

private:
    [[nodiscard]] int rowAt(int y) const;
    [[nodiscard]] QRect itemRect(int index) const;
    void paintItem(QPainter& painter, int index, const QRect& rect) const;
    void paintMarker(QPainter& painter, const QRect& itemRect) const;
    void prefetch(int firstRow, int lastRow);

    Mode m_mode;
    std::vector<int> m_items;
    int m_columns{1};
    int m_cell{196};
    double m_pitch{0.0};
    std::vector<int> m_rowTops;
    //! Titles in an artist's sheet take up to two lines.
    std::vector<std::vector<QString>> m_titles;

    QString m_emptyTitle;
    QString m_emptyText;
    Action m_emptyAction;
    QString m_emptyActionText;
    QRect m_emptyActionRect;
};

//! Every track in a table with sortable columns.
class TracksPane : public Pane
{
    Q_OBJECT

public:
    TracksPane(Context* context, QWidget* parent);

    void setTracks(std::vector<int> tracks);
    void setSort(TrackColumn column, bool ascending);

protected:
    int layoutContent(int width) override;
    void paintContent(QPainter& painter, const QRect& visible) override;
    void paintOverlay(QPainter& painter) override;
    [[nodiscard]] Hit hitTest(const QPoint& pos) const override;
    [[nodiscard]] Hit overlayHitTest(const QPoint& viewportPos) const override;
    [[nodiscard]] int itemCount() const override;
    [[nodiscard]] Hit item(int index) const override;
    [[nodiscard]] int firstVisibleItem() const override;
    [[nodiscard]] int stickyHeight() const override;
    void paintFocus(QPainter& painter, const Hit& hit) override;

private:
    [[nodiscard]] int headerTop() const;
    [[nodiscard]] QRect rowRect(int row) const;

    std::vector<int> m_tracks;
    TrackColumn m_sort{TrackColumn::Artist};
    bool m_ascending{true};
    //! Left edge and width of every column including its padding.
    std::array<std::pair<int, int>, static_cast<size_t>(TrackColumn::Count)> m_columns{};
};

enum class Underline : uint8_t
{
    None = 0,
    Always,
    //! Faint until hovered.
    Faint,
    Hover
};

struct TextOptions
{
    Align align{Align::Left};
    Underline underline{Underline::None};
    Action action;
    QString toolTip;
};

//! Content made up of texts, blocks and covers at fixed places.
class DocumentPane : public Pane
{
    Q_OBJECT

public:
    using Pane::Pane;

    void coloursChanged() override;

protected:
    struct Node
    {
        enum class Kind : uint8_t
        {
            Text = 0,
            Fill,
            Cover,
            Mosaic
        };

        Kind kind{Kind::Text};
        QRect rect;
        Type type{Type::Body};
        Align align{Align::Left};
        Underline underline{Underline::None};
        bool outlineOnHover{false};
        QColor colour;
        QString text;
        QString toolTip;
        Action action;
        //! Album or artist whose cover this is.
        int id{-1};
        QString cover;
        bool coverKnown{true};
    };

    void clearNodes();
    Node& addNode(Node node);
    //! One line, elided if it doesn't fit. The clickable area is as wide as the text.
    QRect addLine(int x, int y, int width, const QString& text, Type type, const QColor& colour,
                  const TextOptions& options = {});
    //! As many lines as needed; returns the height.
    int addText(int x, int y, int width, const QString& text, Type type, const QColor& colour,
                const TextOptions& options = {});
    void addFill(const QRect& rect, const QColor& colour);
    [[nodiscard]] QString textAt(const QPoint& pos) const;

    void paintContent(QPainter& painter, const QRect& visible) override;
    [[nodiscard]] Hit hitTest(const QPoint& pos) const override;
    [[nodiscard]] int itemCount() const override;
    [[nodiscard]] Hit item(int index) const override;
    [[nodiscard]] bool tabStopsAtItems() const override;

private:
    std::vector<Node> m_nodes;
    std::vector<int> m_focusable;
};

//! The library in numbers: albums by year, genres, artists and gaps in the tags.
class OverviewPane : public DocumentPane
{
    Q_OBJECT

public:
    using DocumentPane::DocumentPane;

protected:
    int layoutContent(int width) override;

private:
    int layoutYears(int y, int width);
    int layoutGenres(int x, int y, int width);
    int layoutArtists(int x, int y, int width);
    int layoutGaps(int y, int width);
    void addSwatch(const QRect& rect, int album);
};
} // namespace Fooyin::LibraryBrowser
