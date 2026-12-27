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

#include "librarybrowserwindow.h"

#include "browserpages.h"
#include "browsersheet.h"
#include "coverindex.h"
#include "coverstore.h"

#include <core/coresettings.h>
#include <core/library/librarymanager.h>
#include <core/library/musiclibrary.h>
#include <gui/guiconstants.h>
#include <gui/trackselectioncontroller.h>
#include <utils/fypaths.h>
#include <utils/settings/settingsdialogcontroller.h>
#include <utils/settings/settingsmanager.h>
#include <utils/utils.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Fooyin {
using namespace LibraryBrowser;

namespace {
constexpr auto RebuildDelayMs = 200;
constexpr auto RequestDelayMs = 60;

constexpr auto GeometryKey           = "LibraryBrowser/Geometry"_L1;
constexpr auto ViewKey               = "LibraryBrowser/View"_L1;
constexpr auto AlbumSortKey          = "LibraryBrowser/AlbumSort"_L1;
constexpr auto ArtistSortKey         = "LibraryBrowser/ArtistSort"_L1;
constexpr auto TrackSortKey          = "LibraryBrowser/TrackSort"_L1;
constexpr auto TrackSortAscendingKey = "LibraryBrowser/TrackSortAscending"_L1;

template <typename Enum>
Enum readEnum(const QSettings& settings, QAnyStringView key, Enum last)
{
    return static_cast<Enum>(std::clamp(settings.value(key, 0).toInt(), 0, static_cast<int>(last)));
}
} // namespace

LibraryBrowserWindow::LibraryBrowserWindow(MusicLibrary* library, LibraryManager* libraryManager,
                                           std::shared_ptr<AudioLoader> audioLoader,
                                           TrackSelectionController* selectionController, SettingsManager* settings,
                                           QWidget* parent)
    : QWidget{parent, Qt::Window}
    , m_library{library}
    , m_libraryManager{libraryManager}
    , m_selectionController{selectionController}
    , m_settings{settings}
    , m_index{new CoverIndex(std::move(audioLoader), Utils::cachePath(u"librarybrowser"_s), this)}
    , m_covers{new CoverStore(m_index, this)}
{
    setWindowTitle(tr("Music Library"));
    setObjectName(u"LibraryBrowserWindow"_s);
    setMinimumSize(720, 480);

    m_context.covers  = m_covers;
    m_context.colours = Colours::fromPalette(qApp->palette());
    m_buildPool.setMaxThreadCount(1);

    m_header   = new Header(&m_context, this);
    m_wall     = new WallPane(&m_context, WallPane::Mode::Albums, this);
    m_table    = new TracksPane(&m_context, this);
    m_overview = new OverviewPane(&m_context, this);
    m_sheet    = new Sheet(
        &m_context,
        [this](QPainter& painter) {
            m_header->render(&painter, m_header->pos());
            if(auto* page = currentPage()) {
                page->render(&painter, page->pos());
            }
        },
        this);

    for(Pane* page : std::initializer_list<Pane*>{m_wall, m_table, m_overview}) {
        page->hide();
        QObject::connect(page, &Pane::activated, this, &LibraryBrowserWindow::handleAction);
        QObject::connect(page, &Pane::doubleActivated, this, &LibraryBrowserWindow::handleDoubleClick);
        QObject::connect(page, &Pane::contextMenuRequested, this, &LibraryBrowserWindow::showContextMenu);
    }
    QObject::connect(m_sheet, &Sheet::activated, this, &LibraryBrowserWindow::handleAction);
    QObject::connect(m_sheet, &Sheet::doubleActivated, this, &LibraryBrowserWindow::handleDoubleClick);
    QObject::connect(m_sheet, &Sheet::contextMenuRequested, this, &LibraryBrowserWindow::showContextMenu);
    QObject::connect(m_sheet, &Sheet::closed, this, [this]() {
        if(auto* page = currentPage()) {
            page->setFocus(Qt::OtherFocusReason);
        }
    });

    QObject::connect(m_header, &Header::viewPicked, this, &LibraryBrowserWindow::setView);
    QObject::connect(m_header, &Header::heightChanged, this, &LibraryBrowserWindow::layoutPages);
    QObject::connect(m_header, &Header::configureRequested, this, &LibraryBrowserWindow::configure);
    QObject::connect(m_header, &Header::searchChanged, this, [this](const QString& text) {
        m_filter.text = text;
        applyFilter();
    });
    QObject::connect(m_header, &Header::genrePicked, this, [this](const QString& genre) {
        m_filter.genre = genre;
        applyFilter();
    });
    QObject::connect(m_header, &Header::yearsPicked, this, [this](std::optional<std::pair<int, int>> years) {
        m_filter.years = years;
        applyFilter();
    });
    QObject::connect(m_header, &Header::gapCleared, this, [this]() {
        m_filter.flag.reset();
        applyFilter();
    });
    QObject::connect(m_header, &Header::albumSortPicked, this, [this](AlbumSort sort) {
        m_albumSort = sort;
        m_header->setSort(m_albumSort, m_artistSort);
        applyFilter();
    });
    QObject::connect(m_header, &Header::artistSortPicked, this, [this](ArtistSort sort) {
        m_artistSort = sort;
        m_header->setSort(m_albumSort, m_artistSort);
        applyFilter();
    });

    QObject::connect(m_covers, &CoverStore::loaded, this, [this]() {
        if(m_sheet->isOpen()) {
            m_sheet->coversLoaded();
        }
        else if(auto* page = currentPage()) {
            page->viewport()->update();
        }
    });

    const auto scheduleRefresh = [this]() {
        if(!m_refreshTimer.isActive()) {
            m_refreshTimer.start(m_refreshDelayMs, this);
        }
    };
    QObject::connect(m_index, &CoverIndex::progressed, this, scheduleRefresh, Qt::QueuedConnection);
    QObject::connect(m_index, &CoverIndex::finished, this, scheduleRefresh, Qt::QueuedConnection);

    const auto libraryChanged = [this]() {
        m_dirty = true;
        if(isVisible()) {
            m_rebuildTimer.start(RebuildDelayMs, this);
        }
    };
    QObject::connect(m_library, &MusicLibrary::tracksLoaded, this, libraryChanged);
    QObject::connect(m_library, &MusicLibrary::tracksAdded, this, libraryChanged);
    QObject::connect(m_library, &MusicLibrary::tracksMetadataChanged, this, libraryChanged);
    QObject::connect(m_library, &MusicLibrary::tracksDeleted, this, libraryChanged);
    QObject::connect(m_libraryManager, &LibraryManager::librariesChanged, this, libraryChanged);
    QObject::connect(m_libraryManager, &LibraryManager::libraryRenamed, this, libraryChanged);

    updateColours();
    restoreState();
}

