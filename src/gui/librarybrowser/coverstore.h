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

#include <QBasicTimer>
#include <QCache>
#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QThreadPool>

#include <deque>

class QPainter;

namespace Fooyin::LibraryBrowser {
class CoverIndex;

/*!
 * Covers scaled, cropped and rounded for the exact size they're drawn at, so painting one is a plain copy.
 * They're loaded on worker threads, the most recently requested first.
 */
class CoverStore : public QObject
{
    Q_OBJECT

public:
    enum Corner : uint8_t
    {
        TopLeft     = 1 << 0,
        TopRight    = 1 << 1,
        BottomLeft  = 1 << 2,
        BottomRight = 1 << 3,
        AllCorners  = TopLeft | TopRight | BottomLeft | BottomRight
    };

    explicit CoverStore(CoverIndex* index, QObject* parent = nullptr);
    ~CoverStore() override;

    //! Draws the cover, or requests it and returns false if there's nothing to show yet.
    bool draw(QPainter& painter, const QRect& rect, const QString& hash, uint8_t corners = AllCorners);
    //! Loads a cover that will probably be needed soon.
    void prefetch(const QString& hash, const QSize& size, double dpr, uint8_t corners = AllCorners);

    //! While sizes change constantly, covers that are already loaded are stretched instead of loaded again.
    void setResizing();
    void clear();

Q_SIGNALS:
    void loaded();

protected:
    void timerEvent(QTimerEvent* event) override;

private:
    struct Key
    {
        QString hash;
        QSize size;
        uint8_t corners{0};

        bool operator==(const Key& other) const = default;
        friend size_t qHash(const Key& key, size_t seed = 0)
        {
            return qHashMulti(seed, key.hash, key.size.width(), key.size.height(), key.corners);
        }
    };

    void request(const Key& key, bool urgent);
    void startNext();
    void finish(const Key& key, const QImage& image, uint64_t generation);
    static QImage loadImage(const QString& path, const Key& key, double radius);

    CoverIndex* m_index;
    QThreadPool m_pool;
    QCache<Key, QPixmap> m_pixmaps;
    //! The last size each cover was loaded at.
    QHash<QString, Key> m_latest;
    std::deque<Key> m_queue;
    QSet<Key> m_pending;
    QSet<QString> m_failed;
    double m_dpr{1.0};
    int m_active{0};
    uint64_t m_generation{0};
    QBasicTimer m_resizeTimer;
};
} // namespace Fooyin::LibraryBrowser
