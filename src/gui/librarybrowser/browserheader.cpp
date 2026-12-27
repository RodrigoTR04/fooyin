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

#include "browserheader.h"

#include "browserpages.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>

#include <algorithm>
#include <cmath>
#include <numeric>

using namespace Qt::StringLiterals;

namespace Fooyin::LibraryBrowser {
namespace {
constexpr auto RowGap        = 28;
constexpr auto OptionHeight  = 38;
constexpr auto ListPadding   = 6;
constexpr auto ShadowMargin  = 44;
constexpr auto TypeTimeoutMs = 700;
constexpr auto TitleTop      = 14;
constexpr auto TitleBaseline = 45;
constexpr auto FilterTop     = 70;
constexpr auto FieldHeight   = 37;

//! The open list with its border and shadow.
class OptionPopup : public QWidget
{
public:
    OptionPopup(Context* context, OptionList* list, QWidget* parent)
        : QWidget{parent}
        , m_context{context}
        , m_list{list}
    {
        list->setParent(this);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter{this};
        const QRect box = m_list->geometry().adjusted(-1, -ListPadding - 1, 1, ListPadding + 1);
        drawShadow(painter, box, 16, 40, 0.28);
        painter.fillRect(box, m_context->colours.ink3);
        painter.fillRect(box.adjusted(1, 1, -1, -1), m_context->colours.sleeve);
    }

private:
    Context* m_context;
    OptionList* m_list;
};
} // namespace

// ---- HeaderButton

HeaderButton::HeaderButton(Context* context, Look look, QWidget* parent)
    : QAbstractButton{parent}
    , m_context{context}
    , m_look{look}
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setCheckable(look == Look::Tab);
    if(look == Look::Tab) {
        setAutoExclusive(true);
    }
}

void HeaderButton::setCount(const QString& count)
{
    m_count = count;
    updateGeometry();
    update();
}

QSize HeaderButton::sizeHint() const
{
    switch(m_look) {
        case Look::Tab: {
            double width = textWidth(text(), Type::Tab);
            if(!m_count.isEmpty()) {
                width += 6 + textWidth(m_count, Type::Small);
            }
            return {static_cast<int>(std::ceil(width)), lineHeight(Type::Tab) + 6};
        }
        case Look::Link:
            return {static_cast<int>(std::ceil(textWidth(text(), Type::Small))), lineHeight(Type::Small) + 4};
        case Look::Chip:
            return {static_cast<int>(std::ceil(textWidth(text(), Type::Small))) + 22, lineHeight(Type::Small) + 6};
    }
    return {};
}

void HeaderButton::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter{this};
    painter.setRenderHint(QPainter::TextAntialiasing);
    const Colours& colours = m_context->colours;
    const bool strong      = isChecked() || underMouse();
    const QColor colour    = strong ? colours.ink : colours.ink2;

    switch(m_look) {
        case Look::Tab: {
            drawText(painter, QRectF(0, 2, width(), lineHeight(Type::Tab)), text(), Type::Tab, colour);
            if(!m_count.isEmpty()) {
                // On the same baseline
                const double y = 2 + Faces::instance()[Type::Tab].baseline - Faces::instance()[Type::Small].baseline;
                drawText(painter, QRectF(textWidth(text(), Type::Tab) + 6, y, width(), lineHeight(Type::Small)),
                         m_count, Type::Small, colours.ink3);
            }
            if(isChecked()) {
                painter.fillRect(0, height() - 2, width(), 2, colours.ink);
            }
            break;
        }
        case Look::Link:
            drawText(painter, QRectF(0, 0, width(), lineHeight(Type::Small)), text(), Type::Small, colour);
            painter.fillRect(0, static_cast<int>(std::lround(Faces::instance()[Type::Small].baseline)) + 3, width(), 1,
                             underMouse() ? colour : colours.ink3);
            break;
        case Look::Chip:
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(underMouse() ? colours.ink : colours.ink3);
            painter.drawRoundedRect(QRectF{rect()}.adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
            drawText(painter, QRectF(11, 3, width() - 22, lineHeight(Type::Small)), text(), Type::Small, colours.ink);
            break;
    }

    if(hasFocus() && m_focusVisible) {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen{colours.mark, 2});
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF{rect()}.adjusted(1, 1, -1, -1), 2, 2);
    }
}