LibraryBrowserWindow::~LibraryBrowserWindow()
{
    if(isVisible()) {
        saveState();
    }
    m_index->stop();
    m_buildPool.waitForDone();

    // These use the context, which goes away before child widgets do
    delete m_sheet;
    delete m_header;
    delete m_wall;
    delete m_table;
    delete m_overview;
}

void LibraryBrowserWindow::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if(event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::ThemeChange) {
        updateColours();
    }
}

void LibraryBrowserWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if(event->spontaneous()) {
        return;
    }
    updateColours();
    if(m_dirty) {
        rebuild();
    }
}

void LibraryBrowserWindow::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    if(!event->spontaneous()) {
        saveState();
        m_covers->clear();
    }
}

void LibraryBrowserWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if(event->oldSize().isValid()) {
        m_covers->setResizing();
    }
    m_header->setGeometry(0, 0, width(), m_header->height());
    layoutPages();
    m_sheet->setGeometry(rect());
}

void LibraryBrowserWindow::paintEvent(QPaintEvent* event)
{
    QPainter painter{this};
    painter.fillRect(event->rect(), m_context.colours.ground);
}

void LibraryBrowserWindow::keyPressEvent(QKeyEvent* event)
{
    const bool typing = m_header->searchField()->hasFocus();

    if(event->key() == Qt::Key_Escape) {
        if(m_sheet->isOpen()) {
            m_sheet->goBack();
        }
        else if(typing) {
            if(auto* page = currentPage()) {
                page->setFocus(Qt::OtherFocusReason);
            }
        }
        return;
    }
    const bool find = event->matches(QKeySequence::Find);
    if((find || (event->key() == Qt::Key_Slash && !typing)) && !m_sheet->isOpen()) {
        m_header->focusSearch();
        return;
    }
    if(event->matches(QKeySequence::Close)) {
        close();
        return;
    }
    if(typing && (event->key() == Qt::Key_Down || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        if(auto* page = currentPage()) {
            page->setFocus(Qt::TabFocusReason);
        }
        return;
    }
    QWidget::keyPressEvent(event);
}

void LibraryBrowserWindow::timerEvent(QTimerEvent* event)
{
    if(event->timerId() == m_rebuildTimer.timerId()) {
        m_rebuildTimer.stop();
        rebuild();
    }
    else if(event->timerId() == m_refreshTimer.timerId()) {
        m_refreshTimer.stop();
        refreshCovers();
    }
    else if(event->timerId() == m_requestTimer.timerId()) {
        requestCovers();
    }
    else {
        QWidget::timerEvent(event);
    }
}

void LibraryBrowserWindow::rebuild()
{
    m_dirty = false;

    const uint64_t generation = ++m_generation;
    m_buildPool.start([this, generation, tracks = m_library->libraryTracks(),
                       libraries = m_libraryManager->allLibraries()]() {
        m_index->load();
        Library library = Library::build(tracks, libraries);
        library.applyFiles([this](const Track& track) { return m_index->fileInfo(track); },
                           [this](const QString& hash) { return m_index->colour(hash); });
        QMetaObject::invokeMethod(
            this,
            [this, generation, library = std::move(library)]() mutable { takeLibrary(std::move(library), generation); },
            Qt::QueuedConnection);
    });
}

void LibraryBrowserWindow::takeLibrary(Library library, uint64_t generation)
{
    if(generation != m_generation) {
        return;
    }

    const auto previous = m_context.library;
    m_context.library   = std::make_shared<const Library>(std::move(library));
    m_context.unreadAlbums.clear();

    m_overviewDirty = true;
    m_header->libraryChanged();
    applyFilter(!previous);
    if(previous) {
        restoreSheet(*previous);
    }

    // Read one track of every album first, so all covers are there as soon as possible
    const Library& current = *m_context.library;
    TrackList files;
    files.reserve(current.tracks.size());
    for(const Album& album : current.albums) {
        files.push_back(current.tracks[static_cast<size_t>(album.tracks.front())].track);
    }
    for(const Album& album : current.albums) {
        for(size_t i{1}; i < album.tracks.size(); ++i) {
            files.push_back(current.tracks[static_cast<size_t>(album.tracks[i])].track);
        }
    }
    m_index->update(files);
    m_requestTimer.start(RequestDelayMs, this);
}

void LibraryBrowserWindow::refreshCovers()
{
    if(!m_context.library) {
        return;
    }
    if(m_refreshing) {
        m_refreshAgain = true;
        return;
    }
    m_refreshing = true;

    m_buildPool.start([this, generation = m_generation, current = m_context.library]() {
        QElapsedTimer timer;
        timer.start();
        Library library = *current;
        library.applyFiles([this](const Track& track) { return m_index->fileInfo(track); },
                           [this](const QString& hash) { return m_index->colour(hash); });
        const int elapsed = static_cast<int>(timer.elapsed());
        QMetaObject::invokeMethod(
            this,
            [this, generation, elapsed, library = std::move(library)]() mutable {
                takeCovers(std::move(library), generation, elapsed);
            },
            Qt::QueuedConnection);
    });
}

void LibraryBrowserWindow::takeCovers(Library library, uint64_t generation, int elapsedMs)
{
    m_refreshing = false;
    // Huge libraries are brought up to date less often
    m_refreshDelayMs = std::max(250, elapsedMs * 10);
    if(std::exchange(m_refreshAgain, false)) {
        m_refreshTimer.start(m_refreshDelayMs, this);
    }

    if(generation != m_generation) {
        return;
    }

    m_context.library = std::make_shared<const Library>(std::move(library));
    m_context.unreadAlbums.clear();
    m_overviewDirty = true;

    // Indexes stay the same, only a filter for gaps can have a different result now
    if(m_filter.flag) {
        applyFilter(false);
    }
    else if(m_view == View::Overview) {
        m_overviewDirty = false;
        m_overview->relayout();
    }
    else if(auto* page = currentPage()) {
        page->viewport()->update();
    }
    m_sheet->contentChanged();

    if(!m_index->isRunning()) {
        m_requestTimer.stop();
    }
}

void LibraryBrowserWindow::restoreSheet(const Library& previous)
{
    if(!m_sheet->isOpen()) {
        return;
    }

    const Library& current = *m_context.library;
    const auto findTrack   = [&previous, &current](int index) {
        const QString path = previous.tracks[static_cast<size_t>(index)].track.uniqueFilepath();
        const auto it      = std::ranges::find_if(
            current.tracks, [&path](const TrackRow& row) { return row.track.uniqueFilepath() == path; });
        return it != current.tracks.cend() ? static_cast<int>(std::distance(current.tracks.cbegin(), it)) : -1;
    };
    // An album or artist is found again by the first of its tracks that's still there
    const auto findAlbumTrack = [&previous, &findTrack](int album) {
        for(const int index : previous.albums[static_cast<size_t>(album)].tracks) {
            if(const int found = findTrack(index); found >= 0) {
                return found;
            }
        }
        return -1;
    };
    const auto findArtist = [&](int artist) {
        for(const int album : previous.artists[static_cast<size_t>(artist)].albums) {
            if(const int found = findAlbumTrack(album); found >= 0) {
                return current.tracks[static_cast<size_t>(found)].artistIndex;
            }
        }
        return -1;
    };

    int album{-1};
    int artist{-1};
    int track{-1};
    int back{-1};
    if(m_sheet->album() >= 0) {
        if(const int found = findAlbumTrack(m_sheet->album()); found >= 0) {
            album = current.tracks[static_cast<size_t>(found)].albumIndex;
        }
        if(m_sheet->track() >= 0) {
            track = findTrack(m_sheet->track());
            if(track >= 0) {
                album = current.tracks[static_cast<size_t>(track)].albumIndex;
            }
        }
        if(m_sheet->backToArtist() >= 0) {
            back = findArtist(m_sheet->backToArtist());
        }
    }
    else if(m_sheet->artist() >= 0) {
        artist = findArtist(m_sheet->artist());
    }

    if(album < 0 && artist < 0) {
        m_sheet->close();
        return;
    }
    m_sheet->restore(album, artist, track, back);
}

Pane* LibraryBrowserWindow::currentPage() const
{
    switch(m_view) {
        case View::Tracks:
            // Messages about there being nothing to show are part of the wall
            return m_listedTracks.empty() ? static_cast<Pane*>(m_wall) : m_table;
        case View::Overview:
            return m_context.library && m_context.library->tracks.empty() ? static_cast<Pane*>(m_wall) : m_overview;
        default:
            return m_wall;
    }
}

void LibraryBrowserWindow::layoutPages()
{
    const QRect area{0, m_header->height(), width(), std::max(0, height() - m_header->height())};
    // Pages that aren't visible are laid out when they're shown
    if(auto* page = currentPage()) {
        page->setGeometry(area);
    }
}

void LibraryBrowserWindow::setView(View view)
{
    m_view = view;
    m_header->setView(view);
    applyFilter();
}

void LibraryBrowserWindow::applyFilter(bool toTop)
{
    m_header->setFilter(m_filter);
    if(!m_context.library) {
        return;
    }
    const Library& library = *m_context.library;

    m_listedTracks  = library.filterTracks(m_filter);
    const int count = static_cast<int>(m_listedTracks.size());
    updateEmptyText();

    Pane* page = currentPage();
    page->setGeometry(0, m_header->height(), width(), std::max(0, height() - m_header->height()));
    if(toTop) {
        page->scrollToTop();
    }

    switch(m_view) {
        case View::Albums: {
            auto albums = library.albumsOf(m_listedTracks, m_albumSort);
            m_header->setCountText(albumsText(static_cast<int>(albums.size())) + u", "_s + tracksText(count));
            m_wall->setMode(WallPane::Mode::Albums);
            m_wall->setItems(std::move(albums));
            break;
        }
        case View::Artists: {
            auto artists = library.artistsOf(m_listedTracks, m_artistSort);
            m_header->setCountText(artistsText(static_cast<int>(artists.size())) + u", "_s + tracksText(count));
            m_wall->setMode(WallPane::Mode::Artists);
            m_wall->setItems(std::move(artists));
            break;
        }
        case View::Tracks:
            library.sortTracks(m_listedTracks, m_trackSort, m_trackSortAscending);
            m_header->setCountText(tracksText(count));
            m_table->setSort(m_trackSort, m_trackSortAscending);
            m_table->setTracks(m_listedTracks);
            if(m_listedTracks.empty()) {
                m_wall->setItems({});
            }
            break;
        case View::Overview:
            if(library.tracks.empty()) {
                m_wall->setItems({});
            }
            else if(std::exchange(m_overviewDirty, false)) {
                m_overview->relayout();
            }
            break;
        case View::Count:
            break;
    }

    // Hiding a page that has the focus would pass it on to the header
    const bool moveFocus = !page->isVisible() && !m_sheet->isOpen()
                        && (m_wall->hasFocus() || m_table->hasFocus() || m_overview->hasFocus());
    page->show();
    if(moveFocus) {
        page->setFocus(Qt::OtherFocusReason);
    }
    for(Pane* other : std::initializer_list<Pane*>{m_wall, m_table, m_overview}) {
        other->setVisible(other == page);
    }
    m_header->raise();
    if(m_sheet->isVisible()) {
        m_sheet->raise();
    }
}

void LibraryBrowserWindow::updateEmptyText()
{
    if(m_context.library->tracks.empty()) {
        m_wall->setEmptyText(tr("There is no music yet."), tr("Add a folder to your library and it will show up here."),
                             {.kind = Action::Kind::Configure, .id = -1, .text = {}}, tr("Choose folders"));
        return;
    }
    const QString title = m_view == View::Artists ? tr("No artists match.")
                        : m_view == View::Tracks  ? tr("No tracks match.")
                                                  : tr("No albums match.");
    m_wall->setEmptyText(title, tr("Loosen the search or remove a filter to see more."),
                         {.kind = Action::Kind::ClearFilters, .id = -1, .text = {}}, tr("Clear all filters"));
}

void LibraryBrowserWindow::updateColours()
{
    m_context.colours = Colours::fromPalette(qApp->palette());

    // Scroll bars are drawn by the style and should suit the page
    const Colours& colours = m_context.colours;
    QPalette scrollPalette = qApp->palette();
    scrollPalette.setColor(QPalette::Window, colours.ground);
    scrollPalette.setColor(QPalette::Base, colours.ground);
    for(auto* pane : findChildren<Pane*>()) {
        pane->setPalette(scrollPalette);
    }

    m_header->coloursChanged();
    if(m_context.library) {
        m_wall->coloursChanged();
        m_table->coloursChanged();
        m_overview->coloursChanged();
    }
    m_sheet->coloursChanged();
    update();
}

void LibraryBrowserWindow::requestCovers()
{
    auto albums = std::exchange(m_context.unreadAlbums, {});
    if(albums.empty() || !m_context.library) {
        return;
    }
    TrackList tracks;
    for(const int index : albums) {
        const auto& album = m_context.library->albums[static_cast<size_t>(index)];
        tracks.push_back(m_context.library->tracks[static_cast<size_t>(album.tracks.front())].track);
    }
    m_index->prioritise(tracks);
}

void LibraryBrowserWindow::handleAction(const Action& action, const QRect& origin)
{
    const auto library = m_context.library;
    if(!library) {
        return;
    }

    switch(action.kind) {
        case Action::Kind::OpenAlbum:
            m_sheet->openAlbum(action.id, origin, m_sheet->isOpen() ? m_sheet->artist() : -1);
            break;
        case Action::Kind::OpenArtist: {
            const Artist& artist = library->artists[static_cast<size_t>(action.id)];
            if(artist.albums.size() == 1) {
                m_sheet->openAlbum(artist.albums.front(), origin);
            }
            else {
                m_sheet->openArtist(action.id, origin);
            }
            break;
        }
        case Action::Kind::BackToArtist:
            m_sheet->openArtist(action.id, origin, -1);
            break;
        case Action::Kind::OpenTrack:
            m_sheet->openTrack(action.id);
            break;
        case Action::Kind::Genre:
            m_sheet->close();
            m_filter.genre = action.text;
            setView(m_view == View::Overview ? View::Albums : m_view);
            break;
        case Action::Kind::Decade:
            m_sheet->close();
            m_filter.years = std::pair{action.id, action.id + 9};
            setView(View::Albums);
            break;
        case Action::Kind::Gap:
            m_sheet->close();
            m_filter      = {};
            m_filter.flag = static_cast<Flag>(action.id);
            setView(View::Tracks);
            break;
        case Action::Kind::SortColumn: {
            const auto column    = static_cast<TrackColumn>(action.id);
            m_trackSortAscending = m_trackSort == column ? !m_trackSortAscending : true;
            m_trackSort          = column;
            applyFilter();
            break;
        }
        case Action::Kind::ClearFilters:
            m_filter = {};
            applyFilter();
            break;
        case Action::Kind::CloseSheet:
            m_sheet->close();
            break;
        case Action::Kind::CloseDetails:
            m_sheet->closeDetails();
            break;
        case Action::Kind::ToggleTimestamps:
            m_sheet->toggleTimestamps();
            break;
        case Action::Kind::Configure:
            configure();
            break;
        case Action::Kind::None:
            break;
    }
}

void LibraryBrowserWindow::handleDoubleClick(const Action& action)
{
    const auto library = m_context.library;
    if(action.kind != Action::Kind::OpenTrack || !library) {
        return;
    }

    const std::vector<int>& indexes
        = library->albums[static_cast<size_t>(library->tracks[static_cast<size_t>(action.id)].albumIndex)].tracks;
    TrackList tracks;
    for(const int index : indexes) {
        tracks.push_back(library->tracks[static_cast<size_t>(index)].track);
    }
    const auto it = std::ranges::find(indexes, action.id);
    m_selectionController->startPlayback(tracks, static_cast<int>(std::distance(indexes.begin(), it)));
}

void LibraryBrowserWindow::showContextMenu(const Action& action, const QPoint& pos)
{
    const auto library = m_context.library;
    if(!library) {
        return;
    }

    TrackSelection selection;
    switch(action.kind) {
        case Action::Kind::OpenAlbum:
            selection.tracks = library->tracksOfAlbum(action.id);
            break;
        case Action::Kind::OpenArtist:
        case Action::Kind::BackToArtist:
            selection.tracks = library->tracksOfArtist(action.id);
            break;
        case Action::Kind::OpenTrack:
            selection.tracks = {library->tracks[static_cast<size_t>(action.id)].track};
            break;
        default:
            return;
    }

    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    Utils::forwardMenuStatusTips(menu);

    menu->addAction(tr("&Play"), this, [this, action, tracks = selection.tracks]() {
        if(action.kind == Action::Kind::OpenTrack) {
            handleDoubleClick(action);
        }
        else {
            m_selectionController->startPlayback(tracks);
        }
    });
    const auto addAction = [this, menu, &selection](const QString& text, TrackAction trackAction) {
        menu->addAction(text, this, [this, selection, trackAction]() {
            m_selectionController->executeAction(m_selectionController->prepareBrowsingAction(trackAction, false),
                                                 selection);
        });
    };
    addAction(tr("Play &next"), TrackAction::QueueNext);
    addAction(tr("Add to playback &queue"), TrackAction::AddToQueue);
    menu->addSeparator();
    addAction(tr("&Add to current playlist"), TrackAction::AddCurrentPlaylist);
    addAction(tr("Send to n&ew playlist"), TrackAction::SendNewPlaylist);
    menu->addSeparator();
    m_selectionController->addTrackContextMenu(menu, selection);

    menu->popup(pos);
}

void LibraryBrowserWindow::configure()
{
    m_settings->settingsDialog()->openAtPage(Constants::Page::LibraryGeneral);
}

void LibraryBrowserWindow::saveState() const
{
    FyStateSettings settings;
    settings.setValue(GeometryKey, saveGeometry());
    settings.setValue(ViewKey, static_cast<int>(m_view));
    settings.setValue(AlbumSortKey, static_cast<int>(m_albumSort));
    settings.setValue(ArtistSortKey, static_cast<int>(m_artistSort));
    settings.setValue(TrackSortKey, static_cast<int>(m_trackSort));
    settings.setValue(TrackSortAscendingKey, m_trackSortAscending);
}

void LibraryBrowserWindow::restoreState()
{
    const FyStateSettings settings;

    m_albumSort  = readEnum(settings, AlbumSortKey, AlbumSort::Added);
    m_artistSort = readEnum(settings, ArtistSortKey, ArtistSort::Duration);
    m_trackSort  = readEnum(settings, TrackSortKey, TrackColumn::Tags);
    if(m_trackSort == TrackColumn::Cover) {
        m_trackSort = TrackColumn::Artist;
    }
    m_trackSortAscending = settings.value(TrackSortAscendingKey, true).toBool();

    m_view = readEnum(settings, ViewKey, View::Overview);
    m_header->setSort(m_albumSort, m_artistSort);
    m_header->setView(m_view);

    if(!restoreGeometry(settings.value(GeometryKey).toByteArray())) {
        resize(1440, 900);
    }
}
} // namespace Fooyin

#include "moc_librarybrowserwindow.cpp"
