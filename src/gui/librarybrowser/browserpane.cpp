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

#include "browserpane.h"

#include "coverstore.h"

#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace Fooyin::LibraryBrowser {
namespace {
constexpr auto WheelStep        = 110.0;
constexpr auto ScrollDurationMs = 160;
constexpr auto SlideDurationMs  = 300;

QEasingCurve gateEasing()
{
    QEasingCurve curve{QEasingCurve::BezierSpline};
    curve.addCubicBezierSegment({0.2, 0.7}, {0.2, 1.0}, {1.0, 1.0});
    return curve;
}
} // namespace

QString Context::badge(int source) const
{
    if(!library || library->sources.size() < 2 || source == 0) {
        return {};
    }
    return library->sources[static_cast<size_t>(source)].label;
}

Pane::Pane(Context* context, QWidget* parent)
    : QAbstractScrollArea{parent}
    , m_context{context}
{
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    viewport()->setAutoFillBackground(false);

    m_scrollAnimation.setDuration(ScrollDurationMs);
    m_scrollAnimation.setEasingCurve(QEasingCurve::OutCubic);
    QObject::connect(&m_scrollAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        verticalScrollBar()->setValue(static_cast<int>(std::lround(value.toDouble())));
    });

    m_slideAnimation.setDuration(SlideDurationMs);
    m_slideAnimation.setEasingCurve(gateEasing());
    m_slideAnimation.setStartValue(0.0);
    m_slideAnimation.setEndValue(1.0);
    QObject::connect(&m_slideAnimation, &QVariantAnimation::valueChanged, viewport(), qOverload<>(&QWidget::update));
}

void Pane::relayout()
{
    m_layoutWidth   = viewport()->width();
    m_contentHeight = m_context->library ? layoutContent(m_layoutWidth) : 0;

    auto* bar = verticalScrollBar();
    bar->setPageStep(viewport()->height());
    bar->setSingleStep(40);
    bar->setRange(0, std::max(0, m_contentHeight - viewport()->height()));

    // The bar taking up space changes the width once
    if(viewport()->width() != m_layoutWidth) {
        m_layoutWidth   = viewport()->width();
        m_contentHeight = m_context->library ? layoutContent(m_layoutWidth) : 0;
        bar->setRange(0, std::max(0, m_contentHeight - viewport()->height()));
    }

    if(m_focusedItem >= itemCount()) {
        m_focusedItem = -1;
    }
    m_hovered = {};
    if(viewport()->underMouse()) {
        m_hovered = hitAt(viewport()->mapFromGlobal(QCursor::pos()));
    }
    viewport()->update();
}

void Pane::scrollToTop()
{
    m_scrollAnimation.stop();
    m_focusedItem = -1;
    verticalScrollBar()->setValue(0);
}

void Pane::slideIn(int distance)
{
    if(!animationsEnabled(this)) {
        return;
    }
    m_slideDistance = distance;
    m_slideAnimation.stop();
    m_slideAnimation.start();
}

void Pane::coloursChanged()
{
    viewport()->update();
}

void Pane::contentHovered()
{
    updateHover(viewport()->mapFromGlobal(QCursor::pos()));
}

void Pane::paintOverlay(QPainter& /*painter*/) { }

Hit Pane::overlayHitTest(const QPoint& /*viewportPos*/) const
{
    return {};
}

QColor Pane::background() const
{
    return colours().ground;
}

int Pane::itemCount() const
{
    return 0;
}

Hit Pane::item(int /*index*/) const
{
    return {};
}

int Pane::itemInDirection(int index, int key) const
{
    switch(key) {
        case Qt::Key_Down:
        case Qt::Key_Right:
            return index + 1;
        case Qt::Key_Up:
        case Qt::Key_Left:
            return index - 1;
        default:
            return index;
    }
}

int Pane::firstVisibleItem() const
{
    return 0;
}

bool Pane::tabStopsAtItems() const
{
    return false;
}

int Pane::stickyHeight() const
{
    return 0;
}

void Pane::paintFocus(QPainter& painter, const Hit& hit)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen{colours().mark, 2});
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(QRectF{hit.rect}.adjusted(-3, -3, 3, 3), 2, 2);
}

const Library& Pane::library() const
{
    return *m_context->library;
}

const Colours& Pane::colours() const
{
    return m_context->colours;
}