void HeaderButton::enterEvent(QEnterEvent* event)
{
    QAbstractButton::enterEvent(event);
    update();
}

void HeaderButton::leaveEvent(QEvent* event)
{
    QAbstractButton::leaveEvent(event);
    update();
}

void HeaderButton::focusInEvent(QFocusEvent* event)
{
    m_focusVisible = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
    QAbstractButton::focusInEvent(event);
}

// ---- OptionList

void OptionList::setOptions(const std::vector<Option>& options, int current)
{
    m_options = options;
    m_current = current;
    m_active  = current;
    m_typeTimer.setSingleShot(true);
    m_typeTimer.setInterval(TypeTimeoutMs);
    QObject::connect(&m_typeTimer, &QTimer::timeout, this, [this]() { m_typed.clear(); });
    relayout();
}

void OptionList::showCurrent()
{
    verticalScrollBar()->setValue(m_current * OptionHeight - viewport()->height() / 2 + OptionHeight / 2);
}

int OptionList::preferredWidth() const
{
    double width{0.0};
    for(const Option& option : m_options) {
        width = std::max(width, textWidth(option.label, Type::BodySemi)
                                    + (option.count.isEmpty() ? 0.0 : 18.0 + textWidth(option.count, Type::Small)));
    }
    return static_cast<int>(std::ceil(width)) + 15 + 14 + 18;
}

int OptionList::preferredHeight() const
{
    return static_cast<int>(m_options.size()) * OptionHeight;
}

int OptionList::layoutContent(int /*width*/)
{
    return preferredHeight();
}

void OptionList::paintContent(QPainter& painter, const QRect& visible)
{
    const int width = visibleRect().width();
    const int first = std::max(0, visible.top() / OptionHeight);
    const int last  = std::min(static_cast<int>(m_options.size()) - 1, visible.bottom() / OptionHeight);

    for(int i{first}; i <= last; ++i) {
        const Option& option = m_options[static_cast<size_t>(i)];
        const QRect row{0, i * OptionHeight, width, OptionHeight};
        if(i == m_active) {
            painter.fillRect(row, colours().wash);
        }
        if(i == m_current) {
            painter.fillRect(row.left(), row.top(), 3, row.height(), colours().ink);
        }
        const Type type = i == m_current ? Type::BodySemi : Type::Body;
        const int countWidth
            = option.count.isEmpty() ? 0 : static_cast<int>(std::ceil(textWidth(option.count, Type::Small))) + 18;
        drawText(painter, QRectF(15, row.top() + 7, width - 29 - countWidth, lineHeight(type)), option.label, type,
                 colours().ink);
        drawText(painter,
                 QRectF(width - 14 - 80, row.top() + (OptionHeight - lineHeight(Type::Small)) / 2.0, 80,
                        lineHeight(Type::Small)),
                 option.count, Type::Small, colours().ink3, Align::Right);
    }
}

Hit OptionList::hitTest(const QPoint& pos) const
{
    const int index = pos.y() / OptionHeight;
    if(pos.y() < 0 || index >= static_cast<int>(m_options.size())) {
        return {};
    }
    return {.action  = {.kind = Action::Kind::Genre, .id = index, .text = {}},
            .rect    = {0, index * OptionHeight, visibleRect().width(), OptionHeight},
            .toolTip = {}};
}

QColor OptionList::background() const
{
    return colours().sleeve;
}

void OptionList::setActive(int index)
{
    m_active = std::clamp(index, 0, static_cast<int>(m_options.size()) - 1);

    auto* bar     = verticalScrollBar();
    const int top = m_active * OptionHeight;
    if(top < bar->value()) {
        bar->setValue(top);
    }
    else if(top + OptionHeight > bar->value() + viewport()->height()) {
        bar->setValue(top + OptionHeight - viewport()->height());
    }
    viewport()->update();
}

