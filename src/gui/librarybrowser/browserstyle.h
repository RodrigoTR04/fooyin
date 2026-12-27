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

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QString>

#include <array>
#include <cstdint>
#include <vector>

class QPainter;
class QPalette;

namespace Fooyin::LibraryBrowser {
//! Paper-grey ground and near-white sleeves; the only strong colour on screen is the covers.
struct Colours
{
    QColor ground;
    QColor sleeve;
    QColor ink;
    QColor ink2;
    QColor ink3;
    QColor rule;
    //! Placeholder of images, hovered rows.
    QColor wash;
    //! Focus and selection.
    QColor mark;
    //! Gaps in the metadata.
    QColor gap;
    QColor toneBase;
    //! How much of the cover's colour reaches an album's sheet.
    double toneMix{0.46};
    bool dark{false};

    static Colours fromPalette(const QPalette& palette);
    //! Background of an album's sheet for its cover colour @p tone.
    [[nodiscard]] QColor tint(const QColor& tone) const;
};

//! Blends in the Oklab colour space, which keeps the lightness even.
QColor mixOklab(const QColor& first, const QColor& second, double weight);
QColor withAlpha(QColor colour, double alpha);

enum class Type : uint8_t
{
    Mark = 0,
    Tab,
    Body,
    BodyMedium,
    BodySemi,
    Small,
    SmallSemi,
    Name,
    ItemTitle,
    ItemArtist,
    SubArtist,
    Medium,
    Heading,
    SubHeading,
    Lede,
    SheetTitle,
    TrackTitle,
    Placeholder,
    Symbol,
    Count
};

struct Face
{
    QFont font;
    QFontMetricsF metrics{QFont{}};
    //! Height of one line of text.
    double lineHeight{0.0};
    //! From the top of a line to the baseline.
    double baseline{0.0};
};

//! The type sizes, all set in Archivo: narrow and heavy for titles, normal width for everything else.
class Faces
{
public:
    static const Faces& instance();

    [[nodiscard]] const Face& operator[](Type type) const
    {
        return m_faces[static_cast<size_t>(type)];
    }

private:
    Faces();

    std::array<Face, static_cast<size_t>(Type::Count)> m_faces;
};

//! Height of the 14px caption line and so on, for layouts that need whole numbers.
int lineHeight(Type type);

enum class Align : uint8_t
{
    Left = 0,
    Centre,
    Right
};

//! Draws one line of text, elided to fit, with the top of its line at the top of @p rect.
void drawText(QPainter& painter, const QRectF& rect, const QString& text, Type type, const QColor& colour,
              Align align = Align::Left);
//! Splits @p text into lines no wider than @p width.
std::vector<QString> wrapText(const QString& text, Type type, double width);
double textWidth(const QString& text, Type type);

//! Draws the blurred shadow of a box.
void drawShadow(QPainter& painter, const QRect& box, int offset, int blur, double opacity);

//! Transitions are skipped if the style doesn't animate.
bool animationsEnabled(const QWidget* widget);

QString formatDuration(double seconds);
QString formatLongDuration(double seconds);
QString formatSize(uint64_t bytes);
QString formatNumber(int64_t number);
QString albumsText(int count);
QString artistsText(int count);
QString tracksText(int count);
//! Background of the letter that stands in for a missing cover.
QColor placeholderColour(const QString& label);
QString placeholderLetter(const QString& label);
} // namespace Fooyin::LibraryBrowser
