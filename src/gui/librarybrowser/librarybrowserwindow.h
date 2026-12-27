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

#include "browserheader.h"

#include <QBasicTimer>
#include <QThreadPool>

namespace Fooyin {
class AudioLoader;
class LibraryManager;
class MusicLibrary;
class SettingsManager;
class TrackSelectionController;

namespace LibraryBrowser {
class CoverIndex;
class OverviewPane;
class Sheet;
class TracksPane;
class WallPane;
} // namespace LibraryBrowser

/*!
 * Browses the library by what its tags say: albums as a wall of covers, artists, a sortable track table and an overview
 * of years, genres and gaps in the tags.
 */
class LibraryBrowserWindow : public QWidget
{
    Q_OBJECT

public:
    LibraryBrowserWindow(MusicLibrary* library, LibraryManager* libraryManager,
                         std::shared_ptr<AudioLoader> audioLoader, TrackSelectionController* selectionController,
                         SettingsManager* settings, QWidget* parent = nullptr);
    ~LibraryBrowserWindow() override;

protected:
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void timerEvent(QTimerEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    //! Groups the library's tracks again in the background.
    void rebuild();
    //! Takes over artwork that was read since the last time.
    void refreshCovers();
    void takeLibrary(LibraryBrowser::Library library, uint64_t generation);
    void takeCovers(LibraryBrowser::Library library, uint64_t generation, int elapsedMs);
    void restoreSheet(const LibraryBrowser::Library& previous);

    void setView(LibraryBrowser::View view);
    void applyFilter(bool toTop = true);
    void updateEmptyText();
    void updateColours();
    void layoutPages();
    [[nodiscard]] LibraryBrowser::Pane* currentPage() const;
    void requestCovers();

    void handleAction(const LibraryBrowser::Action& action, const QRect& origin);
    void handleDoubleClick(const LibraryBrowser::Action& action);
    void showContextMenu(const LibraryBrowser::Action& action, const QPoint& pos);
    void configure();

    void saveState() const;
    void restoreState();

    MusicLibrary* m_library;
    LibraryManager* m_libraryManager;
    TrackSelectionController* m_selectionController;
    SettingsManager* m_settings;

    LibraryBrowser::CoverIndex* m_index;
    LibraryBrowser::CoverStore* m_covers;
    LibraryBrowser::Context m_context;

    LibraryBrowser::Header* m_header;
    LibraryBrowser::WallPane* m_wall;
    LibraryBrowser::TracksPane* m_table;
    LibraryBrowser::OverviewPane* m_overview;
    LibraryBrowser::Sheet* m_sheet;

    LibraryBrowser::View m_view{LibraryBrowser::View::Albums};
    LibraryBrowser::Filter m_filter;
    LibraryBrowser::AlbumSort m_albumSort{LibraryBrowser::AlbumSort::Artist};
    LibraryBrowser::ArtistSort m_artistSort{LibraryBrowser::ArtistSort::Name};
    LibraryBrowser::TrackColumn m_trackSort{LibraryBrowser::TrackColumn::Artist};
    bool m_trackSortAscending{true};
    std::vector<int> m_listedTracks;

    QThreadPool m_buildPool;
    uint64_t m_generation{0};
    bool m_dirty{true};
    bool m_overviewDirty{true};
    bool m_refreshing{false};
    bool m_refreshAgain{false};
    QBasicTimer m_rebuildTimer;
    QBasicTimer m_refreshTimer;
    QBasicTimer m_requestTimer;
    int m_refreshDelayMs{250};
};
} // namespace Fooyin
