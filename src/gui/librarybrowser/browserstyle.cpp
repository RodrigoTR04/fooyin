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

#include "browserstyle.h"

#include <QCoreApplication>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLocale>
#include <QPainter>
#include <QPalette>
#include <QPixmapCache>
#include <QScreen>
#include <QStyle>
#include <QTextLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace Fooyin::LibraryBrowser {
namespace {
struct Oklab
{
    double l;
    double a;
    double b;
};

double toLinear(double value)
{
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

double fromLinear(double value)
{
    value = std::clamp(value, 0.0, 1.0);
    return value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
}

Oklab toOklab(const QColor& colour)
{
    const double r = toLinear(colour.redF());
    const double g = toLinear(colour.greenF());
    const double b = toLinear(colour.blueF());

    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);

    return {.l = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
            .a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            .b = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}

QColor fromOklab(const Oklab& lab)
{
    const double l = std::pow(lab.l + 0.3963377774 * lab.a + 0.2158037573 * lab.b, 3);
    const double m = std::pow(lab.l - 0.1055613458 * lab.a - 0.0638541728 * lab.b, 3);
    const double s = std::pow(lab.l - 0.0894841775 * lab.a - 1.2914855480 * lab.b, 3);

    return QColor::fromRgbF(static_cast<float>(fromLinear(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s)),
                            static_cast<float>(fromLinear(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s)),
                            static_cast<float>(fromLinear(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s)));
}

struct FaceSpec
{
    double pixels;
    int weight;
    //! Percentage of the normal width.
    int width;
    double lineHeight;
    //! Titles get slightly more space between letters and words.
    bool title;
};

constexpr double BodyLine  = 1.45;
constexpr double TitleLine = 1.08;

constexpr std::array<FaceSpec, static_cast<size_t>(Type::Count)> Specs{{
    {30.0, 800, 62, BodyLine, false},  // Mark
    {21.0, 650, 78, BodyLine, false},  // Tab
    {16.5, 400, 100, BodyLine, false}, // Body
    {16.5, 560, 100, BodyLine, false}, // BodyMedium
    {16.5, 650, 100, BodyLine, false}, // BodySemi
    {14.0, 400, 100, BodyLine, false}, // Small
    {14.0, 625, 100, BodyLine, false}, // SmallSemi
    {17.0, 400, 100, BodyLine, false}, // Name
    {19.0, 700, 70, TitleLine, true},  // ItemTitle
    {15.0, 400, 100, BodyLine, false}, // ItemArtist
    {14.5, 400, 100, BodyLine, false}, // SubArtist
    {21.0, 400, 100, BodyLine, false}, // Medium
    {29.0, 700, 70, TitleLine, true},  // Heading
    {21.0, 700, 78, BodyLine, false},  // SubHeading
    {40.0, 650, 72, 1.12, true},       // Lede
    {43.0, 700, 70, TitleLine, true},  // SheetTitle
    {40.0, 700, 70, TitleLine, true},  // TrackTitle
    {40.0, 800, 62, 1.0, false},       // Placeholder
    {19.0, 400, 100, 1.0, false},      // Symbol
}};

QString loadFamily()
{
    const int id = QFontDatabase::addApplicationFont(u"://librarybrowser/Archivo.ttf"_s);
    if(id >= 0) {
        if(const QStringList families = QFontDatabase::applicationFontFamilies(id); !families.isEmpty()) {
            return families.front();
        }
    }
    return {};
}

QFont makeFont(const QString& family, const FaceSpec& spec)
{
    QFont font;
    if(!family.isEmpty()) {
        font.setFamilies({family, font.family()});
    }

    // Pixel sizes would be rounded to whole numbers
    const auto* screen = QGuiApplication::primaryScreen();
    const double dpi   = screen ? screen->logicalDotsPerInchY() : 96.0;
    font.setPointSizeF(spec.pixels * 72.0 / dpi);
    font.setHintingPreference(QFont::PreferNoHinting);

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    font.setVariableAxis("wght", static_cast<float>(spec.weight));
    font.setVariableAxis("wdth", static_cast<float>(spec.width));
    // Digits of equal width, so that columns of numbers line up
    font.setFeature("tnum", 1);
#else
    font.setWeight(static_cast<QFont::Weight>(spec.weight));
    font.setStretch(spec.width);
#endif

    if(spec.title) {
        font.setLetterSpacing(QFont::AbsoluteSpacing, spec.pixels * 0.005);
        font.setWordSpacing(spec.pixels * 0.16);
    }
    return font;
}

QString translate(const char* text, int count = -1)
{
    return QCoreApplication::translate("LibraryBrowser", text, nullptr, count);
}

//! Three box blurs come very close to a Gaussian one.
void blurAlpha(QImage& image, int radius)
{
    const int width  = image.width();
    const int height = image.height();
    std::vector<int> line(static_cast<size_t>(std::max(width, height)));

    const auto blurLine = [&line, radius](uchar* data, int count, qsizetype step) {
        for(int i{0}; i < count; ++i) {
            line[static_cast<size_t>(i)] = data[i * step];
        }
        int sum{0};
        for(int i{0}; i <= std::min(radius, count - 1); ++i) {
            sum += line[static_cast<size_t>(i)];
        }
        const int window = 2 * radius + 1;
        for(int i{0}; i < count; ++i) {
            data[i * step] = static_cast<uchar>(sum / window);
            if(i + radius + 1 < count) {
                sum += line[static_cast<size_t>(i + radius + 1)];
            }
            if(i - radius >= 0) {
                sum -= line[static_cast<size_t>(i - radius)];
            }
        }
    };

    for(int pass{0}; pass < 3; ++pass) {
        for(int y{0}; y < height; ++y) {
            blurLine(image.scanLine(y), width, 1);
        }
        for(int x{0}; x < width; ++x) {
            blurLine(image.bits() + x, height, image.bytesPerLine());
        }
    }
}
} // namespace

Colours Colours::fromPalette(const QPalette& palette)
{
    Colours colours;
    colours.dark = palette.color(QPalette::Window).lightness() < 128;

    if(colours.dark) {
        colours.ground   = {0x2a, 0x2e, 0x35};
        colours.sleeve   = {0x35, 0x3a, 0x43};
        colours.ink      = {0xec, 0xee, 0xf1};
        colours.ink2     = {0xaa, 0xb1, 0xbe};
        colours.ink3     = {0x8a, 0x91, 0xa0};
        colours.rule     = {0x48, 0x4e, 0x5a};
        colours.wash     = {0x42, 0x48, 0x54};
        colours.mark     = {0x8d, 0xb4, 0xe8};
        colours.gap      = {0xe0, 0xa0, 0x4a};
        colours.toneBase = {0x2a, 0x2e, 0x35};
        colours.toneMix  = 0.44;
    }
    else {
        colours.ground   = {0xe3, 0xe5, 0xe8};
        colours.sleeve   = {0xf6, 0xf7, 0xf8};
        colours.ink      = {0x22, 0x25, 0x2b};
        colours.ink2     = {0x56, 0x5c, 0x6b};
        colours.ink3     = {0x7d, 0x83, 0x93};
        colours.rule     = {0xcc, 0xd0, 0xd6};
        colours.wash     = {0xd6, 0xd9, 0xde};
        colours.mark     = {0x2b, 0x5c, 0x9e};
        colours.gap      = {0x9a, 0x58, 0x06};
        colours.toneBase = {0xf6, 0xf7, 0xf8};
        colours.toneMix  = 0.46;
    }
    return colours;
}

QColor Colours::tint(const QColor& tone) const
{
    return mixOklab(tone.isValid() ? tone : ink3, toneBase, toneMix);
}

QColor mixOklab(const QColor& first, const QColor& second, double weight)
{
    const Oklab a  = toOklab(first);
    const Oklab b  = toOklab(second);
    const auto mix = [weight](double x, double y) {
        return x * weight + y * (1.0 - weight);
    };
    return fromOklab({.l = mix(a.l, b.l), .a = mix(a.a, b.a), .b = mix(a.b, b.b)});
}

QColor withAlpha(QColor colour, double alpha)
{
    colour.setAlphaF(static_cast<float>(alpha));
    return colour;
}

const Faces& Faces::instance()
{
    static const Faces faces;
    return faces;
}

Faces::Faces()
{
    const QString family = loadFamily();

    for(size_t i{0}; i < Specs.size(); ++i) {
        const FaceSpec& spec = Specs[i];
        Face& face           = m_faces[i];
        face.font            = makeFont(family, spec);
        face.metrics         = QFontMetricsF{face.font};
        face.lineHeight      = spec.pixels * spec.lineHeight;
        face.baseline
            = (face.lineHeight - face.metrics.ascent() - face.metrics.descent()) / 2.0 + face.metrics.ascent();
    }
}

int lineHeight(Type type)
{
    return static_cast<int>(std::lround(Faces::instance()[type].lineHeight));
}

void drawText(QPainter& painter, const QRectF& rect, const QString& text, Type type, const QColor& colour, Align align)
{
    if(text.isEmpty() || rect.width() <= 0) {
        return;
    }
    const Face& face = Faces::instance()[type];

    double width = face.metrics.horizontalAdvance(text);
    QString line{text};
    if(width > rect.width() + 0.5) {
        line  = face.metrics.elidedText(text, Qt::ElideRight, rect.width());
        width = face.metrics.horizontalAdvance(line);
    }

    double x = rect.left();
    if(align == Align::Right) {
        x = rect.right() - width;
    }
    else if(align == Align::Centre) {
        x = rect.left() + (rect.width() - width) / 2.0;
    }

    painter.setFont(face.font);
    painter.setPen(colour);
    painter.drawText(QPointF{x, rect.top() + face.baseline}, line);
}

std::vector<QString> wrapText(const QString& text, Type type, double width)
{
    std::vector<QString> lines;

    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);