void OptionList::keyPressEvent(QKeyEvent* event)
{
    switch(event->key()) {
        case Qt::Key_Down:
            setActive(m_active + 1);
            return;
        case Qt::Key_Up:
            setActive(m_active - 1);
            return;
        case Qt::Key_PageDown:
            setActive(m_active + 7);
            return;
        case Qt::Key_PageUp:
            setActive(m_active - 7);
            return;
        case Qt::Key_Home:
            setActive(0);
            return;
        case Qt::Key_End:
            setActive(static_cast<int>(m_options.size()) - 1);
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            Q_EMIT picked(m_active);
            return;
        case Qt::Key_Escape:
            Q_EMIT dismissed();
            return;
        case Qt::Key_Space:
            if(m_typed.isEmpty()) {
                Q_EMIT picked(m_active);
                return;
            }
            break;
        default:
            break;
    }

    const QString typed = event->text();
    if(!typed.isEmpty() && typed.front().isPrint() && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        m_typed += typed;
        m_typeTimer.start();
        const auto it = std::ranges::find_if(
            m_options, [this](const Option& option) { return option.label.startsWith(m_typed, Qt::CaseInsensitive); });
        if(it != m_options.cend()) {
            setActive(static_cast<int>(std::distance(m_options.begin(), it)));
        }
    }
}

void OptionList::mouseMoveEvent(QMouseEvent* event)
{
    Pane::mouseMoveEvent(event);
    if(hovered().action && hovered().action.id != m_active) {
        m_active = hovered().action.id;
        viewport()->update();
    }
}

void OptionList::mouseReleaseEvent(QMouseEvent* event)
{
    if(event->button() == Qt::LeftButton) {
        if(const Hit hit = hitTest(event->position().toPoint() + QPoint{0, visibleRect().top()}); hit.action) {
            Q_EMIT picked(hit.action.id);
        }
    }
}

bool OptionList::focusNextPrevChild(bool /*next*/)
{
    Q_EMIT dismissed();
    return true;
}

// ---- Dropdown

Dropdown::Dropdown(Context* context, QWidget* parent)
    : QAbstractButton{parent}
    , m_context{context}
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    QObject::connect(this, &QAbstractButton::clicked, this, [this]() {
        if(!closeList()) {
            openList();
        }
    });
}

Dropdown::~Dropdown()
{
    delete m_popup;
}

void Dropdown::setOptions(std::vector<Option> options)
{
    m_options = std::move(options);
    m_current = std::clamp(m_current, 0, std::max(0, static_cast<int>(m_options.size()) - 1));
    updateGeometry();
    update();
}

void Dropdown::setCurrent(const QVariant& value)
{
    const auto it = std::ranges::find(m_options, value, &Option::value);
    m_current     = it != m_options.cend() ? static_cast<int>(std::distance(m_options.begin(), it)) : 0;
    if(!m_options.empty()) {
        setAccessibleName(m_options[static_cast<size_t>(m_current)].label);
    }
    updateGeometry();
    update();
}

QSize Dropdown::sizeHint() const
{
    const double label
        = m_options.empty() ? 0.0 : textWidth(m_options[static_cast<size_t>(m_current)].label, Type::Body);
    return {std::clamp(static_cast<int>(std::ceil(label)) + 26, 150, 240), FieldHeight};
}

bool Dropdown::closeList()
{
    if(!m_popup) {
        return false;
    }
    qApp->removeEventFilter(this);
    const bool hadFocus = m_popup->isAncestorOf(QApplication::focusWidget());
    m_popup->hide();
    m_popup->deleteLater();
    m_popup.clear();
    if(hadFocus) {
        setFocus(Qt::OtherFocusReason);
    }
    update();
    return true;
}