CoverStore& Pane::covers() const
{
    return *m_context->covers;
}

Context* Pane::context() const
{
    return m_context;
}

QRect Pane::visibleRect() const
{
    return {0, verticalScrollBar()->value(), viewport()->width(), viewport()->height()};
}

const Hit& Pane::hovered() const
{
    return m_hovered;
}

int Pane::focusedItem() const
{
    return m_focusVisible && hasFocus() ? m_focusedItem : -1;
}

QPainter::RenderHints Pane::renderHints() const
{
    return QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform;
}

void Pane::setHoverMargin(int margin)
{
    m_hoverMargin = margin;
}

void Pane::drawCover(QPainter& painter, const QRect& rect, const QString& hash, bool known, const QString& label,
                     uint8_t corners) const
{
    if(covers().draw(painter, rect, hash, corners)) {
        return;
    }
    if(!hash.isEmpty() || !known) {
        painter.fillRect(rect, colours().wash);
        return;
    }

    painter.fillRect(rect, placeholderColour(label));
    if(rect.width() >= 40) {
        const int height = lineHeight(Type::Placeholder);
        const QRectF line{QPointF(rect.left(), rect.center().y() - height / 2.0), QSizeF(rect.width(), height)};
        drawText(painter, line, placeholderLetter(label), Type::Placeholder, QColor{255, 255, 255, 204}, Align::Centre);
    }
}

void Pane::drawMosaic(QPainter& painter, const QRect& rect, const Artist& artist, const QColor& gap) const
{
    const auto count = artist.covers.size();
    if(count < 2) {
        drawCover(painter, rect, count == 1 ? artist.covers.front() : QString{}, artist.coverKnown, artist.name,
                  CoverStore::AllCorners);
        return;
    }

    constexpr int Gap = 2;
    const int left    = (rect.width() - Gap) / 2;
    const int right   = rect.width() - Gap - left;
    const int top     = (rect.height() - Gap) / 2;
    const int bottom  = rect.height() - Gap - top;
    const int x2      = rect.left() + left + Gap;
    const int y2      = rect.top() + top + Gap;

    painter.fillRect(rect.left() + left, rect.top(), Gap, rect.height(), gap);
    if(count > 2) {
        painter.fillRect(count == 3 ? x2 : rect.left(), rect.top() + top, count == 3 ? right : rect.width(), Gap, gap);
    }

    const auto draw = [&](qsizetype index, const QRect& tile, uint8_t corners) {
        drawCover(painter, tile, artist.covers.at(index), true, artist.name, corners);
    };

    const uint8_t leftCorners  = CoverStore::TopLeft | CoverStore::BottomLeft;
    const uint8_t rightCorners = CoverStore::TopRight | CoverStore::BottomRight;
    if(count == 2) {
        draw(0, {rect.left(), rect.top(), left, rect.height()}, leftCorners);
        draw(1, {x2, rect.top(), right, rect.height()}, rightCorners);
    }
    else if(count == 3) {
        draw(0, {rect.left(), rect.top(), left, rect.height()}, leftCorners);
        draw(1, {x2, rect.top(), right, top}, CoverStore::TopRight);
        draw(2, {x2, y2, right, bottom}, CoverStore::BottomRight);
    }
    else {
        draw(0, {rect.left(), rect.top(), left, top}, CoverStore::TopLeft);
        draw(1, {x2, rect.top(), right, top}, CoverStore::TopRight);
        draw(2, {rect.left(), y2, left, bottom}, CoverStore::BottomLeft);
        draw(3, {x2, y2, right, bottom}, CoverStore::BottomRight);
    }
}

bool Pane::viewportEvent(QEvent* event)
{
    if(event->type() == QEvent::ToolTip) {
        const auto* help = static_cast<QHelpEvent*>(event);
        const Hit hit    = hitAt(help->pos());
        if(hit.toolTip.isEmpty()) {
            QToolTip::hideText();
        }
        else {
            QToolTip::showText(help->globalPos(), hit.toolTip, viewport(),
                               hit.rect.translated(0, -verticalScrollBar()->value()));
        }
        return true;
    }
    if(event->type() == QEvent::Leave) {
        setHovered({});
    }
    return QAbstractScrollArea::viewportEvent(event);
}