    const QStringList paragraphs = text.split(u'\n');
    for(const QString& paragraph : paragraphs) {
        QTextLayout layout{paragraph, Faces::instance()[type].font};
        layout.setTextOption(option);
        layout.beginLayout();
        while(true) {
            QTextLine line = layout.createLine();
            if(!line.isValid()) {
                break;
            }
            line.setLineWidth(std::max(10.0, width));
            lines.push_back(paragraph.mid(line.textStart(), line.textLength()).trimmed());
        }
        layout.endLayout();
    }
    return lines;
}

double textWidth(const QString& text, Type type)
{
    return Faces::instance()[type].metrics.horizontalAdvance(text);
}

void drawShadow(QPainter& painter, const QRect& box, int offset, int blur, double opacity)
{
    // Corners and edges of a small blurred box, stretched to the size needed
    const int margin = blur;
    const int core   = 2 * blur + 8;
    const int side   = core + 2 * margin;
    const QString key{u"fylibbrowser-shadow-%1-%2"_s.arg(blur).arg(opacity)};

    QPixmap shadow;
    if(!QPixmapCache::find(key, &shadow)) {
        QImage alpha{side, side, QImage::Format_Alpha8};
        alpha.fill(0);
        {
            QPainter alphaPainter{&alpha};
            alphaPainter.fillRect(margin, margin, core, core, QColor{0, 0, 0, static_cast<int>(opacity * 255)});
        }
        blurAlpha(alpha, std::max(1, blur / 4));
        QImage image = alpha.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        shadow       = QPixmap::fromImage(image);
        QPixmapCache::insert(key, shadow);
    }

    const QRect outer = box.translated(0, offset).adjusted(-margin, -margin, margin, margin);
    const int slice   = std::min({2 * margin, outer.width() / 2, outer.height() / 2});
    const int inner   = side - 2 * slice;

    const std::array sourcePos{0, slice, side - slice};
    const std::array sourceSize{slice, inner, slice};
    const std::array targetX{outer.left(), outer.left() + slice, outer.right() + 1 - slice};
    const std::array targetY{outer.top(), outer.top() + slice, outer.bottom() + 1 - slice};
    const std::array targetWidth{slice, outer.width() - 2 * slice, slice};
    const std::array targetHeight{slice, outer.height() - 2 * slice, slice};

    for(size_t row{0}; row < 3; ++row) {
        for(size_t column{0}; column < 3; ++column) {
            painter.drawPixmap(QRect{targetX[column], targetY[row], targetWidth[column], targetHeight[row]}, shadow,
                               QRect{sourcePos[column], sourcePos[row], sourceSize[column], sourceSize[row]});
        }
    }
}

