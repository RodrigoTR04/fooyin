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

#include <core/playhistory/playhistory.h>
#include <core/playhistory/playhistorystats.h>
#include <gui/guisettings.h>

#include <QColor>
#include <QDialog>

#include <optional>
#include <vector>

class QStackedWidget;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace Fooyin {
class SettingsManager;
class StatisticsService;
class StatsArt;

namespace Stats {
class ChipBar;
class PageDots;
class StoryCard;
} // namespace Stats

/*!
 * A year of listening told as a series of cards, each highlighting something about the year such as the most
 * played tracks, when music was listened to and what was discovered.
 */
class YearInReviewDialog : public QDialog
{
    Q_OBJECT

public:
    explicit YearInReviewDialog(StatisticsService* service, SettingsManager* settings, QWidget* parent = nullptr);

    //! Shows @p year, or the latest year with listens when it isn't a year in the history.
    void showYear(int year);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void loadSummary();
    void applySummary(const PlayHistorySummary& summary);
    //! Brings the years up to date after listens have been recorded, staying on the year and page being shown.
    void reloadSummary();
    void selectYear(int year);
    void showMessage(const QString& message);
    void clearPages();
    void addPage(QWidget* content);
    void buildPages(int year, const PlayHistoryStats& stats, const std::optional<PlayHistoryStats>& previous);
    void goToPage(int index);
    //! Sizes the card to fit the current page, as the pages differ in how much they show.
    void updateCardHeight();
    //! Tints the card with a colour from the cover of the year's top track.
    void refreshTint();
    void exportCurrent();
    void exportAll();
    [[nodiscard]] QPixmap grabPage(int index);
    [[nodiscard]] ListenTimeUnit listenTimeUnit() const;

    QWidget* introPage(int year, const PlayHistoryStats& stats);
    QWidget* topTracksPage(const PlayHistoryStats& stats);
    QWidget* topArtistsPage(const PlayHistoryStats& stats);
    QWidget* genresPage(const PlayHistoryStats& stats);
    QWidget* clockPage(const PlayHistoryStats& stats);
    QWidget* daysPage(const PlayHistoryStats& stats);
    QWidget* discoveriesPage(const PlayHistoryStats& stats);
    QWidget* songsOfTheYearPage(const PlayHistoryStats& stats);
    QWidget* obsessionPage(const PlayHistoryStats& stats);
    QWidget* habitsPage(const PlayHistoryStats& stats);
    QWidget* summaryPage(int year, const PlayHistoryStats& stats, const std::optional<PlayHistoryStats>& previous);

    StatisticsService* m_service;
    SettingsManager* m_settings;
    StatsArt* m_art;

    Stats::ChipBar* m_years;
    QToolButton* m_exportButton;
    Stats::StoryCard* m_card;
    QStackedWidget* m_stack;
    Stats::PageDots* m_dots;
    QToolButton* m_previousButton;
    QToolButton* m_nextButton;
    QTimer* m_reloadTimer;

    PlayHistorySummary m_summary;
    std::vector<int> m_yearOrder;
    std::vector<QWidget*> m_pages;
    QString m_topTrack;
    //! The year chosen, whose pages may still be on their way.
    int m_year;
    //! The year the pages being shown are for, or 0 if there are none.
    int m_pagesYear;
    int m_pendingYear;
    int m_requestId;
    //! Identifies the latest summary asked for, so that an earlier one arriving after it isn't shown.
    int m_summaryId;
    int m_cardWidth;
    //! The page to go back to once the year it was shown for has been rebuilt.
    int m_restoreYear;
    int m_restorePage;
};
} // namespace Fooyin