void Pane::paintEvent(QPaintEvent* event)
{
    QPainter painter{viewport()};
    painter.setRenderHints(renderHints());
    painter.fillRect(event->rect(), background());

    if(!m_context->library) {
        return;
    }

    const bool sliding = m_slideAnimation.state() == QAbstractAnimation::Running;
    if(sliding) {
        const double progress = m_slideAnimation.currentValue().toDouble();
        painter.setOpacity(progress);
        painter.translate(m_slideDistance * (1.0 - progress), 0);
    }

    const int offset = verticalScrollBar()->value();
    painter.save();
    painter.translate(0, -offset);
    paintContent(painter, sliding ? visibleRect() : event->rect().translated(0, offset));

    if(const int focused = focusedItem(); focused >= 0) {
        paintFocus(painter, item(focused));
    }
    painter.restore();

    paintOverlay(painter);
}

void Pane::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    if(viewport()->width() != m_layoutWidth) {
        relayout();
    }
    else {
        verticalScrollBar()->setPageStep(viewport()->height());
        verticalScrollBar()->setRange(0, std::max(0, m_contentHeight - viewport()->height()));
    }
}

void Pane::mouseMoveEvent(QMouseEvent* event)
{
    updateHover(event->position().toPoint());
}

void Pane::mousePressEvent(QMouseEvent* event)
{
    m_focusVisible = false;
    if(event->button() == Qt::LeftButton) {
        m_pressed = hitAt(event->position().toPoint());
    }
    viewport()->update();
}

void Pane::mouseReleaseEvent(QMouseEvent* event)
{
    if(event->button() != Qt::LeftButton) {
        return;
    }
    const Hit hit     = hitAt(event->position().toPoint());
    const Hit pressed = std::exchange(m_pressed, {});
    if(hit.action && hit.action == pressed.action) {
        const QPoint origin = viewport()->mapToGlobal(QPoint{0, -verticalScrollBar()->value()});
        Q_EMIT activated(hit.action, hit.rect.translated(origin));
    }
}

void Pane::mouseDoubleClickEvent(QMouseEvent* event)
{
    if(event->button() == Qt::LeftButton) {
        if(const Hit hit = hitAt(event->position().toPoint()); hit.action) {
            Q_EMIT doubleActivated(hit.action);
        }
    }
}

void Pane::contextMenuEvent(QContextMenuEvent* event)
{
    Hit hit;
    QPoint pos = event->globalPos();
    if(event->reason() == QContextMenuEvent::Keyboard) {
        if(m_focusedItem >= 0 && m_focusedItem < itemCount()) {
            hit = item(m_focusedItem);
            pos = viewport()->mapToGlobal(hit.rect.center() - QPoint{0, verticalScrollBar()->value()});
        }
    }
    else {
        hit = hitAt(viewport()->mapFromGlobal(event->globalPos()));
    }
    Q_EMIT contextMenuRequested(hit.action, pos);
}

void Pane::wheelEvent(QWheelEvent* event)
{
    if(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
        event->ignore();
        return;
    }

    // Touchpads already scroll smoothly
    if(const QPoint pixels = event->pixelDelta(); !pixels.isNull()) {
        m_scrollAnimation.stop();
        verticalScrollBar()->setValue(verticalScrollBar()->value() - pixels.y());
    }
    else {
        scrollBy(-event->angleDelta().y() / 120.0 * WheelStep);
    }
    event->accept();
}

void Pane::scrollBy(double pixels)
{
    auto* bar = verticalScrollBar();
    if(!animationsEnabled(this)) {
        bar->setValue(bar->value() + static_cast<int>(std::lround(pixels)));
        return;
    }

    const bool running = m_scrollAnimation.state() == QAbstractAnimation::Running;
    m_scrollTarget
        = std::clamp((running ? m_scrollTarget : bar->value()) + pixels, 0.0, static_cast<double>(bar->maximum()));
    m_scrollAnimation.stop();
    m_scrollAnimation.setStartValue(static_cast<double>(bar->value()));
    m_scrollAnimation.setEndValue(m_scrollTarget);
    m_scrollAnimation.start();
}

