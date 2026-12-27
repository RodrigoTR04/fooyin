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

#include "browserlibrary.h"
#include "browserstyle.h"

#include <QAbstractScrollArea>
#include <QPainter>
#include <QVariantAnimation>

#include <memory>
#include <set>

namespace Fooyin::LibraryBrowser {
class CoverStore;

constexpr auto Gutter = 28;

//! Something in the browser that can be clicked.
struct Action
{
    enum class Kind : uint8_t
    {
        None = 0,
        OpenAlbum,
        OpenArtist,
        OpenTrack,
        Genre,
        Decade,
        Gap,
        SortColumn,
        ClearFilters,
        CloseSheet,
        CloseDetails,
        BackToArtist,
        ToggleTimestamps,
        Configure
    };

    Kind kind{Kind::None};
    int id{-1};
    QString text;

    [[nodiscard]] explicit operator bool() const
    {
        return kind != Kind::None;
    }
    bool operator==(const Action& other) const = default;
};

struct Hit
{
    Action action;
    //! In content coordinates.
    QRect rect;
    QString toolTip;
};

//! State shared by every part of the window.
struct Context
{
    std::shared_ptr<const Library> library;
    CoverStore* covers{nullptr};
    Colours colours;
    //! Albums on screen whose artwork hasn't been read yet.
    std::set<int> unreadAlbums;

    //! Name shown on albums that aren't in the first library.
    [[nodiscard]] QString badge(int source) const;
};

/*!
 * A scrolling area that draws its content itself. Only what's visible is ever looked at, so its cost doesn't depend on
 * how much there is to scroll through.
 */
class Pane : public QAbstractScrollArea
{
    Q_OBJECT

public:
    Pane(Context* context, QWidget* parent);

    //! Call after the content has changed.
    void relayout();
    void scrollToTop();
    //! Slides the content in from @p distance pixels aside.
    void slideIn(int distance);
    virtual void coloursChanged();
    void contentHovered();

Q_SIGNALS:
    //! @p origin is the clicked area in global coordinates.
    void activated(const Fooyin::LibraryBrowser::Action& action, const QRect& origin);
    void doubleActivated(const Fooyin::LibraryBrowser::Action& action);
    void contextMenuRequested(const Fooyin::LibraryBrowser::Action& action, const QPoint& pos);

protected:
    //! Arranges the content for @p width and returns its height.
    virtual int layoutContent(int width)                               = 0;
    virtual void paintContent(QPainter& painter, const QRect& visible) = 0;
    //! Drawn on top at the top of the viewport.
    virtual void paintOverlay(QPainter& painter);
    [[nodiscard]] virtual Hit hitTest(const QPoint& pos) const = 0;
    //! For things that stay in place while the content scrolls.
    [[nodiscard]] virtual Hit overlayHitTest(const QPoint& viewportPos) const;
    [[nodiscard]] virtual QColor background() const;

    // Keyboard focus moves over a list of items
    [[nodiscard]] virtual int itemCount() const;
    [[nodiscard]] virtual Hit item(int index) const;
    [[nodiscard]] virtual int itemInDirection(int index, int key) const;
    [[nodiscard]] virtual int firstVisibleItem() const;
    //! Whether Tab stops at every item instead of at the pane as a whole.
    [[nodiscard]] virtual bool tabStopsAtItems() const;
    [[nodiscard]] virtual int stickyHeight() const;
    virtual void paintFocus(QPainter& painter, const Hit& hit);

    [[nodiscard]] const Library& library() const;
    [[nodiscard]] const Colours& colours() const;
    [[nodiscard]] CoverStore& covers() const;
    [[nodiscard]] Context* context() const;
    [[nodiscard]] QRect visibleRect() const;
    [[nodiscard]] const Hit& hovered() const;
    [[nodiscard]] int focusedItem() const;
    [[nodiscard]] QPainter::RenderHints renderHints() const;
    void setHoverMargin(int margin);

    //! Draws a cover or what stands in for it.
    void drawCover(QPainter& painter, const QRect& rect, const QString& hash, bool known, const QString& label,
                   uint8_t corners) const;
    void drawMosaic(QPainter& painter, const QRect& rect, const Artist& artist, const QColor& gap) const;

    bool viewportEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    bool focusNextPrevChild(bool next) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    [[nodiscard]] Hit hitAt(const QPoint& viewportPos) const;
    void updateHover(const QPoint& viewportPos);
    void setHovered(const Hit& hit);
    void updateRect(const QRect& contentRect);
    void setFocusedItem(int index);
    void scrollBy(double pixels);

    Context* m_context;
    int m_contentHeight{0};
    int m_layoutWidth{-1};
    int m_hoverMargin{8};
    Hit m_hovered;
    Hit m_pressed;
    int m_focusedItem{-1};
    bool m_focusVisible{false};
    double m_scrollTarget{0.0};
    QVariantAnimation m_scrollAnimation;
    QVariantAnimation m_slideAnimation;
    int m_slideDistance{0};
};
} // namespace Fooyin::LibraryBrowser
