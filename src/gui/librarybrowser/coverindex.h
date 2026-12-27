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

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QThreadPool>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>

namespace Fooyin {
class AudioLoader;

namespace LibraryBrowser {
/*!
 * Remembers the artwork, dominant cover colour and sidecar files of every track.
 *
 * Files are only read once: results are kept on disk together with one small thumbnail per distinct image, and are used
 * again for as long as neither the file nor its folder changes.
 */
class CoverIndex : public QObject
{
    Q_OBJECT

public:
    CoverIndex(std::shared_ptr<AudioLoader> audioLoader, QString cacheDir, QObject* parent = nullptr);
    ~CoverIndex() override;

    //! Reads the results of earlier runs. Does nothing after the first call. Thread-safe.
    void load();

    //! Thread-safe.
    [[nodiscard]] FileInfo fileInfo(const Track& track) const;
    //! Thread-safe.
    [[nodiscard]] CoverColour colour(const QString& hash) const;

    //! Reads what is missing or outdated for @p tracks in the background, replacing an earlier run.
    void update(const TrackList& tracks);
    //! Moves these tracks to the front, for covers that are on screen.
    void prioritise(const TrackList& tracks);
    [[nodiscard]] bool isRunning() const;
    void stop();

    [[nodiscard]] QString thumbnailPath(const QString& hash) const;
    //! Forgets an image whose thumbnail turned out to be unreadable, so the next update makes it again.
    void forget(const QString& hash);

    //! Most prominent colour of @p cover that is neither close to black, white nor grey, if there is one.
    static CoverColour dominantColour(const QImage& cover);

Q_SIGNALS:
    //! More files have been read. Emitted from a worker thread at most a few times per second.
    void progressed();
    void finished();

private:
    struct Entry
    {
        uint64_t modified{0};
        int64_t folderModified{0};
        FileInfo info;
    };
    struct Folder;
    struct Run;

    void work(const std::shared_ptr<Run>& run);
    void collect(Run& run);
    bool nextTrack(Run& run, Track& track);
    void readTrack(Run& run, const Track& track);
    std::shared_ptr<Folder> folder(Run& run, const QString& path) const;
    [[nodiscard]] static QString folderArt(const Folder& folder);
    //! Makes the thumbnail unless there is one already, and returns the image's original size.
    QSize addImage(const QByteArray& data, const QString& hash);
    void notifyProgress(Run& run);
    void save(const Run& run);

    std::shared_ptr<AudioLoader> m_audioLoader;
    QString m_cacheDir;

    mutable std::mutex m_mutex;
    bool m_loaded{false};
    QHash<QString, Entry> m_entries;
    QHash<QString, CoverColour> m_colours;
    QHash<QString, QSize> m_sizes;
    QSet<QString> m_making;
    std::condition_variable m_made;
    bool m_changed{false};

    std::shared_ptr<Run> m_run;
    QThreadPool m_pool;
};
} // namespace LibraryBrowser
} // namespace Fooyin