void Pane::keyPressEvent(QKeyEvent* event)
{
    const int count = m_context->library ? itemCount() : 0;

    switch(event->key()) {
        case Qt::Key_PageDown:
            scrollBy(viewport()->height() * 0.9);
            return;
        case Qt::Key_PageUp:
            scrollBy(-viewport()->height() * 0.9);
            return;
        case Qt::Key_Home:
            scrollBy(-1e9);
            return;
        case Qt::Key_End:
            scrollBy(1e9);
            return;
        case Qt::Key_Down:
        case Qt::Key_Up:
        case Qt::Key_Left:
        case Qt::Key_Right:
            if(count > 0) {
                const int index = m_focusedItem < 0 ? firstVisibleItem() : itemInDirection(m_focusedItem, event->key());
                m_focusVisible  = true;
                setFocusedItem(std::clamp(index, 0, count - 1));
                return;
            }
            break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            if(m_focusedItem >= 0 && m_focusedItem < count) {
                const Hit hit       = item(m_focusedItem);
                const QPoint origin = viewport()->mapToGlobal(QPoint{0, -verticalScrollBar()->value()});
                Q_EMIT activated(hit.action, hit.rect.translated(origin));
                return;
            }
            break;
        default:
            break;
    }
    // Left to the window
    event->ignore();
}

void Pane::focusInEvent(QFocusEvent* event)
{
    if(event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason) {
        m_focusVisible = true;
        if(const int count = m_context->library ? itemCount() : 0; count > 0) {
            if(tabStopsAtItems()) {
                setFocusedItem(event->reason() == Qt::TabFocusReason ? 0 : count - 1);
            }
            else if(m_focusedItem < 0 || !item(m_focusedItem).rect.intersects(visibleRect())) {
                setFocusedItem(firstVisibleItem());
            }
        }
    }
    viewport()->update();
}

void Pane::focusOutEvent(QFocusEvent* /*event*/)
{
    viewport()->update();
}

bool Pane::focusNextPrevChild(bool next)
{
    if(tabStopsAtItems() && hasFocus() && m_context->library) {
        const int index = m_focusedItem + (next ? 1 : -1);
        if(index >= 0 && index < itemCount()) {
            m_focusVisible = true;
            setFocusedItem(index);
            return true;
        }
    }
    return QAbstractScrollArea::focusNextPrevChild(next);
}

void Pane::scrollContentsBy(int /*dx*/, int /*dy*/)
{
    viewport()->update();
    // What's under the pointer has changed
    if(viewport()->underMouse()) {
        m_hovered = hitAt(viewport()->mapFromGlobal(QCursor::pos()));
    }
}

Hit Pane::hitAt(const QPoint& viewportPos) const
{
    if(!m_context->library || !viewport()->rect().contains(viewportPos)) {
        return {};
    }
    if(viewportPos.y() < stickyHeight()) {
        return overlayHitTest(viewportPos);
    }
    return hitTest(viewportPos + QPoint{0, verticalScrollBar()->value()});
}

void Pane::updateHover(const QPoint& viewportPos)
{
    setHovered(hitAt(viewportPos));
}

void Pane::setHovered(const Hit& hit)
{
    if(hit.action == m_hovered.action && hit.rect == m_hovered.rect) {
        return;
    }
    const Hit previous = std::exchange(m_hovered, hit);
    updateRect(previous.rect);
    updateRect(hit.rect);
    viewport()->setCursor(hit.action ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void Pane::updateRect(const QRect& contentRect)
{
    if(!contentRect.isEmpty()) {
        viewport()->update(contentRect.translated(0, -verticalScrollBar()->value())
                               .adjusted(-m_hoverMargin, -m_hoverMargin, m_hoverMargin, m_hoverMargin));
        if(stickyHeight() > 0) {
            viewport()->update(0, 0, viewport()->width(), stickyHeight());
        }
    }
}

void Pane::setFocusedItem(int index)
{
    m_focusedItem = index;

    const QRect rect = item(index).rect.adjusted(0, -12, 0, 12);
    auto* bar        = verticalScrollBar();
    m_scrollAnimation.stop();
    if(rect.top() < bar->value() + stickyHeight()) {
        bar->setValue(rect.top() - stickyHeight());
    }
    else if(rect.bottom() > bar->value() + viewport()->height()) {
        bar->setValue(rect.bottom() - viewport()->height());
    }
    viewport()->update();
}
} // namespace Fooyin::LibraryBrowser

#include "moc_browserpane.cpp"