bool animationsEnabled(const QWidget* widget)
{
    return widget->style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, widget) > 0;
}

QString formatDuration(double seconds)
{
    const auto total   = static_cast<int64_t>(std::llround(seconds));
    const auto hours   = total / 3600;
    const auto minutes = total % 3600 / 60;
    const auto rest    = total % 60;
    if(hours > 0) {
        return u"%1:%2:%3"_s.arg(hours).arg(minutes, 2, 10, '0'_L1).arg(rest, 2, 10, '0'_L1);
    }
    return u"%1:%2"_s.arg(minutes).arg(rest, 2, 10, '0'_L1);
}

QString formatLongDuration(double seconds)
{
    const double hours = seconds / 3600.0;
    if(hours >= 1.0) {
        return translate(QT_TRANSLATE_NOOP("LibraryBrowser", "%1 hours"))
            .arg(QLocale{}.toString(hours, 'f', hours < 10.0 ? 1 : 0));
    }
    return translate(QT_TRANSLATE_NOOP("LibraryBrowser", "%1 min"))
        .arg(std::max<int64_t>(1, std::llround(seconds / 60.0)));
}

QString formatSize(uint64_t bytes)
{
    const auto value = static_cast<double>(bytes);
    const QLocale locale;
    if(value >= 1e9) {
        return locale.toString(value / 1e9, 'f', 2) + u" GB"_s;
    }
    if(value >= 1e6) {
        return locale.toString(value / 1e6, 'f', 1) + u" MB"_s;
    }
    return locale.toString(value / 1e3, 'f', 0) + u" kB"_s;
}