void Dropdown::openList()
{
    if(m_options.empty()) {
        return;
    }

    auto* list  = new OptionList(m_context, nullptr);
    auto* popup = new OptionPopup(m_context, list, window());
    m_popup     = popup;
    list->setOptions(m_options, m_current);

    const QPoint pos = mapTo(window(), QPoint{0, height()});
    const int below  = window()->height() - pos.y() - 24;
    const int height = std::min(list->preferredHeight() + 2 * ListPadding, std::clamp(below, 140, 360));
    const int width  = std::clamp(list->preferredWidth(), std::max(this->width(), 240), 360);
    popup->setGeometry(pos.x() - ShadowMargin, pos.y() + 4 - ShadowMargin, width + 2 * ShadowMargin,
                       height + 2 * ShadowMargin + 16);
    list->setGeometry(ShadowMargin + 1, ShadowMargin + ListPadding + 1, width - 2, height - 2 * ListPadding - 2);

    QObject::connect(list, &OptionList::dismissed, this, [this]() { closeList(); });
    QObject::connect(list, &OptionList::picked, this, [this](int index) {
        const QVariant value = m_options[static_cast<size_t>(index)].value;
        closeList();
        setFocus(Qt::OtherFocusReason);
        Q_EMIT picked(value);
    });

    popup->show();
    popup->raise();
    list->showCurrent();
    list->setFocus(Qt::PopupFocusReason);
    qApp->installEventFilter(this);
    update();
}

void Dropdown::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter{this};
    const Colours& colours = m_context->colours;
    const bool active      = m_popup || hasFocus();

    if(!m_options.empty()) {
        drawText(painter, QRectF(2, 6, width() - 26, lineHeight(Type::Body)),
                 m_options[static_cast<size_t>(m_current)].label, Type::Body, colours.ink);
    }
    painter.fillRect(0, height() - (active ? 2 : 1), width(), active ? 2 : 1, active ? colours.mark : colours.ink3);

    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen{colours.ink3, 1.5});
    const double x = width() - 13.0;
    const double y = height() / 2.0 - 2.0;
    painter.drawPolyline(QPolygonF{{x, y}, {x + 4, y + 4}, {x + 8, y}});
}

void Dropdown::keyPressEvent(QKeyEvent* event)
{
    if(event->key() == Qt::Key_Down || event->key() == Qt::Key_Up || event->key() == Qt::Key_Return
       || event->key() == Qt::Key_Enter) {
        openList();
        return;
    }
    QAbstractButton::keyPressEvent(event);
}

void Dropdown::hideEvent(QHideEvent* event)
{
    closeList();
    QAbstractButton::hideEvent(event);
}

bool Dropdown::eventFilter(QObject* watched, QEvent* event)
{
    if(m_popup) {
        if(event->type() == QEvent::MouseButtonPress) {
            const auto* widget = qobject_cast<QWidget*>(watched);
            const QPoint pos   = static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
            const bool inside  = widget && (widget == m_popup || m_popup->isAncestorOf(widget));
            const bool onList  = m_popup->findChild<OptionList*>()->rect().contains(
                m_popup->findChild<OptionList*>()->mapFromGlobal(pos));
            if(widget && widget != this && (!inside || !onList)) {
                closeList();
            }
        }
        else if(watched == window() && (event->type() == QEvent::Resize || event->type() == QEvent::WindowDeactivate)) {
            closeList();
        }
    }
    return QAbstractButton::eventFilter(watched, event);
}

// ---- Header

