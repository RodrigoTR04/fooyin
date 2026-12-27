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

#include "browserpages.h"

#include <QElapsedTimer>
#include <QPixmap>
#include <QTimer>
#include <QVariantAnimation>

#include <functional>

class QTextEdit;

namespace Fooyin::LibraryBrowser {
//! The left side of a sheet: cover, title and facts on a background tinted by the cover.
class SleevePane : public DocumentPane
{
    Q_OBJECT

public:
    SleevePane(Context* context, QWidget* parent);

    void showAlbum(int album, int backToArtist);
    void showArtist(int artist);
    void updateTone(bool animate);

protected:
    int layoutContent(int width) override;
    [[nodiscard]] QColor background() const override;

private:
    int layoutTop(int width);

    int m_album{-1};
    int m_artist{-1};
    int m_backToArtist{-1};
    QColor m_background;
    QVariantAnimation m_toneAnimation;
};

//! The tracks of an album.
class TrackListPane : public Pane
{
    Q_OBJECT

public:
    using Pane::Pane;

    void showAlbum(int album);
    void setSelected(int track);

protected:
    int layoutContent(int width) override;
    void paintContent(QPainter& painter, const QRect& visible) override;
    [[nodiscard]] Hit hitTest(const QPoint& pos) const override;
    [[nodiscard]] QColor background() const override;
    [[nodiscard]] int itemCount() const override;
    [[nodiscard]] Hit item(int index) const override;
    void paintFocus(QPainter& painter, const Hit& hit) override;

private:
    [[nodiscard]] const std::vector<int>* tracks() const;

    int m_album{-1};
    int m_selected{-1};
    bool m_showDiscs{false};
    std::vector<std::vector<QString>> m_titles;
    std::vector<int> m_rowTops;
};

//! Everything known about one track.
class DetailsPane : public DocumentPane
{
    Q_OBJECT

public:
    DetailsPane(Context* context, QWidget* parent);

    void showTrack(int track);
    void toggleTimestamps();
    void coloursChanged() override;

protected:
    int layoutContent(int width) override;
    [[nodiscard]] QColor background() const override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    void updateLyrics();
    void placeLyrics();
    int addSection(int y, int width, const QString& title, const std::vector<std::pair<QString, QString>>& rows);

    int m_track{-1};
    Lyrics m_lyrics;
    bool m_lyricsFromFile{false};
    bool m_showTimestamps{false};
    QTextEdit* m_lyricsView;
    QRect m_lyricsRect;
};

/*!
 * An album or artist opened up like a gatefold sleeve above the page, with the details of a track folding out on the
 * right.
 */
class Sheet : public QWidget
{
    Q_OBJECT

public:
    //! @p paintBackdrop draws what is behind the sheet.
    Sheet(Context* context, std::function<void(QPainter&)> paintBackdrop, QWidget* parent);

    void openAlbum(int album, const QRect& origin, int backToArtist = -1, int direction = 1);
    void openArtist(int artist, const QRect& origin, int direction = 1);
    void openTrack(int track);
    void closeDetails();
    void close();
    //! Goes back one step.
    void goBack();
    void toggleTimestamps();

    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] int album() const;
    [[nodiscard]] int artist() const;
    [[nodiscard]] int track() const;
    [[nodiscard]] int backToArtist() const;

    //! Shows the same things after the library was rebuilt with different indexes.
    void restore(int album, int artist, int track, int backToArtist);
    //! Covers or other facts about what's shown have changed.
    void contentChanged();
    void coloursChanged();
    void updateBackdrop();
    void coversLoaded();

Q_SIGNALS:
    void activated(const Fooyin::LibraryBrowser::Action& action, const QRect& origin);
    void doubleActivated(const Fooyin::LibraryBrowser::Action& action);
    void contextMenuRequested(const Fooyin::LibraryBrowser::Action& action, const QPoint& pos);
    void closed();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool focusNextPrevChild(bool next) override;

private:
    struct Geometry
    {
        QRect gate;
        int sleeve{400};
        int details{500};
        //! In smaller windows the details slide over the tracks instead of widening the sheet.
        bool detailsOverlap{false};
    };

    [[nodiscard]] Geometry geometryFor(double wide) const;
    void placePanes();
    void present(const QRect& origin, int direction);
    void setWide(bool wide, bool animate);
    void startTransition(bool opening);
    void finishTransition();
    //! True while a click can still be the second half of the double click that opened the sheet.
    [[nodiscard]] bool justOpened() const;

    Context* m_context;
    std::function<void(QPainter&)> m_paintBackdrop;
    QWidget* m_gate;
    SleevePane* m_sleeve;
    TrackListPane* m_tracks;
    WallPane* m_albums;
    QWidget* m_detailsFrame;
    DetailsPane* m_details;

    int m_album{-1};
    int m_artist{-1};
    int m_track{-1};
    int m_backToArtist{-1};
    bool m_open{false};
    bool m_wide{false};
    bool m_paintingBackdrop{false};
    QElapsedTimer m_sinceOpened;

    QPixmap m_backdrop;
    QTimer m_backdropTimer;
    QPixmap m_gatePixmap;
    QPointF m_origin;
    QVariantAnimation m_transition;
    QVariantAnimation m_widen;
};
} // namespace Fooyin::LibraryBrowser