QString formatNumber(int64_t number)
{
    return QLocale{}.toString(static_cast<qlonglong>(number));
}

namespace {
// The source language has no plural forms unless its translation is loaded
QString countText(int count, const char* singular, const char* plural)
{
    return translate(count == 1 ? singular : plural).arg(formatNumber(count));
}
} // namespace

QString albumsText(int count)
{
    return countText(count, QT_TRANSLATE_NOOP("LibraryBrowser", "%1 album"),
                     QT_TRANSLATE_NOOP("LibraryBrowser", "%1 albums"));
}

QString artistsText(int count)
{
    return countText(count, QT_TRANSLATE_NOOP("LibraryBrowser", "%1 artist"),
                     QT_TRANSLATE_NOOP("LibraryBrowser", "%1 artists"));
}

QString tracksText(int count)
{
    return countText(count, QT_TRANSLATE_NOOP("LibraryBrowser", "%1 track"),
                     QT_TRANSLATE_NOOP("LibraryBrowser", "%1 tracks"));
}

QColor placeholderColour(const QString& label)
{
    int hue{0};
    for(const QChar ch : label) {
        hue = (hue * 31 + ch.unicode()) % 360;
    }
    return QColor::fromHslF(static_cast<float>(hue) / 360.0F, 0.30F, 0.38F);
}

QString placeholderLetter(const QString& label)
{
    const QString trimmed = label.trimmed();
    return trimmed.isEmpty() ? u"?"_s : trimmed.left(trimmed.front().isHighSurrogate() ? 2 : 1).toUpper();
}
} // namespace Fooyin::LibraryBrowser