Header::Header(Context* context, QWidget* parent)
    : QWidget{parent}
    , m_context{context}
    , m_configure{new HeaderButton(context, HeaderButton::Look::Link, this)}
    , m_gapChip{new HeaderButton(context, HeaderButton::Look::Chip, this)}
    , m_yearChip{new HeaderButton(context, HeaderButton::Look::Chip, this)}
    , m_search{new QLineEdit(this)}
    , m_genre{new Dropdown(context, this)}
    , m_decade{new Dropdown(context, this)}
    , m_sort{new Dropdown(context, this)}
{
    const std::array names{tr("Albums"), tr("Artists"), tr("Tracks"), tr("Overview")};
    QWidget* previous{nullptr};
    for(size_t i{0}; i < m_tabs.size(); ++i) {
        m_tabs[i] = new HeaderButton(context, HeaderButton::Look::Tab, this);
        m_tabs[i]->setText(names[i]);
        QObject::connect(m_tabs[i], &QAbstractButton::clicked, this,
                         [this, i]() { Q_EMIT viewPicked(static_cast<View>(i)); });
        if(previous) {
            setTabOrder(previous, m_tabs[i]);
        }
        previous = m_tabs[i];
    }
    for(QWidget* widget :
        std::initializer_list<QWidget*>{m_configure, m_search, m_genre, m_decade, m_sort, m_gapChip, m_yearChip}) {
        setTabOrder(previous, widget);
        previous = widget;
    }

    m_configure->setText(tr("Folders"));
    m_configure->setToolTip(tr("Choose the folders in the library"));
    m_gapChip->hide();
    m_yearChip->hide();

    m_search->setFrame(false);
    m_search->setFont(Faces::instance()[Type::Body].font);
    m_search->setPlaceholderText(tr("Search title, artist, album, genre, composer (press /)"));
    m_search->setAttribute(Qt::WA_MacShowFocusRect, false);
    m_search->installEventFilter(this);

    m_genre->setToolTip(tr("Genre"));
    m_decade->setToolTip(tr("Decade"));
    m_sort->setToolTip(tr("Sort"));

    QObject::connect(m_configure, &QAbstractButton::clicked, this, &Header::configureRequested);
    QObject::connect(m_gapChip, &QAbstractButton::clicked, this, &Header::gapCleared);
    QObject::connect(m_yearChip, &QAbstractButton::clicked, this, [this]() { Q_EMIT yearsPicked({}); });
    QObject::connect(m_search, &QLineEdit::textEdited, this, &Header::searchChanged);
    QObject::connect(m_genre, &Dropdown::picked, this,
                     [this](const QVariant& value) { Q_EMIT genrePicked(value.toString()); });
    QObject::connect(m_decade, &Dropdown::picked, this, [this](const QVariant& value) {
        const int decade = value.toInt();
        Q_EMIT yearsPicked(decade > 0 ? std::optional{std::pair{decade, decade + 9}} : std::nullopt);
    });
    QObject::connect(m_sort, &Dropdown::picked, this, [this](const QVariant& value) {
        if(m_view == View::Artists) {
            Q_EMIT artistSortPicked(static_cast<ArtistSort>(value.toInt()));
        }
        else {
            Q_EMIT albumSortPicked(static_cast<AlbumSort>(value.toInt()));
        }
    });

    coloursChanged();
    updateSortOptions();
}

void Header::updateSortOptions()
{
    std::vector<Option> options;
    const auto add = [&options](const QString& label, auto sort) {
        options.push_back({.label = label, .value = static_cast<int>(sort), .count = {}});
    };
    if(m_view == View::Artists) {
        add(tr("Sort by name"), ArtistSort::Name);
        add(tr("Sort by most albums"), ArtistSort::Albums);
        add(tr("Sort by most tracks"), ArtistSort::Tracks);
        add(tr("Sort by longest"), ArtistSort::Duration);
    }
    else {
        add(tr("Sort by artist"), AlbumSort::Artist);
        add(tr("Sort by album title"), AlbumSort::Title);
        add(tr("Sort by newest first"), AlbumSort::Newest);
        add(tr("Sort by oldest first"), AlbumSort::Oldest);
        add(tr("Sort by most tracks"), AlbumSort::Tracks);
        add(tr("Sort by longest"), AlbumSort::Duration);
        add(tr("Sort by recently changed"), AlbumSort::Added);
    }
    m_sort->setOptions(std::move(options));
    m_sort->setCurrent(m_view == View::Artists ? static_cast<int>(m_artistSort) : static_cast<int>(m_albumSort));
}

