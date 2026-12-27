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

#include <QAbstractButton>
#include <QPointer>
#include <QTimer>

class QLineEdit;

namespace Fooyin::LibraryBrowser {
enum class View : uint8_t
{
    Albums = 0,
    Artists,
    Tracks,
    Overview,
    Count
};

//! Tab, link or removable filter in the header.
class HeaderButton : public QAbstractButton
{
    Q_OBJECT

public:
    enum class Look : uint8_t
    {
        Tab = 0,
        Link,
        Chip
    };

    HeaderButton(Context* context, Look look, QWidget* parent);

    void setCount(const QString& count);
    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;

private:
    Context* m_context;
    Look m_look;
    QString m_count;
    bool m_focusVisible{false};
};

struct Option
{
    QString label;
    QVariant value;
    QString count;
};

//! The options of an open dropdown.
class OptionList : public Pane
{
    Q_OBJECT

public:
    using Pane::Pane;

    void setOptions(const std::vector<Option>& options, int current);
    void showCurrent();
    [[nodiscard]] int preferredWidth() const;
    [[nodiscard]] int preferredHeight() const;

Q_SIGNALS:
    void picked(int index);
    void dismissed();

protected:
    int layoutContent(int width) override;
    void paintContent(QPainter& painter, const QRect& visible) override;
    [[nodiscard]] Hit hitTest(const QPoint& pos) const override;
    [[nodiscard]] QColor background() const override;
    void keyPressEvent(QKeyEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    bool focusNextPrevChild(bool next) override;

private:
    void setActive(int index);

    std::vector<Option> m_options;
    int m_current{0};
    int m_active{0};
    QString m_typed;
    QTimer m_typeTimer;
};

//! An underlined field that opens a list, like the search field next to it.
class Dropdown : public QAbstractButton
{
    Q_OBJECT

public:
    Dropdown(Context* context, QWidget* parent);
    ~Dropdown() override;

    void setOptions(std::vector<Option> options);
    void setCurrent(const QVariant& value);
    [[nodiscard]] QSize sizeHint() const override;
    bool closeList();

Q_SIGNALS:
    void picked(const QVariant& value);

protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void openList();

    Context* m_context;
    std::vector<Option> m_options;
    int m_current{0};
    QPointer<QWidget> m_popup;
};

//! Title, tabs and filters above every page.
class Header : public QWidget
{
    Q_OBJECT

public:
    Header(Context* context, QWidget* parent);

    void setView(View view);
    void setFilter(const Filter& filter);
    void setSort(AlbumSort albums, ArtistSort artists);
    void setCountText(const QString& text);
    //! Updates counts, genres and decades.
    void libraryChanged();
    void coloursChanged();
    void focusSearch();
    [[nodiscard]] QLineEdit* searchField() const;

Q_SIGNALS:
    void viewPicked(Fooyin::LibraryBrowser::View view);
    void searchChanged(const QString& text);
    void genrePicked(const QString& genre);
    void yearsPicked(std::optional<std::pair<int, int>> years);
    void gapCleared();
    void albumSortPicked(Fooyin::LibraryBrowser::AlbumSort sort);
    void artistSortPicked(Fooyin::LibraryBrowser::ArtistSort sort);
    void configureRequested();
    void heightChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void arrange();
    void updateSortOptions();

    Context* m_context;
    View m_view{View::Albums};
    Filter m_filter;
    AlbumSort m_albumSort{AlbumSort::Artist};
    ArtistSort m_artistSort{ArtistSort::Name};
    std::array<HeaderButton*, static_cast<size_t>(View::Count)> m_tabs{};
    HeaderButton* m_configure;
    HeaderButton* m_gapChip;
    HeaderButton* m_yearChip;
    QLineEdit* m_search;
    Dropdown* m_genre;
    Dropdown* m_decade;
    Dropdown* m_sort;
    QString m_countText;
};
} // namespace Fooyin::LibraryBrowser
