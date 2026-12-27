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

#include "coverstore.h"

#include "coverindex.h"

#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QTimerEvent>

#include <algorithm>

namespace Fooyin::LibraryBrowser {
namespace {
constexpr auto CacheLimitKb    = 96 * 1024;
constexpr size_t MaxQueued     = 256;
constexpr auto ResizeSettleMs  = 120;
constexpr double CoverRounding = 2.0;

QPainterPath roundedPath(const QRectF& rect, double radius, uint8_t corners)
{
    const auto corner = [corners, radius](CoverStore::Corner which) {
        return corners & which ? radius : 0.0;
    };
    const double tl = corner(CoverStore::TopLeft);
    const double tr = corner(CoverStore::TopRight);
    const double br = corner(CoverStore::BottomRight);
    const double bl = corner(CoverStore::BottomLeft);

    QPainterPath path;
    path.moveTo(rect.left() + tl, rect.top());
    path.lineTo(rect.right() - tr, rect.top());
    path.quadTo(rect.topRight(), {rect.right(), rect.top() + tr});
    path.lineTo(rect.right(), rect.bottom() - br);
    path.quadTo(rect.bottomRight(), {rect.right() - br, rect.bottom()});
    path.lineTo(rect.left() + bl, rect.bottom());
    path.quadTo(rect.bottomLeft(), {rect.left(), rect.bottom() - bl});
    path.lineTo(rect.left(), rect.top() + tl);
    path.quadTo(rect.topLeft(), {rect.left() + tl, rect.top()});
    return path;
}
} // namespace

CoverStore::CoverStore(CoverIndex* index, QObject* parent)
    : QObject{parent}
    , m_index{index}
    , m_pixmaps{CacheLimitKb}
{
    m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 2, 6));
}

CoverStore::~CoverStore()
{
    m_queue.clear();
    m_pool.waitForDone();
}

bool CoverStore::draw(QPainter& painter, const QRect& rect, const QString& hash, uint8_t corners)
{
    if(hash.isEmpty() || rect.isEmpty()) {
        return false;
    }

    m_dpr = painter.device()->devicePixelRatioF();
    const Key key{hash, (QSizeF{rect.size()} * m_dpr).toSize(), corners};

    if(const auto* pixmap = m_pixmaps.object(key)) {
        painter.drawPixmap(rect.topLeft(), *pixmap);
        return true;
    }

    const auto latest = m_latest.constFind(hash);
    const auto* other = latest != m_latest.cend() ? m_pixmaps.object(*latest) : nullptr;

    if(!other || !m_resizeTimer.isActive()) {
        request(key, true);
    }
    if(other) {
        painter.drawPixmap(rect, *other);
        return true;
    }
    return false;
}

void CoverStore::prefetch(const QString& hash, const QSize& size, double dpr, uint8_t corners)
{
    if(hash.isEmpty() || size.isEmpty() || m_resizeTimer.isActive()) {
        return;
    }
    const Key key{hash, (QSizeF{size} * dpr).toSize(), corners};
    if(!m_pixmaps.contains(key)) {
        request(key, false);
    }
}

void CoverStore::setResizing()
{
    m_resizeTimer.start(ResizeSettleMs, this);
}

void CoverStore::clear()
{
    ++m_generation;
    m_queue.clear();
    m_pending.clear();
    m_failed.clear();
    m_latest.clear();
    m_pixmaps.clear();
}

void CoverStore::timerEvent(QTimerEvent* event)
{
    if(event->timerId() == m_resizeTimer.timerId()) {
        m_resizeTimer.stop();
        // Everything visible is drawn again and requested at its final size
        Q_EMIT loaded();
        return;
    }
    QObject::timerEvent(event);
}

void CoverStore::request(const Key& key, bool urgent)
{
    if(m_failed.contains(key.hash)) {
        return;
    }
    if(m_pending.contains(key)) {
        if(urgent) {
            const auto it = std::ranges::find(m_queue, key);
            if(it != m_queue.end() && it != m_queue.begin()) {
                m_queue.erase(it);
                m_queue.push_front(key);
            }
        }
        return;
    }

    m_pending.insert(key);
    if(urgent) {
        m_queue.push_front(key);
    }
    else {
        m_queue.push_back(key);
    }
    // Requests that were scrolled past long ago
    while(m_queue.size() > MaxQueued) {
        m_pending.remove(m_queue.back());
        m_queue.pop_back();
    }
    startNext();
}

void CoverStore::startNext()
{
    while(m_active < m_pool.maxThreadCount() && !m_queue.empty()) {
        const Key key = m_queue.front();
        m_queue.pop_front();
        ++m_active;

        m_pool.start([this, key, path = m_index->thumbnailPath(key.hash), radius = CoverRounding * m_dpr,
                      generation = m_generation]() {
            const QImage image = loadImage(path, key, radius);
            QMetaObject::invokeMethod(
                this, [this, key, image, generation]() { finish(key, image, generation); }, Qt::QueuedConnection);
        });
    }
}

void CoverStore::finish(const Key& key, const QImage& image, uint64_t generation)
{
    --m_active;

    if(generation == m_generation) {
        m_pending.remove(key);
        if(image.isNull()) {
            m_failed.insert(key.hash);
            m_index->forget(key.hash);
        }
        else {
            auto* pixmap = new QPixmap{QPixmap::fromImage(image)};
            pixmap->setDevicePixelRatio(m_dpr);
            const auto cost = std::max<qsizetype>(1, image.sizeInBytes() / 1024);
            if(m_pixmaps.insert(key, pixmap, static_cast<int>(cost))) {
                m_latest.insert(key.hash, key);
            }
        }
        Q_EMIT loaded();
    }

    startNext();
}

QImage CoverStore::loadImage(const QString& path, const Key& key, double radius)
{
    QImageReader reader{path};
    const QSize original = reader.size();
    if(!original.isValid()) {
        return {};
    }

    // Fill the whole area and cut off what sticks out
    const QSize scaled = original.scaled(key.size, Qt::KeepAspectRatioByExpanding).expandedTo(key.size);
    reader.setScaledSize(scaled);
    const QImage image = reader.read();
    if(image.isNull()) {
        return {};
    }

    QImage result{key.size, QImage::Format_ARGB32_Premultiplied};
    result.fill(Qt::transparent);

    QPainter painter{&result};
    const QPoint offset{(key.size.width() - scaled.width()) / 2, (key.size.height() - scaled.height()) / 2};
    QBrush brush{image};
    brush.setTransform(QTransform::fromTranslate(offset.x(), offset.y()));
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillPath(roundedPath(QRectF{result.rect()}, radius, key.corners), brush);
    painter.end();

    return result;
}
} // namespace Fooyin::LibraryBrowser

#include "moc_coverstore.cpp"