void Header::setView(View view)
{
    m_view = view;
    m_tabs[static_cast<size_t>(view)]->setChecked(true);
    updateSortOptions();
    arrange();
}

void Header::setFilter(const Filter& filter)
{
    m_filter = filter;
    if(m_search->text() != filter.text) {
        m_search->setText(filter.text);
    }
    m_genre->setCurrent(filter.genre);

    const bool isDecade
        = filter.years && filter.years->first % 10 == 0 && filter.years->second == filter.years->first + 9;
    m_decade->setCurrent(isDecade ? filter.years->first : 0);

    m_gapChip->setVisible(filter.flag.has_value());
    if(filter.flag) {
        m_gapChip->setText(flagLabel(*filter.flag) + u" ×"_s);
    }
    m_yearChip->setVisible(filter.years && !isDecade);
    if(filter.years && !isDecade) {
        m_yearChip->setText(tr("Year %1").arg(filter.years->first == filter.years->second
                                                  ? QString::number(filter.years->first)
                                                  : u"%1-%2"_s.arg(filter.years->first).arg(filter.years->second))
                            + u" ×"_s);
    }
    arrange();
}

void Header::setSort(AlbumSort albums, ArtistSort artists)
{
    m_albumSort  = albums;
    m_artistSort = artists;
    m_sort->setCurrent(m_view == View::Artists ? static_cast<int>(artists) : static_cast<int>(albums));
    arrange();
}

void Header::setCountText(const QString& text)
{
    m_countText = text;
    update();
}

void Header::libraryChanged()
{
    const Library& library = *m_context->library;
    m_tabs[0]->setCount(formatNumber(std::ssize(library.albums)));
    m_tabs[1]->setCount(formatNumber(std::ssize(library.artists)));
    m_tabs[2]->setCount(formatNumber(std::ssize(library.tracks)));

    std::vector<int> order(library.genres.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::stable_sort(order, {}, [&library](int i) { return library.genres[static_cast<size_t>(i)].rank; });

    std::vector<Option> genres{{.label = tr("All genres"), .value = QString{}, .count = {}}};
    for(const int index : order) {
        const Genre& genre = library.genres[static_cast<size_t>(index)];
        genres.push_back({.label = genre.name, .value = genre.name, .count = formatNumber(genre.trackCount)});
    }
    m_genre->setOptions(std::move(genres));

    std::vector<Option> decades{{.label = tr("Any decade"), .value = 0, .count = {}}};
    if(!library.years.empty()) {
        const int first = library.years.front().year / 10 * 10;
        // Leave out decades without music, one track with a wrong year would add dozens
        for(int decade = library.years.back().year / 10 * 10; decade >= first; decade -= 10) {
            const bool used = std::ranges::any_of(
                library.years, [decade](const Year& year) { return year.year >= decade && year.year < decade + 10; });
            if(used) {
                decades.push_back({.label = tr("%1s").arg(decade), .value = decade, .count = {}});
            }
        }
    }
    m_decade->setOptions(std::move(decades));
    setFilter(m_filter);
}

void Header::coloursChanged()
{
    const Colours& colours = m_context->colours;
    QPalette palette       = m_search->palette();
    palette.setColor(QPalette::Base, Qt::transparent);
    palette.setColor(QPalette::Window, Qt::transparent);
    palette.setColor(QPalette::Text, colours.ink);
    palette.setColor(QPalette::PlaceholderText, colours.ink3);
    palette.setColor(QPalette::Highlight, colours.mark);
    palette.setColor(QPalette::HighlightedText, colours.sleeve);
    m_search->setPalette(palette);
    update();
}

void Header::focusSearch()
{
    if(m_search->isVisible()) {
        m_search->setFocus(Qt::ShortcutFocusReason);
        m_search->selectAll();
    }
}

QLineEdit* Header::searchField() const
{
    return m_search;
}

void Header::arrange()
{
    const bool filters = m_view != View::Overview;

    // Everything in the first row sits on one baseline
    int x = Gutter + static_cast<int>(std::ceil(textWidth(tr("Library"), Type::Mark))) + 8 + RowGap;
    for(HeaderButton* tab : m_tabs) {
        const QSize size = tab->sizeHint();
        const int y      = TitleBaseline - 2 - static_cast<int>(std::lround(Faces::instance()[Type::Tab].baseline));
        tab->setGeometry(x, y, size.width(), size.height());
        x += size.width() + 22;
    }
    const QSize link = m_configure->sizeHint();
    m_configure->setGeometry(width() - Gutter - link.width(),
                             TitleBaseline - static_cast<int>(std::lround(Faces::instance()[Type::Small].baseline)),
                             link.width(), link.height());

    const bool sortable = m_view == View::Albums || m_view == View::Artists;
    m_search->setVisible(filters);
    m_genre->setVisible(filters);
    m_decade->setVisible(filters);
    m_sort->setVisible(sortable);

    int height = FilterTop;
    if(filters) {
        std::vector<Dropdown*> dropdowns{m_genre, m_decade};
        if(sortable) {
            dropdowns.push_back(m_sort);
        }
        int taken = 2 * Gutter + 200;
        for(const Dropdown* dropdown : dropdowns) {
            taken += dropdown->sizeHint().width() + RowGap;
        }
        const int searchWidth = std::clamp(width() - taken, 160, 420);
        m_search->setGeometry(Gutter, FilterTop, searchWidth, FieldHeight - 2);

        x = Gutter + searchWidth + RowGap;
        for(Dropdown* dropdown : dropdowns) {
            dropdown->setGeometry(x, FilterTop, dropdown->sizeHint().width(), FieldHeight);
            x += dropdown->width() + RowGap;
        }
        height += FieldHeight;

        x = Gutter;
        bool chips{false};
        for(HeaderButton* chip : {m_gapChip, m_yearChip}) {
            if(chip->isVisibleTo(this)) {
                const QSize size = chip->sizeHint();
                chip->setGeometry(x, height + 10, size.width(), size.height());
                x += size.width() + 8;
                chips = true;
            }
        }
        if(chips) {
            height += 10 + m_gapChip->sizeHint().height();
        }
        height += 12;
    }
    else {
        m_gapChip->hide();
        m_yearChip->hide();
    }
    ++height;

    if(height != this->height()) {
        setFixedHeight(height);
        Q_EMIT heightChanged();
    }
    update();
}

void Header::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter{this};
    painter.setRenderHint(QPainter::TextAntialiasing);
    const Colours& colours = m_context->colours;

    painter.fillRect(rect(), colours.ground);
    painter.fillRect(0, height() - 1, width(), 1, colours.rule);

    const double top = TitleBaseline - Faces::instance()[Type::Mark].baseline;
    drawText(painter, QRectF(Gutter, top, 300, lineHeight(Type::Mark)), tr("Library"), Type::Mark, colours.ink);

    if(m_view == View::Overview) {
        return;
    }
    const bool active = m_search->hasFocus();
    painter.fillRect(m_search->x(), FilterTop + FieldHeight - (active ? 2 : 1), m_search->width(), active ? 2 : 1,
                     active ? colours.mark : colours.ink3);

    const Dropdown* last = m_sort->isVisibleTo(this) ? m_sort : m_decade;
    const int left       = last->geometry().right() + 10;
    drawText(painter, QRectF(left, FilterTop + 8, width() - Gutter - left, lineHeight(Type::Small)), m_countText,
             Type::Small, colours.ink2, Align::Right);
}

void Header::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    arrange();
}

bool Header::eventFilter(QObject* watched, QEvent* event)
{
    if(watched == m_search && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
        update();
    }
    return QWidget::eventFilter(watched, event);
}
} // namespace Fooyin::LibraryBrowser

#include "moc_browserheader.cpp"
