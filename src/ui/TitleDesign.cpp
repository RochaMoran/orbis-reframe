#include "TitleDesign.h"

#include "Scenery.h"

#include <QCoreApplication>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QGlyphRun>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QRegularExpression>
#include <QTextLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>

// (The resources are in a static library; outside any namespace, as the
// macro wants.)
static void initFontResources() { Q_INIT_RESOURCE(fonts); }

namespace titledesign {
namespace {

using title::Design;

QString tr(const char *text) { return QCoreApplication::translate("titledesign", text); }

// --- Movement ---------------------------------------------------------------

// How far through [a, b] `q` is, 0..1.
double part(double q, double a, double b) { return std::clamp((q - a) / (b - a), 0.0, 1.0); }
double easeOut(double t) { return 1.0 - std::pow(1.0 - t, 3.0); }
// Past the end by a tenth, then back to it.
double easeBack(double t)
{
    constexpr double c1 = 1.70158, c3 = c1 + 1.0;
    return t <= 0.0 ? 0.0 : 1.0 + c3 * std::pow(t - 1.0, 3.0) + c1 * std::pow(t - 1.0, 2.0);
}
// Line (or letter) `i` of `n`'s own share of `q`: each sets off a little
// after the one before, the last one ending with it.
double staggered(double q, int i, int n, double share = 0.6)
{
    const double from = n > 1 ? (1.0 - share) * i / (n - 1) : 0.0;
    return part(q, from, from + (n > 1 ? share : 1.0));
}

// Numbers that look random and are the same on every run.
double noise(int a, int b = 0)
{
    uint32_t h = uint32_t(a) * 374761393u + uint32_t(b) * 668265263u + 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return double((h ^ (h >> 16)) & 0xffffff) / 16777215.0;
}

// --- Colour -----------------------------------------------------------------

QColor colour(uint32_t rgb, double alpha = 1.0)
{
    QColor c = QColor::fromRgb(rgb & 0xffffff);
    c.setAlphaF(float(std::clamp(alpha, 0.0, 1.0)));
    return c;
}
bool isLight(uint32_t rgb)
{
    const QColor c = colour(rgb);
    return 0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue() > 140.0;
}
// `wanted` on `ground`, or black or white where it couldn't be read there.
uint32_t readableOn(uint32_t ground, uint32_t wanted)
{
    if (isLight(ground) != isLight(wanted))
        return wanted;
    return isLight(ground) ? 0x141414 : 0xffffff;
}

// --- Text -------------------------------------------------------------------

struct Letter {
    QPainterPath path; // the baseline at y 0, in ems
    QRectF box;
};
struct Line {
    QList<Letter> letters;
    QPainterPath path;
    // From the top of a capital (or of an accent over it) to the baseline or
    // what reaches below it, and across the ink.
    QRectF box;
};

Line shaped(const QString &text, const title::Style &style, double spacing = 0.0)
{
    constexpr int kPx = 200;
    QFont font(familyFor(style.font));
    font.setPixelSize(kPx);
    font.setBold(style.bold);
    font.setItalic(style.italic);
    font.setHintingPreference(QFont::PreferNoHinting);
    if (spacing != 0.0)
        font.setLetterSpacing(QFont::AbsoluteSpacing, spacing * kPx);
    QTextLayout layout(text, font);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    line.setLineWidth(0x01000000);
    layout.endLayout();
    Line out;
    const double ascent = line.ascent();
    const QTransform toEm = QTransform::fromScale(1.0 / kPx, 1.0 / kPx);
    for (const QGlyphRun &run : line.glyphRuns()) {
        const QRawFont raw = run.rawFont();
        const QList<quint32> glyphs = run.glyphIndexes();
        const QList<QPointF> at = run.positions();
        for (qsizetype g = 0; g < glyphs.size(); ++g) {
            const QPainterPath p =
                toEm.map(raw.pathForGlyph(glyphs[g]).translated(at[g].x(), at[g].y() - ascent));
            if (p.isEmpty())
                continue; // a space
            out.letters.push_back({p, p.boundingRect()});
            out.path.addPath(p);
        }
    }
    out.path.setFillRule(Qt::WindingFill);
    const double cap = QFontMetricsF(font).capHeight() / kPx;
    if (!out.path.isEmpty()) {
        const QRectF ink = out.path.boundingRect();
        out.box = ink.united(QRectF(ink.left(), -cap, ink.width(), cap));
    }
    return out;
}

// The text in lines of about `ideal` letters, as even as its words allow;
// its own line breaks are kept.
QStringList broken(const QString &text, int ideal)
{
    QStringList out;
    for (const QString &given : text.split(QLatin1Char('\n'))) {
        const QStringList words = given.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const int n = int(words.size());
        // The cheapest way to break the words from each on.
        QList<double> cost(n + 1, std::numeric_limits<double>::max());
        QList<int> next(n + 1, n);
        cost[n] = 0.0;
        for (int i = n - 1; i >= 0; --i) {
            int length = -1;
            for (int j = i; j < n; ++j) {
                length += 1 + int(words[j].size());
                const double off = length - ideal;
                // Too long is worse than too short.
                const double c = (off > 0 ? 5.0 : 1.0) * off * off + cost[j + 1];
                if (c < cost[i]) {
                    cost[i] = c;
                    next[i] = j + 1;
                }
            }
        }
        for (int i = 0; i < n; i = next[i])
            out << words.mid(i, next[i] - i).join(QLatin1Char(' '));
    }
    return out;
}

// Capitals throughout as a sentence's: script letters don't join in them.
QString asWritten(const QString &text)
{
    if (text != text.toUpper())
        return text;
    QString out = text.toLower();
    for (qsizetype i = 0; i < out.size(); ++i)
        if (i == 0 || out[i - 1].isSpace())
            out[i] = out[i].toUpper();
    return out;
}

struct Laid {
    Line line;
    double size = 1.0; // its ems
    double x = 0.0;    // the box's middle
    double y = 0.0;    // the box's middle
    double w() const { return line.box.width() * size; }
    double h() const { return line.box.height() * size; }
    QRectF rect() const { return {x - w() / 2.0, y - h() / 2.0, w(), h()}; }
    QTransform at() const
    {
        QTransform t;
        t.translate(x, y);
        t.scale(size, size);
        t.translate(-line.box.center().x(), -line.box.center().y());
        return t;
    }
    QPainterPath path() const { return at().map(line.path); }
};

// The lines one under the other, `gap` apart, the whole centred on 0, 0.
struct Block {
    QList<Laid> lines;
    double w = 0.0, h = 0.0;
};
Block stack(const QStringList &texts, const title::Style &style, double gap, double spacing,
            const std::function<double(const Line &)> &sizeOf)
{
    Block b;
    for (const QString &t : texts) {
        Laid l{shaped(t, style, spacing)};
        if (l.line.path.isEmpty())
            continue;
        l.size = sizeOf(l.line);
        b.w = std::max(b.w, l.w());
        l.y = b.h + l.h() / 2.0;
        b.h += l.h() + gap;
        b.lines.push_back(l);
    }
    if (b.lines.isEmpty())
        return b;
    b.h -= gap;
    for (Laid &l : b.lines)
        l.y -= b.h / 2.0;
    return b;
}

// --- Pictures ---------------------------------------------------------------

// A soft copy of `img` in `c`, spread over about `radius` pixels.
QImage blurred(const QImage &img, double radius, const QColor &c)
{
    // Blurred by going down to a few pixels and back up, twice.
    const auto soften = [&](const QImage &from, double r) {
        const double k = std::max(1.0, r / 2.0);
        const QSize small(std::max(1, int(from.width() / k)), std::max(1, int(from.height() / k)));
        return from.scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
            .scaled(from.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    };
    QImage out = soften(soften(img, radius), radius * 0.6);
    out = out.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    QPainter p(&out);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(out.rect(), c);
    return out;
}

// What a design draws: the rectangle it takes up at rest (its middle at 0,
// 0; ems), the paint, and whether a soft shadow goes under it.
struct Scene {
    double w = 0.0, h = 0.0;
    std::function<void(QPainter &, double q)> paint;
    double shadow = 0.55;
};

QPen roundPen(const QColor &c, double width)
{
    return QPen(c, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

// Lines of one width, each as tall as that makes it, rising into place. The
// tallest in the accent.
Scene poster(const title::Style &s)
{
    constexpr double kWidth = 5.0, kTallest = 2.6;
    const Block b = stack(broken(s.text.toUpper(), 7), s, 0.16, 0.0, [&](const Line &l) {
        return std::min(kWidth / l.box.width(), kTallest);
    });
    int tallest = 0;
    for (int i = 1; i < b.lines.size(); ++i)
        if (b.lines[i].h() > b.lines[tallest].h() + 0.01)
            tallest = i;
    const bool rule = b.lines.size() < 2;
    const double under = rule ? 0.36 : 0.0; // a bar under a single line
    return {b.w, b.h + 2.0 * under, [=](QPainter &p, double q) {
                const int n = int(b.lines.size());
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = easeOut(staggered(q, i, n));
                    p.save();
                    p.setClipRect(l.rect().adjusted(-0.1, -0.06, 0.1, 0.06));
                    p.translate(0.0, (1.0 - t) * (l.h() + 0.15));
                    p.fillPath(l.path(), colour(!rule && i == tallest ? s.accent : s.rgb));
                    p.restore();
                }
                if (rule) {
                    const double t = easeOut(part(q, 0.4, 1.0));
                    p.fillRect(QRectF(-b.w / 2.0, b.h / 2.0 + 0.16, b.w * t, 0.16),
                               colour(s.accent));
                }
            }};
}

// The text with hollow copies of it running up and down from it.
Scene echo(const title::Style &s)
{
    constexpr int kCopies = 2;
    const Block b =
        stack(broken(s.text.toUpper(), 12), s, 0.14, 0.0, [](const Line &) { return 1.0; });
    if (b.lines.isEmpty())
        return {};
    const double up = b.lines.first().h() + 0.14, down = b.lines.last().h() + 0.14;
    const double reach = kCopies * std::max(up, down);
    return {b.w, b.h + 2.0 * reach, [=](QPainter &p, double q) {
                const double out = easeOut(part(q, 0.25, 1.0));
                for (int k = kCopies; k >= 1; --k)
                    for (int side : {-1, 1}) {
                        const Laid &l = side < 0 ? b.lines.first() : b.lines.last();
                        QPainterPath path = l.path();
                        path.translate(0.0, side * k * (side < 0 ? up : down) * out);
                        p.setOpacity(out * (k == 1 ? 1.0 : 0.65));
                        p.strokePath(path, roundPen(colour(s.accent), 0.05));
                    }
                p.setOpacity(1.0);
                const double t = part(q, 0.0, 0.45);
                p.setOpacity(t);
                const double grow = 0.8 + 0.2 * easeBack(t);
                p.scale(grow, grow);
                for (const Laid &l : b.lines)
                    p.fillPath(l.path(), colour(s.rgb));
            }};
}

// Slanted letters in two tones that race in from the left, with streaks.
Scene speed(const title::Style &s)
{
    Block b = stack(broken(s.text.toUpper(), 7), s, 0.2, 0.0, [](const Line &) { return 1.0; });
    // Each line set in a little further than the one above.
    const int n = int(b.lines.size());
    const double step = n > 1 ? 0.35 : 0.0;
    for (int i = 0; i < n; ++i)
        b.lines[i].x = (i - (n - 1) / 2.0) * step;
    const double w = b.w + step * (n - 1) + 1.6;
    return {w, b.h + 0.24, [=](QPainter &p, double q) {
                p.shear(-0.12, 0.0);
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = easeOut(staggered(q, i, n, 0.7));
                    const QRectF r = l.rect();
                    p.save();
                    p.translate(-(1.0 - t) * (w + 1.0), 0.0);
                    // Long while it moves.
                    for (int k = 0; k < 3; ++k) {
                        const double y = r.top() + r.height() * (0.24 + 0.27 * k);
                        const double length =
                            (0.45 + 0.35 * noise(i, k)) + (1.0 - t) * (3.0 + 2.0 * noise(k, i));
                        const double x = r.left() - 0.12;
                        QLinearGradient g(x - length, 0.0, x, 0.0);
                        g.setColorAt(0.0, colour(s.accent, 0.0));
                        g.setColorAt(1.0, colour(s.accent));
                        p.fillRect(QRectF(x - length, y - 0.035, length, 0.07), g);
                    }
                    const QPainterPath path = l.path();
                    p.strokePath(path, roundPen(colour(0x101014), 0.14));
                    QLinearGradient g(0.0, r.top(), 0.0, r.bottom());
                    g.setColorAt(0.0, colour(s.rgb));
                    g.setColorAt(0.5, colour(s.rgb));
                    g.setColorAt(0.53, colour(s.accent));
                    g.setColorAt(1.0, colour(s.accent));
                    p.fillPath(path, g);
                    p.restore();
                }
            }};
}

// Every line on a slanted bar of its own, the bars by turns in the accent
// and black, drawn across before the words.
Scene bars(const title::Style &s)
{
    constexpr double kPadX = 0.32, kPadY = 0.2;
    Block b = stack(broken(s.text.toUpper(), 7), s, 2.0 * kPadY + 0.05, 0.0,
                    [](const Line &) { return 1.0; });
    const int n = int(b.lines.size());
    for (int i = 0; i < n; ++i)
        b.lines[i].x = n > 1 ? (i % 2 ? 0.28 : -0.28) : 0.0;
    const double w = b.w + 2.0 * kPadX + 0.8, h = b.h + 2.0 * kPadY;
    constexpr double kTilt = 4.0 * std::numbers::pi / 180.0;
    return {w * std::cos(kTilt) + h * std::sin(kTilt), h * std::cos(kTilt) + w * std::sin(kTilt),
            [=](QPainter &p, double q) {
                p.rotate(-4.0);
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = staggered(q, i, n, 0.7);
                    const uint32_t ground = i % 2 ? 0x141414 : s.accent;
                    const QRectF r = l.rect().adjusted(-kPadX, -kPadY, kPadX, kPadY);
                    const auto across = [&](double far) {
                        const double right = r.left() + r.width() * far;
                        constexpr double kSlant = 0.16;
                        return QPolygonF({QPointF(r.left() + kSlant, r.top()),
                                          QPointF(right + kSlant, r.top()),
                                          QPointF(right - kSlant, r.bottom()),
                                          QPointF(r.left() - kSlant, r.bottom())});
                    };
                    if (t <= 0.0)
                        continue;
                    p.setPen(Qt::NoPen);
                    p.setBrush(colour(ground));
                    p.drawPolygon(across(easeOut(part(t, 0.0, 0.7))));
                    p.save();
                    QPainterPath clip;
                    clip.addPolygon(across(easeOut(part(t, 0.3, 1.0))));
                    p.setClipPath(clip);
                    p.fillPath(l.path(), colour(readableOn(ground, s.rgb)));
                    p.restore();
                }
            }};
}

// Fat letters with a thick white edge, each a little askew, popping up one
// after the other.
Scene sticker(const title::Style &s)
{
    const Block b =
        stack(broken(s.text.toUpper(), 7), s, 0.26, 0.05, [](const Line &) { return 1.0; });
    int count = 0;
    for (const Laid &l : b.lines)
        count += int(l.line.letters.size());
    return {b.w + 0.7, b.h + 0.8, [=](QPainter &p, double q) {
                struct Drawn {
                    QPainterPath path;
                    QColor fill;
                };
                QList<Drawn> all;
                int k = 0;
                for (int i = 0; i < b.lines.size(); ++i) {
                    const Laid &l = b.lines[i];
                    for (const Letter &c : l.line.letters) {
                        const double t = staggered(q, k, count, 0.45);
                        const double grow = easeBack(t);
                        const QPointF mid = c.box.center();
                        QTransform m = l.at();
                        m.translate(mid.x(), mid.y() + (k % 2 ? 0.045 : -0.045));
                        m.rotate((noise(k, 7) - 0.5) * 13.0 - (1.0 - t) * 40.0);
                        m.scale(grow, grow);
                        m.translate(-mid.x(), -mid.y());
                        if (grow > 0.02)
                            all.push_back({m.map(c.path), colour(i % 2 ? s.rgb : s.accent)});
                        ++k;
                    }
                }
                const uint32_t edge = 0x17141f;
                for (const Drawn &d : all)
                    p.strokePath(d.path, roundPen(colour(edge), 0.44));
                for (const Drawn &d : all)
                    p.strokePath(d.path, roundPen(colour(0xffffff), 0.3));
                for (const Drawn &d : all) {
                    p.strokePath(d.path, roundPen(colour(edge), 0.1));
                    p.fillPath(d.path, d.fill);
                }
            }};
}

// Brush letters over a stroke of paint.
Scene brush(const title::Style &s)
{
    constexpr double kPadX = 0.5, kPadY = 0.16;
    const Block b =
        stack(broken(s.text, 8), s, 2.0 * kPadY + 0.1, 0.0, [](const Line &) { return 1.0; });
    const int n = int(b.lines.size());
    const double w = b.w + 2.0 * kPadX + 0.7, h = b.h + 2.0 * kPadY + 0.1;
    constexpr double kTilt = 5.0 * std::numbers::pi / 180.0;
    return {w * std::cos(kTilt) + h * std::sin(kTilt), h * std::cos(kTilt) + w * std::sin(kTilt),
            [=](QPainter &p, double q) {
                p.rotate(-5.0);
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = staggered(q, i, n, 0.7);
                    const QRectF r = l.rect().adjusted(-kPadX, -kPadY, kPadX, kPadY);
                    const double painted = easeOut(part(t, 0.0, 0.7));
                    // Bristles: strips side by side, each with its own ends.
                    constexpr int kBristles = 22;
                    const double each = r.height() / kBristles;
                    p.setPen(Qt::NoPen);
                    p.setBrush(colour(s.accent));
                    for (int k = 0; painted > 0.0 && k < kBristles; ++k) {
                        // The outer ones shorter.
                        const double edge = std::abs(2.0 * (k + 0.5) / kBristles - 1.0);
                        const double in = 0.35 * edge * edge;
                        const double left = r.left() - 0.3 * noise(k, 2 * i) + in;
                        const double right = r.right() + 0.35 * noise(k, 2 * i + 1) - in;
                        p.drawRoundedRect(QRectF(left, r.top() + k * each, (right - left) * painted,
                                                 each * (edge > 0.8 ? 0.75 : 1.25)),
                                          each * 0.4, each * 0.4);
                    }
                    p.save();
                    p.setClipRect(QRectF(r.left() - 0.3, r.top() - 0.3,
                                         (r.width() + 0.6) * part(t, 0.3, 1.0), r.height() + 0.6));
                    p.fillPath(l.path(), colour(readableOn(s.accent, s.rgb)));
                    p.restore();
                }
            }};
}

// Glass tubes in script, lit with a flicker, the lines by turns in the
// accent and its opposite.
Scene neon(const title::Style &s)
{
    const Block b =
        stack(broken(asWritten(s.text), 8), s, 0.24, 0.0, [](const Line &) { return 1.0; });
    const QColor other =
        QColor::fromHsv((std::max(0, colour(s.accent).hsvHue()) + 170) % 360, 200, 255);
    Scene scene{b.w + 1.3, b.h + 1.5, {}, 0.0};
    scene.paint = [=](QPainter &p, double q) {
        // Off and on a few times, then lit.
        const auto lit = [](double t) {
            constexpr double kFlicker[] = {0.0, 0.7, 0.15, 0.9, 0.25, 0.6, 1.0};
            return t >= 1.0 ? 1.0 : kFlicker[std::clamp(int(t * 7.0), 0, 6)];
        };
        const QTransform toPx = p.transform();
        const double em = toPx.m11();
        QImage tubes(p.device()->width(), p.device()->height(),
                     QImage::Format_RGBA8888_Premultiplied);
        const int n = int(b.lines.size());
        for (int i = 0; i <= n; ++i) {
            // Last, a tube underneath.
            const double on = lit(staggered(q, i, n + 1, 0.7));
            if (on <= 0.0)
                continue;
            const QColor c = i % 2 ? other : colour(s.accent);
            QPainterPath path;
            if (i < n)
                path = b.lines[i].path();
            else {
                const double y = b.h / 2.0 + 0.3;
                path.moveTo(-b.w * 0.42, y);
                path.quadTo(0.0, y + 0.18, b.w * 0.42, y - 0.06);
            }
            tubes.fill(Qt::transparent);
            {
                QPainter t(&tubes);
                t.setRenderHint(QPainter::Antialiasing);
                t.setTransform(toPx);
                t.strokePath(path, roundPen(c, 0.1));
                if (i < n)
                    t.fillPath(path, c);
            }
            p.save();
            p.resetTransform();
            p.setOpacity(0.55 * on);
            // Dark right round it, for a bright sky behind.
            p.drawImage(0, 0, blurred(tubes, 0.4 * em, colour(0x05030c)));
            p.setOpacity(on);
            p.drawImage(0, 0, blurred(tubes, 0.5 * em, c));
            p.drawImage(0, 0, blurred(tubes, 0.16 * em, c));
            p.restore();
            p.setOpacity(on);
            p.strokePath(path, roundPen(c, 0.07));
            const QColor core = QColor::fromRgbF(
                0.82f + 0.18f * c.redF(), 0.82f + 0.18f * c.greenF(), 0.82f + 0.18f * c.blueF());
            if (i < n)
                p.fillPath(path, core);
            else
                p.strokePath(path, roundPen(core, 0.035));
            p.setOpacity(1.0);
        }
    };
    return scene;
}

// Solid letters standing out of a burst, that slam into it.
Scene comic(const title::Style &s)
{
    const Block b =
        stack(broken(s.text.toUpper(), 7), s, 0.18, 0.02, [](const Line &) { return 1.0; });
    const double rx = b.w / 2.0 * 1.12 + 0.55, ry = b.h / 2.0 * 1.25 + 0.6;
    return {
        2.0 * rx * 1.12, 2.0 * ry * 1.12, [=](QPainter &p, double q) {
            p.rotate(-5.0);
            constexpr int kSpikes = 20;
            const auto burst = [&](double k) {
                QPolygonF star;
                for (int i = 0; i < 2 * kSpikes; ++i) {
                    const double a = std::numbers::pi * i / kSpikes;
                    const double r = k * (i % 2 ? 0.84 : 1.0 + 0.1 * (noise(i, 3) - 0.3));
                    star << QPointF(rx * r * std::cos(a), ry * r * std::sin(a));
                }
                return star;
            };
            if (const double t = easeBack(part(q, 0.0, 0.55)); t > 0.02) {
                p.setPen(QPen(colour(0x141414), 0.09, Qt::SolidLine, Qt::RoundCap, Qt::MiterJoin));
                p.setBrush(colour(s.accent));
                p.drawPolygon(burst(t));
            }
            const double t = part(q, 0.3, 1.0);
            if (t <= 0.0)
                return;
            const double k = 1.0 + 0.7 * std::pow(1.0 - t, 3.0);
            p.scale(k, k);
            // The letters' edge once, then shifted over itself for the depth.
            QImage edge(p.device()->width(), p.device()->height(),
                        QImage::Format_RGBA8888_Premultiplied);
            edge.fill(Qt::transparent);
            QPainterPath all;
            all.setFillRule(Qt::WindingFill);
            for (const Laid &l : b.lines)
                all.addPath(l.path());
            {
                QPainter e(&edge);
                e.setRenderHint(QPainter::Antialiasing);
                e.setTransform(p.transform());
                e.strokePath(all, roundPen(colour(0x141414), 0.13));
                e.fillPath(all, colour(0x141414));
            }
            const QTransform toPx = p.transform();
            constexpr int kDepth = 9;
            p.setOpacity(std::min(1.0, t * 3.0));
            p.resetTransform();
            for (int d = kDepth; d >= 0; --d)
                p.drawImage(toPx.map(QPointF(0.018 * d, 0.018 * d)) - toPx.map(QPointF(0.0, 0.0)),
                            edge);
            p.setTransform(toPx);
            p.fillPath(all, colour(s.rgb));
        }};
}

// A magazine's: italic serifs between thin rules, the last line in the
// accent, coming up quietly.
Scene editorial(const title::Style &s)
{
    const Block b = stack(broken(s.text, 9), s, 0.2, 0.01, [](const Line &) { return 1.0; });
    const double rule = b.h / 2.0 + 0.42;
    const double w = std::max(b.w, 2.4);
    return {w + 0.2, 2.0 * rule + 0.3,
            [=](QPainter &p, double q) {
                const int n = int(b.lines.size());
                const double open = easeOut(part(q, 0.0, 0.7));
                for (int side : {-1, 1}) {
                    const double y = side * rule, half = 0.5 * w * open;
                    // Broken in the middle by a diamond.
                    p.fillRect(QRectF(-half, y - 0.0125, std::max(0.0, half - 0.16), 0.025),
                               colour(s.rgb, 0.9));
                    p.fillRect(QRectF(0.16, y - 0.0125, std::max(0.0, half - 0.16), 0.025),
                               colour(s.rgb, 0.9));
                    const double d = 0.075 * open;
                    p.setPen(Qt::NoPen);
                    p.setBrush(colour(s.accent));
                    p.drawPolygon(QPolygonF(
                        {QPointF(0, y - d), QPointF(d, y), QPointF(0, y + d), QPointF(-d, y)}));
                }
                for (int i = 0; i < n; ++i) {
                    const double t = staggered(part(q, 0.15, 1.0), i, n, 0.75);
                    p.setOpacity(t);
                    p.fillPath(b.lines[i].path().translated(0.0, (1.0 - easeOut(t)) * 0.35),
                               colour(n > 1 && i + 1 == n ? s.accent : s.rgb));
                }
            },
            0.9};
}

// A patch: the lines of one width in a double frame that draws itself.
Scene badge(const title::Style &s)
{
    constexpr double kWidth = 4.0;
    const Block b = stack(broken(s.text.toUpper(), 7), s, 0.17, 0.04,
                          [&](const Line &l) { return std::min(kWidth / l.box.width(), 2.0); });
    const double w = std::max(b.w, 2.6) + 1.3, h = b.h + 1.7;
    return {w + 0.2, h + 0.5, [=](QPainter &p, double q) {
                const QRectF outer(-w / 2.0, -h / 2.0, w, h);
                const double draw = easeOut(part(q, 0.0, 0.75));
                const double radius = 0.42;
                p.setPen(Qt::NoPen);
                p.setBrush(colour(0x101216, 0.62 * part(q, 0.1, 0.6)));
                p.drawRoundedRect(outer, radius, radius);
                const auto frame = [&](double in, double width, const QColor &c) {
                    QPainterPath path;
                    path.addRoundedRect(outer.adjusted(in, in, -in, -in), radius - in * 0.6,
                                        radius - in * 0.6);
                    if (draw <= 0.0)
                        return;
                    QPen pen(c, width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
                    if (draw < 1.0) {
                        const double all = path.length() / width;
                        pen.setDashPattern({all * draw, all + 1.0});
                    }
                    p.strokePath(path, pen);
                };
                frame(0.0, 0.09, colour(s.accent));
                frame(0.17, 0.03, colour(s.rgb));
                // Stars across the top of the frame, and the bottom.
                for (int side : {-1, 1})
                    for (int k = -1; k <= 1; ++k) {
                        const double grow =
                            easeBack(part(q, 0.55 + 0.1 * (k + 1), 0.8 + 0.1 * (k + 1)));
                        const double r = (k ? 0.12 : 0.17) * grow;
                        QPolygonF star;
                        for (int i = 0; i < 10; ++i) {
                            const double a = std::numbers::pi * (i / 5.0 - 0.5);
                            const double at = i % 2 ? 0.42 * r : r;
                            star << QPointF(k * 0.42 + at * std::cos(a),
                                            side * (h / 2.0 - 0.45) + at * std::sin(a));
                        }
                        p.setPen(Qt::NoPen);
                        p.setBrush(colour(s.accent));
                        p.drawPolygon(star);
                    }
                const double t = part(q, 0.25, 0.9);
                const double grow = 0.7 + 0.3 * easeBack(t);
                p.setOpacity(t);
                p.scale(grow, grow);
                for (int i = 0; i < b.lines.size(); ++i)
                    p.fillPath(b.lines[i].path(), colour(i % 2 ? s.accent : s.rgb));
            }};
}

// Torn between cyan and the accent, in slices that settle.
Scene glitch(const title::Style &s)
{
    constexpr double kWidth = 5.0;
    const Block b = stack(broken(s.text.toUpper(), 7), s, 0.16, 0.0,
                          [&](const Line &l) { return std::min(kWidth / l.box.width(), 2.0); });
    return {b.w + 1.0, b.h + 0.2, [=](QPainter &p, double q) {
                if (q <= 0.0)
                    return;
                QPainterPath all;
                for (const Laid &l : b.lines)
                    all.addPath(l.path());
                const double left = 1.0 - q;
                const int frame = int(q * 9.0);
                constexpr int kSlices = 11;
                const double top = -b.h / 2.0 - 0.1, each = (b.h + 0.2) / kSlices;
                for (int k = 0; k < kSlices; ++k) {
                    // One slice stays torn.
                    const double tear = q >= 1.0 ? (k == 6 ? 0.09 : 0.0)
                                                 : (noise(k, frame) - 0.5) * (0.2 + 1.2 * left);
                    if (q < 0.8 && noise(k + 40, frame) < 0.35 * left)
                        continue;
                    const double apart = 0.045 + 0.2 * left * noise(k + 80, frame);
                    p.save();
                    p.setClipRect(QRectF(-b.w, top + k * each, 2.0 * b.w, each + 0.004));
                    p.translate(tear, 0.0);
                    p.fillPath(all.translated(-apart, 0.0), colour(0x00f0ff));
                    p.fillPath(all.translated(apart, 0.0), colour(s.accent));
                    p.fillPath(all, colour(s.rgb));
                    p.restore();
                }
            }};
}

// --- The editorial ones -----------------------------------------------------

// The style in another of the bundled fonts, for a design of two.
title::Style inFont(title::Style s, const char *family)
{
    s.font = QString::fromLatin1(family);
    s.bold = s.italic = false;
    return s;
}

// The longest word (or line, where the text has several) as the one to make
// large, and what comes before and after it.
struct Featured {
    QString before, hero, after;
};
Featured featured(const QString &text)
{
    QStringList parts;
    for (const QString &l : text.split(QLatin1Char('\n')))
        if (const QString line = l.simplified(); !line.isEmpty())
            parts << line;
    if (parts.size() == 1)
        parts = parts.first().split(QLatin1Char(' '));
    qsizetype hero = 0;
    for (qsizetype i = 1; i < parts.size(); ++i)
        if (parts[i].size() > parts[hero].size())
            hero = i;
    return {parts.mid(0, hero).join(QLatin1Char(' ')), parts.value(hero),
            parts.mid(hero + 1).join(QLatin1Char(' '))};
}

// Fine letters made `by` heavier all round, to hold up over a video.
Block heavier(Block b, double by)
{
    QPainterPathStroker pen;
    pen.setWidth(2.0 * by);
    pen.setJoinStyle(Qt::MiterJoin);
    const auto thicken = [&](QPainterPath &path) {
        // (Merged: laid over each other the two would cancel out in places.)
        path = path.united(pen.createStroke(path));
        path.setFillRule(Qt::WindingFill);
    };
    for (Laid &l : b.lines) {
        for (Letter &c : l.line.letters)
            thicken(c.path);
        thicken(l.line.path);
    }
    return b;
}

// Small, widely spaced capitals, no wider than `width`.
Block smallCapitals(const QString &text, const title::Style &s, double width)
{
    return heavier(stack(broken(text.toUpper(), 24), inFont(s, "Tenor Sans"), 0.18, 0.32,
                         [=](const Line &l) { return std::min(0.42, width / l.box.width()); }),
                   0.012);
}

// The letters of a line coming up one after the other from behind its foot.
void rising(QPainter &p, const Laid &l, double q, const QBrush &fill)
{
    const int n = int(l.line.letters.size());
    p.save();
    p.setClipRect(l.rect().adjusted(-0.3, -0.05, 0.3, 0.05), Qt::IntersectClip);
    for (int i = 0; i < n; ++i) {
        const double t = easeOut(staggered(q, i, n, 0.55));
        if (t > 0.0)
            p.fillPath(
                l.at().map(l.line.letters[i].path).translated(0.0, (1.0 - t) * (l.h() + 0.1)),
                fill);
    }
    p.restore();
}

// A magazine's cover: one word huge in a fat face, the rest small and widely
// spaced over and under it, between hairlines.
Scene magazine(const title::Style &s)
{
    constexpr double kWidth = 5.4, kGap = 0.3;
    const Featured f = featured(s.text);
    const Block hero = stack({f.hero.toUpper()}, s, 0.0, 0.0,
                             [](const Line &l) { return std::min(kWidth / l.box.width(), 2.6); });
    if (hero.lines.isEmpty())
        return {};
    const double w = std::max(hero.w, 3.2);
    const Block over = smallCapitals(f.before, s, w * 0.8), under = smallCapitals(f.after, s, w);
    // Always something over and under it: a hairline without words.
    const double top = hero.h / 2.0 + kGap + std::max(over.h, 0.03);
    const double foot = hero.h / 2.0 + kGap + std::max(under.h, 0.03);
    return {w, 2.0 * std::max(top, foot),
            [=](QPainter &p, double q) {
                rising(p, hero.lines.first(), part(q, 0.0, 0.75), colour(s.rgb));
                const double t = easeOut(part(q, 0.45, 1.0));
                const auto beside = [&](const Block &b, double y, bool rules) {
                    // Hairlines out from the words to the sides.
                    const double from = b.lines.isEmpty() ? 0.0 : b.w / 2.0 + 0.22;
                    const double length = std::max(0.0, w / 2.0 - from) * t;
                    if (rules)
                        for (int side : {-1, 1})
                            p.fillRect(
                                QRectF(side < 0 ? -from - length : from, y - 0.014, length, 0.028),
                                colour(s.accent));
                    p.save();
                    p.setOpacity(t);
                    p.translate(0.0, y);
                    for (const Laid &l : b.lines)
                        p.fillPath(l.path(), colour(s.rgb));
                    p.restore();
                };
                beside(over, -hero.h / 2.0 - kGap - over.h / 2.0, true);
                beside(under, hero.h / 2.0 + kGap + under.h / 2.0, true);
            },
            0.9};
}

// Quiet capitals with the last word written across their foot by hand.
Scene written(const title::Style &s, const char *script, double tilt, double thicker,
              const std::function<void(QPainter &, const Laid &, double)> &capitals)
{
    constexpr double kWidth = 5.0;
    QStringList words = s.text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return {};
    const QString last = asWritten(words.size() > 1 ? words.takeLast() : words.first());
    const bool alone = words.size() == 1 && asWritten(words.first()) == last;
    const Block caps =
        alone ? Block{}
              : heavier(stack(broken(words.join(QLatin1Char(' ')).toUpper(), 9), s, 0.2, 0.06,
                              [](const Line &l) { return std::min(kWidth / l.box.width(), 1.7); }),
                        thicker);
    const Block hand = stack({last}, inFont(s, script), 0.0, 0.0, [&](const Line &l) {
        return std::min((alone ? kWidth : std::max(2.6, 0.78 * caps.w)) / l.box.width(), 2.6);
    });
    if (hand.lines.isEmpty())
        return {};
    // It lies over the foot of the capitals, to the right.
    const double lap = alone ? 0.0 : std::min(0.4 * hand.h, 0.45);
    const double all = caps.h + hand.h - lap;
    const double w = std::max(caps.w, hand.w) + 0.5;
    const double rise = std::sin(tilt * std::numbers::pi / 180.0) * hand.w;
    return {w, all + rise + 0.3,
            [=](QPainter &p, double q) {
                p.save();
                p.translate(0.0, -all / 2.0 + caps.h / 2.0);
                for (int i = 0; i < caps.lines.size(); ++i)
                    capitals(p, caps.lines[i],
                             staggered(part(q, 0.0, 0.7), i, int(caps.lines.size()), 0.8));
                p.restore();
                const Laid &l = hand.lines.first();
                p.translate(alone ? 0.0 : (w - 0.5 - hand.w) / 2.0, all / 2.0 - hand.h / 2.0);
                p.rotate(-tilt);
                // From left to right, as a pen goes.
                const double t = part(q, alone ? 0.0 : 0.4, 1.0);
                const QRectF r = l.rect().adjusted(-0.2, -0.3, 0.2, 0.3);
                p.setClipRect(QRectF(r.left(), r.top(), r.width() * t, r.height()));
                p.strokePath(l.path(), roundPen(colour(0x000000, 0.35), 0.12));
                p.fillPath(l.path(), colour(s.accent));
            },
            0.9};
}

Scene signature(const title::Style &s)
{
    return written(s, "Great Vibes", 5.0, 0.025,
                   [=](QPainter &p, const Laid &l, double q) { rising(p, l, q, colour(s.rgb)); });
}

// The eighties: chrome capitals under a brush script.
Scene retro(const title::Style &s)
{
    return written(s, "Mr Dafoe", 7.0, 0.012, [=](QPainter &p, const Laid &l, double q) {
        if (q <= 0.0)
            return;
        const QRectF r = l.rect();
        const QPainterPath path = l.path();
        p.setOpacity(std::min(1.0, q * 3.0));
        p.save();
        // From close by.
        const double k = 1.0 + 0.5 * std::pow(1.0 - q, 3.0);
        p.translate(r.center());
        p.scale(k, k);
        p.translate(-r.center());
        p.strokePath(path, roundPen(colour(0x0b0620), 0.16 * l.size));
        QLinearGradient chrome(0.0, r.top(), 0.0, r.bottom());
        const QColor sky = colour(0x6fb0ff);
        chrome.setColorAt(0.0, sky);
        chrome.setColorAt(0.46, colour(s.rgb));
        chrome.setColorAt(0.5, colour(0x43308a));
        chrome.setColorAt(0.56, colour(0xb98cf0));
        chrome.setColorAt(1.0, colour(0xffffff));
        p.fillPath(path, chrome);
        // A glint running across.
        if (const double t = part(q, 0.35, 1.0); t > 0.0 && t < 1.0) {
            const double x = r.left() - 0.6 + (r.width() + 1.2) * t;
            p.setClipPath(path);
            QLinearGradient glint(x - 0.45, 0.0, x + 0.45, 0.25);
            glint.setColorAt(0.0, colour(0xffffff, 0.0));
            glint.setColorAt(0.5, colour(0xffffff));
            glint.setColorAt(1.0, colour(0xffffff, 0.0));
            p.fillRect(r, glint);
        }
        p.restore();
        p.setOpacity(1.0);
    });
}

// A film's title: thin capitals that drift apart, over a hairline.
Scene cinema(const title::Style &s)
{
    const Block b = heavier(
        stack(broken(s.text.toUpper(), 9), s, 0.34, 0.3, [](const Line &) { return 1.0; }), 0.022);
    const double w = std::max(b.w, 3.0);
    return {w + 0.2, b.h + 1.1,
            [=](QPainter &p, double q) {
                for (const Laid &l : b.lines) {
                    const QTransform at = l.at();
                    const double middle = l.line.box.center().x();
                    for (const Letter &c : l.line.letters) {
                        const double off = c.box.center().x() - middle;
                        // The middle ones first.
                        const double from = 0.35 * std::abs(off) / std::max(0.01, w / 2.0);
                        const double t = part(q, from, from + 0.65);
                        p.setOpacity(t);
                        p.fillPath(at.map(c.path).translated(-0.35 * off * (1.0 - easeOut(q)), 0.0),
                                   colour(s.rgb));
                    }
                }
                p.setOpacity(1.0);
                const double half = 0.5 * w * easeOut(part(q, 0.3, 1.0));
                QLinearGradient g(-half, 0.0, half, 0.0);
                g.setColorAt(0.0, colour(s.accent, 0.0));
                g.setColorAt(0.5, colour(s.accent));
                g.setColorAt(1.0, colour(s.accent, 0.0));
                if (half > 0.0)
                    p.fillRect(QRectF(-half, b.h / 2.0 + 0.4, 2.0 * half, 0.035), g);
            },
            0.9};
}

// A Swiss poster's: heavy letters set to the left against a bar, a square for
// a full stop.
Scene swiss(const title::Style &s)
{
    Block b = stack(broken(s.text, 9), s, 0.16, -0.03, [](const Line &) { return 1.0; });
    if (b.lines.isEmpty())
        return {};
    constexpr double kBar = 0.13, kIn = 0.34, kStop = 0.2;
    for (Laid &l : b.lines)
        l.x = (l.w() - b.w) / 2.0;
    const double w = b.w + kBar + kIn + kStop + 0.1;
    return {
        w, b.h + 0.2, [=](QPainter &p, double q) {
            const int n = int(b.lines.size());
            p.translate(-w / 2.0, 0.0);
            const double tall = (b.h + 0.2) * easeOut(part(q, 0.0, 0.45));
            p.fillRect(QRectF(0.0, -(b.h + 0.2) / 2.0, kBar, tall), colour(s.accent));
            p.save();
            p.setClipRect(QRectF(kBar + 0.04, -b.h, w + 0.2, 2.0 * b.h));
            p.translate(kBar + kIn + b.w / 2.0, 0.0);
            for (int i = 0; i < n; ++i) {
                const Laid &l = b.lines[i];
                const double t = easeOut(staggered(part(q, 0.2, 0.9), i, n, 0.7));
                if (t > 0.0)
                    p.fillPath(l.path().translated((t - 1.0) * (l.w() + kIn), 0.0), colour(s.rgb));
            }
            const Laid &l = b.lines.last();
            const double grow = kStop * easeBack(part(q, 0.8, 1.0));
            const double foot = l.at().map(QPointF(0.0, 0.0)).y();
            p.fillRect(QRectF(l.rect().right() + 0.09, foot - grow, grow, grow), colour(s.accent));
            p.restore();
        }};
}

// Serifs across a thin frame, which stops where they pass.
Scene frame(const title::Style &s)
{
    const Block b = heavier(
        stack(broken(s.text.toUpper(), 11), s, 0.18, 0.02, [](const Line &) { return 1.0; }),
        0.012);
    const double fw = std::max(2.0, b.w * 0.74), fh = b.h + 1.7;
    return {std::max(b.w, fw) + 0.1, fh + 0.1,
            [=](QPainter &p, double q) {
                const double t = easeOut(part(q, 0.0, 0.7));
                constexpr double kThin = 0.035;
                const double x = fw / 2.0, y = fh / 2.0, gap = b.h / 2.0 + 0.22;
                const QColor line = colour(s.accent);
                for (int side : {-1, 1}) {
                    // Out from the middle of the top and the foot, then on to
                    // the text.
                    p.fillRect(QRectF(-x * t, side * y - kThin / 2.0, 2.0 * x * t, kThin), line);
                    const double down = (y - gap) * part(q, 0.35, 0.85);
                    for (int end : {-1, 1})
                        p.fillRect(
                            QRectF(end * x - kThin / 2.0, side < 0 ? -y : y - down, kThin, down),
                            line);
                }
                const int n = int(b.lines.size());
                for (int i = 0; i < n; ++i)
                    rising(p, b.lines[i], staggered(part(q, 0.2, 1.0), i, n, 0.75), colour(s.rgb));
            },
            0.9};
}

// Outlined italics that fill up from the left, a hollow copy behind them.
Scene fill(const title::Style &s)
{
    constexpr double kWidth = 5.0, kOff = 0.09;
    const Block b = stack(broken(s.text, 8), s, 0.24, 0.0,
                          [](const Line &l) { return std::min(kWidth / l.box.width(), 1.9); });
    return {b.w + 0.3, b.h + 0.3,
            [=](QPainter &p, double q) {
                const int n = int(b.lines.size());
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = staggered(q, i, n, 0.75);
                    if (t <= 0.0)
                        continue;
                    const QPainterPath path = l.path();
                    const double off = kOff * easeOut(part(t, 0.6, 1.0));
                    p.setOpacity(part(t, 0.0, 0.25));
                    p.strokePath(path.translated(off, off), roundPen(colour(s.accent), 0.04));
                    p.strokePath(path, roundPen(colour(s.rgb), 0.04));
                    const QRectF r = l.rect().adjusted(-0.2, -0.2, 0.2, 0.2);
                    const double x = (r.width() + 0.5) * easeOut(part(t, 0.25, 0.95));
                    QPainterPath clip;
                    clip.addPolygon(
                        QPolygonF({r.topLeft(), QPointF(r.left() + x, r.top()),
                                   QPointF(r.left() + x - 0.5, r.bottom()), r.bottomLeft()}));
                    p.save();
                    p.setClipPath(clip);
                    p.fillPath(path, colour(s.rgb));
                    p.restore();
                }
                p.setOpacity(1.0);
            },
            0.8};
}

// Very tall letters whose halves come in from either side and don't quite
// meet.
Scene halves(const title::Style &s)
{
    constexpr double kWidth = 5.2, kApart = 0.035, kShift = 0.03;
    const Block b = stack(broken(s.text.toUpper(), 9), s, 0.3, 0.02,
                          [](const Line &l) { return std::min(kWidth / l.box.width(), 3.0); });
    return {b.w + 0.5, b.h + 0.2, [=](QPainter &p, double q) {
                const int n = int(b.lines.size());
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = easeOut(staggered(q, i, n, 0.75));
                    if (t <= 0.0)
                        continue;
                    const QPainterPath path = l.path();
                    const QRectF r = l.rect().adjusted(-0.4, -0.1, 0.4, 0.1);
                    const double far = (1.0 - t) * (b.w + 0.6);
                    for (int side : {-1, 1}) {
                        const double cut = l.y + 0.06 * l.h();
                        p.save();
                        p.setClipRect(
                            side < 0 ? QRectF(-b.w, r.top(), 2.0 * b.w, cut - r.top())
                                     : QRectF(-b.w, cut + kApart, 2.0 * b.w, r.bottom() - cut));
                        p.setOpacity(std::min(1.0, 2.0 * t));
                        p.fillPath(path.translated(side * (far + kShift), side < 0 ? 0.0 : kApart),
                                   colour(side < 0 ? s.rgb : s.accent));
                        p.restore();
                    }
                }
            }};
}

// Solid slabs the video shows through: the letters are cut out of them.
Scene stencil(const title::Style &s)
{
    constexpr double kWidth = 4.8, kPad = 0.2;
    const Block b = stack(broken(s.text.toUpper(), 8), s, 2.0 * kPad + 0.08, 0.02,
                          [](const Line &l) { return std::min(kWidth / l.box.width(), 2.0); });
    const double w = b.w + 2.0 * kPad, h = b.h + 2.0 * kPad;
    return {w, h,
            [=](QPainter &p, double q) {
                const int n = int(b.lines.size());
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = easeOut(staggered(q, i, n, 0.7));
                    const QRectF r = l.rect();
                    const QRectF slab(-w / 2.0, r.top() - kPad, w, r.height() + 2.0 * kPad);
                    p.save();
                    p.setClipRect(QRectF(i % 2 ? slab.right() - w * t : slab.left(), slab.top(),
                                         w * t, slab.height()));
                    p.fillRect(slab, colour(i % 2 ? s.accent : s.rgb));
                    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                    // The words run into place inside it.
                    p.fillPath(l.path().translated((i % 2 ? 1.0 : -1.0) * (1.0 - t) * 1.5, 0.0),
                               Qt::black);
                    p.restore();
                }
            },
            0.0};
}

// A theatre's sign: heavy letters with a row of light bulbs along the inside
// of them, that light up one after the other.
Scene marquee(const title::Style &s)
{
    constexpr double kWidth = 5.4, kInset = 0.105, kEvery = 0.15, kBulb = 0.036;
    const Block b = stack(broken(s.text.toUpper(), 8), s, 0.3, 0.05,
                          [](const Line &l) { return std::min(kWidth / l.box.width(), 1.7); });
    QList<QPointF> bulbs;
    for (const Laid &l : b.lines)
        for (const Letter &letter : l.line.letters) {
            const QPainterPath path = l.at().map(letter.path);
            const qsizetype first = bulbs.size();
            // Along each outline, a step to the inside of it; where a stroke is
            // too thin for a row on either side, one is left.
            for (const QPolygonF &round : path.toSubpathPolygons()) {
                double next = 0.0, gone = 0.0;
                for (qsizetype k = 1; k < round.size(); ++k) {
                    const QPointF a = round[k - 1], d = round[k] - a;
                    const double length = std::hypot(d.x(), d.y());
                    for (; length > 0.0 && next <= gone + length; next += 0.02) {
                        const QPointF on = a + d * ((next - gone) / length);
                        const QPointF side = QPointF(-d.y(), d.x()) * (kInset / length);
                        for (const QPointF &at : {on + side, on - side}) {
                            const auto close = [&](const QPointF &o) {
                                return std::hypot(o.x() - at.x(), o.y() - at.y()) < kEvery;
                            };
                            if (path.contains(at) &&
                                std::none_of(bulbs.begin() + first, bulbs.end(), close))
                                bulbs.push_back(at);
                        }
                    }
                    gone += length;
                }
            }
        }
    // From left to right.
    std::sort(bulbs.begin(), bulbs.end(),
              [](const QPointF &a, const QPointF &c) { return a.x() < c.x(); });
    return {b.w + 0.9, b.h + 0.9,
            [=](QPainter &p, double q) {
                p.setOpacity(part(q, 0.0, 0.2));
                for (const Laid &l : b.lines) {
                    const QPainterPath path = l.path();
                    // Deep letters: their side below them.
                    p.strokePath(path.translated(0.035, 0.05), roundPen(colour(0x12060a), 0.13));
                    p.strokePath(path, roundPen(colour(s.rgb), 0.075));
                    const QRectF r = l.rect();
                    QLinearGradient face(0.0, r.top(), 0.0, r.bottom());
                    const QColor c = colour(s.accent);
                    face.setColorAt(0.0, c);
                    face.setColorAt(1.0, c.darker(170));
                    p.fillPath(path, face);
                }
                p.setPen(Qt::NoPen);
                const int n = int(bulbs.size());
                for (int i = 0; i < n; ++i) {
                    const double t = part(q, 0.2 + 0.7 * i / n, 0.3 + 0.7 * i / n);
                    p.setOpacity(part(q, 0.0, 0.2));
                    p.setBrush(colour(0x3a1a12));
                    p.drawEllipse(bulbs[i], kBulb, kBulb);
                    if (t <= 0.0)
                        continue;
                    p.setOpacity(t);
                    QRadialGradient glow(bulbs[i], 4.2 * kBulb);
                    glow.setColorAt(0.0, colour(0xffd27a, 0.75));
                    glow.setColorAt(0.4, colour(0xffb040, 0.28));
                    glow.setColorAt(1.0, colour(0xff9020, 0.0));
                    p.setBrush(glow);
                    p.drawEllipse(bulbs[i], 4.2 * kBulb, 4.2 * kBulb);
                    p.setBrush(colour(0xfffbe8));
                    p.drawEllipse(bulbs[i], kBulb, kBulb);
                }
                p.setOpacity(1.0);
            },
            0.6};
}

// Written with a light in the dark, as a long exposure sees it: the words
// from left to right, over streaks like a road's at night.
Scene trails(const title::Style &s)
{
    const Block b = stack(broken(asWritten(s.text), 9), s, 0.12, 0.0,
                          [](const Line &l) { return std::min(5.4 / l.box.width(), 2.2); });
    const double w = b.w + 1.6, h = b.h + 1.6;
    Scene scene{w, h, {}, 0.0};
    scene.paint = [=](QPainter &p, double q) {
        const double em = p.transform().m11();
        constexpr int kStreaks = 7;
        const double ahead = easeOut(part(q, 0.0, 0.7));
        for (int i = 0; i < kStreaks; ++i) {
            const double y = b.h * (0.02 + 0.075 * i), bend = 0.32 + 0.06 * i;
            QPainterPath path(QPointF(-w / 2.0, y + bend));
            path.cubicTo(-w * 0.2, y + bend, -w * 0.1, y - 0.35 * bend, w / 2.0, y - 0.5 * bend);
            // Tail lights below, headlights above; clear at both ends.
            const QColor c = i % 3 == 0   ? colour(0xff2a3c)
                             : i % 3 == 1 ? colour(s.accent)
                                          : colour(0xffe6bd);
            const auto run = [&](double alpha) {
                QColor none = c, full = c;
                none.setAlphaF(0.0f);
                full.setAlphaF(float(alpha));
                QLinearGradient g(-w / 2.0, 0.0, w / 2.0, 0.0);
                g.setColorAt(0.0, none);
                g.setColorAt(std::max(0.001, 0.35 * ahead), full);
                g.setColorAt(std::max(0.002, 0.8 * ahead), full);
                g.setColorAt(std::max(0.003, ahead), none);
                return g;
            };
            const double thick = 0.018 + 0.022 * noise(i, 3);
            p.strokePath(path, QPen(run(0.22), thick * 5.0, Qt::SolidLine, Qt::FlatCap));
            p.strokePath(path, QPen(run(0.95), thick, Qt::SolidLine, Qt::FlatCap));
        }
        const int n = int(b.lines.size());
        QImage light(p.device()->width(), p.device()->height(),
                     QImage::Format_RGBA8888_Premultiplied);
        light.fill(Qt::transparent);
        QPointF pen;
        bool writing = false;
        {
            QPainter t(&light);
            t.setRenderHint(QPainter::Antialiasing);
            t.setTransform(p.transform());
            for (int i = 0; i < n; ++i) {
                const Laid &l = b.lines[i];
                const double on = part(q, 0.1 + 0.85 * i / n, 0.1 + 0.85 * (i + 1) / n);
                if (on <= 0.0)
                    continue;
                const QRectF r = l.rect().adjusted(-0.2, -0.3, 0.2, 0.3);
                t.setClipRect(QRectF(r.left(), r.top(), r.width() * on, r.height()));
                t.strokePath(l.path(), roundPen(colour(s.accent), 0.05));
                t.fillPath(l.path(), colour(s.accent));
                if (on < 1.0) {
                    writing = true;
                    pen = {r.left() + r.width() * on, l.y};
                }
            }
        }
        const QTransform toPx = p.transform();
        p.save();
        p.resetTransform();
        p.setOpacity(0.6);
        p.drawImage(0, 0, blurred(light, 0.45 * em, colour(0x080204)));
        p.setOpacity(1.0);
        p.drawImage(0, 0, blurred(light, 0.55 * em, colour(s.accent)));
        p.drawImage(0, 0, blurred(light, 0.15 * em, colour(s.accent)));
        p.drawImage(0, 0, light);
        p.setTransform(toPx);
        for (int i = 0; i < n; ++i) {
            const Laid &l = b.lines[i];
            const double on = part(q, 0.1 + 0.85 * i / n, 0.1 + 0.85 * (i + 1) / n);
            const QRectF r = l.rect().adjusted(-0.2, -0.3, 0.2, 0.3);
            p.setClipRect(QRectF(r.left(), r.top(), r.width() * on, r.height()));
            p.fillPath(l.path(), colour(s.rgb));
        }
        p.restore();
        if (writing) {
            // The light itself.
            QRadialGradient g(pen, 0.55);
            g.setColorAt(0.0, colour(0xffffff));
            g.setColorAt(0.15, colour(s.rgb, 0.9));
            g.setColorAt(0.4, colour(s.accent, 0.4));
            g.setColorAt(1.0, colour(s.accent, 0.0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawEllipse(pen, 0.55, 0.55);
        }
    };
    return scene;
}

// Golden script under a string of coloured lights that come on one by one.
Scene festive(const title::Style &s)
{
    constexpr double kDeep = 0.42, kAbove = 0.62;
    const Block b = stack(broken(asWritten(s.text), 10), s, 0.16, 0.0,
                          [](const Line &l) { return std::min(5.0 / l.box.width(), 1.8); });
    const double w = std::max(b.w, 2.6) + 0.9, h = b.h + kDeep + kAbove + 0.2;
    return {w, h,
            [=](QPainter &p, double q) {
                const int n = int(b.lines.size());
                p.save();
                p.translate(0.0, (kDeep + kAbove) / 2.0); // under the lights
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = part(q, 0.35 * i / n, 0.35 * i / n + 0.6);
                    if (t <= 0.0)
                        continue;
                    const QRectF r = l.rect().adjusted(-0.25, -0.3, 0.25, 0.3);
                    const QPainterPath path = l.path();
                    p.save();
                    p.setClipRect(QRectF(r.left(), r.top(), r.width() * t, r.height()));
                    p.strokePath(path.translated(0.02, 0.05), roundPen(colour(0x2a0508), 0.2));
                    p.strokePath(path, roundPen(colour(s.accent), 0.15));
                    QLinearGradient gold(0.0, l.rect().top(), 0.0, l.rect().bottom());
                    const QColor c = colour(s.rgb);
                    gold.setColorAt(0.0, c.lighter(108));
                    gold.setColorAt(0.45, c);
                    gold.setColorAt(0.62, c.darker(114));
                    gold.setColorAt(1.0, c.lighter(104));
                    p.fillPath(path, gold);
                    p.restore();
                }
                p.restore();
                // Two swags over it, or one over a short text.
                const int swags = w > 4.0 ? 2 : 1;
                const double each = w / swags, top = -h / 2.0 + 0.08;
                const auto wire = [&](double x) {
                    const double u = std::fmod((x + w / 2.0) / each, 1.0) * 2.0 - 1.0;
                    return top + kDeep * (1.0 - u * u);
                };
                const double drawn = easeOut(part(q, 0.0, 0.5));
                QPainterPath line(QPointF(-w / 2.0, top));
                for (double x = -w / 2.0; x < -w / 2.0 + w * drawn - 0.02; x += 0.03)
                    line.lineTo(x, wire(x));
                p.strokePath(line, roundPen(colour(0x10301c), 0.045));
                const int count = std::max(5, int(std::lround(w / 0.46)));
                for (int i = 0; i < count; ++i) {
                    const double at = (i + 0.5) / count;
                    if (at > drawn)
                        break;
                    const double x = -w / 2.0 + at * w;
                    scenery::bulb(p, {x, wire(x)}, 0.3, scenery::bulbColour(i),
                                  0.15 + 0.85 * part(q, 0.35 + 0.5 * at, 0.45 + 0.5 * at));
                }
            },
            0.6};
}

// Fat letters striped like candy canes, with snow lying on them; they drop
// in one by one.
Scene candy(const title::Style &s)
{
    const Block b = stack(broken(s.text.toUpper(), 8), s, 0.34, 0.06,
                          [](const Line &l) { return std::min(5.2 / l.box.width(), 1.8); });
    int count = 0;
    for (const Laid &l : b.lines)
        count += int(l.line.letters.size());
    return {
        b.w + 0.7, b.h + 0.8,
        [=](QPainter &p, double q) {
            int k = 0;
            for (const Laid &l : b.lines)
                for (const Letter &letter : l.line.letters) {
                    const int i = k++;
                    const double t = staggered(q, i, count, 0.5);
                    if (t <= 0.0)
                        continue;
                    const QPainterPath path = l.at().map(letter.path);
                    const QRectF r = path.boundingRect();
                    p.save();
                    p.setOpacity(std::min(1.0, 4.0 * t));
                    p.translate(r.center() + QPointF(0.0, -1.1 * (1.0 - easeBack(t))));
                    p.rotate((noise(i, 7) - 0.5) * 7.0 +
                             (i % 2 ? 1.0 : -1.0) * 25.0 * (1.0 - easeBack(t)));
                    p.translate(-r.center());
                    p.strokePath(path.translated(0.03, 0.05), roundPen(colour(0x4a0a12), 0.22));
                    p.strokePath(path, roundPen(colour(0xffffff), 0.17));
                    p.strokePath(path, roundPen(colour(s.accent).darker(150), 0.05));
                    p.fillPath(path, colour(s.rgb));
                    p.save();
                    p.setClipPath(path);
                    constexpr double kStripe = 0.17;
                    p.setPen(Qt::NoPen);
                    p.setBrush(colour(s.accent));
                    for (double x = r.left() - r.height(); x < r.right(); x += 2.0 * kStripe)
                        p.drawPolygon(QPolygonF({QPointF(x, r.bottom() + 0.05),
                                                 QPointF(x + kStripe, r.bottom() + 0.05),
                                                 QPointF(x + kStripe + r.height(), r.top()),
                                                 QPointF(x + r.height(), r.top())}));
                    // Round, as a cane is.
                    QLinearGradient light(0.0, r.top(), 0.0, r.bottom());
                    light.setColorAt(0.0, colour(0xffffff, 0.25));
                    light.setColorAt(0.5, colour(0xffffff, 0.0));
                    light.setColorAt(1.0, colour(0x400010, 0.28));
                    p.fillRect(r, light);
                    p.restore();
                    // Snow on what faces up, thicker here and there.
                    const QPainterPath cap = path.subtracted(path.translated(0.0, 0.05 * l.size));
                    QPainterPath onTop;
                    for (const QPolygonF &piece : cap.toSubpathPolygons())
                        if (piece.boundingRect().top() < r.top() + 0.3 * r.height())
                            onTop.addPolygon(piece);
                    QPainterPath above;
                    above.addRect(r.adjusted(-0.2, -0.3, 0.2, -0.62 * r.height()));
                    p.setClipPath(above);
                    p.strokePath(onTop.translated(0.0, 0.025), roundPen(colour(0xb9d4ee), 0.13));
                    p.strokePath(onTop.translated(0.0, -0.01), roundPen(colour(0xffffff), 0.13));
                    p.restore();
                }
        },
        0.6};
}

// An exercise as it is written down, "Bench press 4x10 80kg": its name, and the
// numbers it ends with ("4×10 80KG"), empty without any.
struct Exercise {
    QString name, count;
};
Exercise exerciseOf(const QString &text)
{
    static const QRegularExpression times(QStringLiteral("(\\d)\\s*[xX*]\\s*(?=\\d)"));
    QString all = text.simplified().toUpper();
    all.replace(times, QStringLiteral("\\1×"));
    const QStringList words = all.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const auto numbers = [](const QString &w) {
        return std::any_of(w.begin(), w.end(), [](QChar c) { return c.isDigit(); });
    };
    qsizetype first = words.size();
    for (qsizetype i = 1; i < words.size() && first == words.size(); ++i)
        if (numbers(words[i]))
            first = i;
    // What joins the two goes with neither.
    qsizetype end = first;
    while (end > 1 && first < words.size() && words[end - 1].size() == 1 &&
           !words[end - 1][0].isLetterOrNumber())
        --end;
    return {words.mid(0, end).join(QLatin1Char(' ')), words.mid(first).join(QLatin1Char(' '))};
}

// The name's lines and the numbers under them, each across the whole width.
Block exerciseBlock(const title::Style &s, int ideal, double width, double tallest, double gap,
                    bool *counts)
{
    const Exercise e = exerciseOf(s.text);
    QStringList lines = broken(e.name, ideal);
    if (!e.count.isEmpty())
        lines << e.count;
    *counts = !e.count.isEmpty();
    return stack(lines, s, gap, 0.0, [&](const Line &l) {
        return std::min(width / l.box.width(), tallest / l.box.height());
    });
}

// Huge slanted letters that slam down one line after the other and crack, the
// numbers in the accent.
Scene power(const title::Style &s)
{
    constexpr double kWidth = 5.0, kSlant = -0.14;
    bool counts = false;
    const Block b = exerciseBlock(s, 6, kWidth, 2.3, 0.2, &counts);
    const int n = int(b.lines.size());
    const double w = b.w + 2.0 * std::abs(kSlant) * b.h / 2.0 + 0.5, h = b.h + 0.5;
    return {w, h, [=](QPainter &p, double q) {
                p.shear(kSlant, 0.0);
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = staggered(q, i, n, 0.55);
                    if (t <= 0.0)
                        continue;
                    // Down from far above it, there by a third of its time.
                    const double fall = part(t, 0.0, 0.35);
                    const double size = 1.0 + 1.1 * (1.0 - fall) * (1.0 - fall);
                    const bool lit = (counts && i + 1 == n) || (!counts && n > 1 && i + 1 == n);
                    const QRectF r = l.rect();
                    p.save();
                    p.setOpacity(std::min(1.0, fall * 1.6));
                    p.translate(l.x, l.y);
                    p.scale(size, size);
                    p.translate(-l.x, -l.y);
                    const QPainterPath path = l.path();
                    p.strokePath(path.translated(0.05, 0.07), roundPen(colour(0x0b0c0e), 0.12));
                    p.fillPath(path, colour(lit ? s.accent : s.rgb));
                    p.restore();
                    // Splinters off to both sides as it lands.
                    const double burst = part(t, 0.3, 0.8);
                    if (burst > 0.0 && burst < 1.0)
                        for (int k = 0; k < 14; ++k) {
                            const double side = k % 2 ? 1.0 : -1.0;
                            const double from = r.width() / 2.0 * (0.75 + 0.3 * noise(k, i));
                            const double far = from + 0.9 * easeOut(burst) * noise(k, i + 40);
                            const double y = r.top() + r.height() * noise(k, i + 80);
                            const double big = 0.13 * (1.0 - burst) * (0.4 + noise(k, i + 120));
                            const QPointF at(l.x + side * far, y);
                            p.setPen(Qt::NoPen);
                            p.setBrush(colour(k % 3 ? s.rgb : s.accent));
                            p.drawPolygon(QPolygonF({at + QPointF(-big, big * 0.4),
                                                     at + QPointF(big * 0.7, -big),
                                                     at + QPointF(big, big * 0.8)}));
                        }
                    // Cracks and wear, cut out of the letters once they are down.
                    const double worn = part(t, 0.35, 0.6);
                    if (worn <= 0.0)
                        continue;
                    p.save();
                    p.setClipPath(path);
                    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                    p.setPen(Qt::NoPen);
                    p.setBrush(Qt::black);
                    const int marks = int(r.width() * 9.0);
                    for (int k = 0; k < marks; ++k) {
                        // More of them toward the foot.
                        const double down = std::sqrt(noise(k, i + 200));
                        const QPointF at(r.left() + r.width() * noise(k, i + 240),
                                         r.top() + r.height() * down);
                        const double size2 = (0.012 + 0.035 * noise(k, i + 280)) * worn;
                        p.drawPolygon(QPolygonF({at + QPointF(-size2 * 2.2, size2),
                                                 at + QPointF(size2 * 0.4, -size2),
                                                 at + QPointF(size2 * 1.8, size2 * 0.2)}));
                    }
                    for (int k = 0; k < 2; ++k) {
                        double x = r.left() + r.width() * (0.22 + 0.5 * k + 0.12 * noise(k, i));
                        double y = r.top() - 0.05;
                        QPainterPath crack(QPointF(x, y));
                        for (int j = 1; j <= 6 && j <= 6.0 * worn + 0.5; ++j) {
                            x += 0.24 * (noise(k * 7 + j, i + 320) - 0.42);
                            y += r.height() / 5.5;
                            crack.lineTo(x, y);
                        }
                        p.strokePath(crack, QPen(Qt::black, 0.032, Qt::SolidLine, Qt::FlatCap,
                                                 Qt::MiterJoin));
                    }
                    p.restore();
                }
            }};
}

// A loaded barbell over the words: the bar comes across, the plates slide on
// from both ends, and the words drop from it.
Scene barbell(const title::Style &s)
{
    constexpr double kWidth = 5.6, kBar = 5.9, kPlate = 1.5, kGap = 0.24;
    bool counts = false;
    const Block b = exerciseBlock(s, 7, kWidth, 1.9, 0.18, &counts);
    const int n = int(b.lines.size());
    const double h = kPlate + kGap + b.h;
    const double barY = -h / 2.0 + kPlate / 2.0, wordsY = h / 2.0 - b.h / 2.0;
    return {kBar, h, [=](QPainter &p, double q) {
                const double out = easeOut(part(q, 0.0, 0.3));
                const auto metal = [](double y, double half, uint32_t light, uint32_t dark) {
                    QLinearGradient g(0.0, y - half, 0.0, y + half);
                    g.setColorAt(0.0, colour(dark));
                    g.setColorAt(0.35, colour(light));
                    g.setColorAt(1.0, colour(dark));
                    return g;
                };
                p.setPen(Qt::NoPen);
                // The words first: they come out from behind the bar.
                p.save();
                p.setClipRect(QRectF(-kBar, barY, 2.0 * kBar, h));
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = part(q, 0.4 + 0.3 * i / n, 0.7 + 0.3 * i / n);
                    if (t <= 0.0)
                        continue;
                    const double up = (1.0 - easeBack(t)) * (l.y + b.h / 2.0 + l.h());
                    const QPainterPath path = l.path().translated(0.0, wordsY - up);
                    p.strokePath(path, roundPen(colour(0x0b0c0e), 0.12));
                    p.fillPath(path, colour(counts && i + 1 == n ? s.accent : s.rgb));
                }
                p.restore();
                p.setBrush(metal(barY, 0.05, 0xf2f4f7, 0x6d737c));
                p.drawRoundedRect(QRectF(-kBar / 2.0 * out, barY - 0.05, kBar * out, 0.1), 0.05,
                                  0.05);
                struct Plate {
                    double tall, wide;
                    uint32_t rgb;
                };
                const Plate plates[] = {{kPlate, 0.3, s.accent},
                                        {kPlate * 0.8, 0.22, 0x24272c},
                                        {kPlate * 0.56, 0.17, s.rgb}};
                // From the inside out, each stopping against the one before.
                double in = 1.8;
                for (int k = 0; k < 3; ++k) {
                    const Plate &d = plates[k];
                    const double t = part(q, 0.12 + 0.11 * k, 0.36 + 0.11 * k);
                    if (t > 0.0)
                        for (double side : {-1.0, 1.0}) {
                            const double there = in + d.wide / 2.0, end = kBar / 2.0 - d.wide / 2.0;
                            const double at = there + (1.0 - t * t) * (end - there);
                            const QRectF r(side * at - d.wide / 2.0, barY - d.tall / 2.0, d.wide,
                                           d.tall);
                            p.setOpacity(std::min(1.0, t * 2.0));
                            const QColor c = colour(d.rgb);
                            p.setBrush(metal(barY - 0.15 * d.tall, d.tall / 2.0,
                                             c.lighter(118).rgb(), c.darker(150).rgb()));
                            p.drawRoundedRect(r, 0.06, 0.06);
                            // The rim's light.
                            p.setBrush(colour(0xffffff, 0.28));
                            p.drawRoundedRect(
                                QRectF(r.left() + 0.04, r.top() + 0.06, 0.035, d.tall - 0.12),
                                0.017, 0.017);
                            p.setOpacity(1.0);
                        }
                    in += d.wide + 0.035;
                }
                const double clip = part(q, 0.5, 0.6);
                if (clip > 0.0)
                    for (double side : {-1.0, 1.0}) {
                        p.setOpacity(clip);
                        p.setBrush(metal(barY, 0.13, 0xe4e7ec, 0x565b63));
                        p.drawRoundedRect(
                            QRectF(side * (in + 0.07) - 0.06, barY - 0.13, 0.12, 0.26), 0.03, 0.03);
                        p.setOpacity(1.0);
                    }
            }};
}

// What an offer says: the words before its number, the number with what
// belongs to it ("-50%", "C$ 250", "2X1"), and those after.
struct Deal {
    QString before, number, after;
};
Deal dealOf(const QString &text)
{
    const QStringList words =
        text.simplified().toUpper().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const auto has = [](const QString &w, auto of) { return std::any_of(w.begin(), w.end(), of); };
    const auto digits = [&](qsizetype i) {
        return has(words[i], [](QChar c) { return c.isDigit(); });
    };
    // A currency or a percent sign on its own.
    const auto sign = [&](qsizetype i) {
        return words[i].size() <= 3 && has(words[i], [](QChar c) {
                   return c == QLatin1Char('%') || c.category() == QChar::Symbol_Currency;
               });
    };
    qsizetype a = 0;
    while (a < words.size() && !digits(a))
        ++a;
    if (a == words.size())
        return {words.join(QLatin1Char(' ')), {}, {}};
    qsizetype b = a + 1;
    if (a > 0 && sign(a - 1))
        --a;
    if (b < words.size() && sign(b))
        ++b;
    return {words.mid(0, a).join(QLatin1Char(' ')), words.mid(a, b - a).join(QLatin1Char(' ')),
            words.mid(b).join(QLatin1Char(' '))};
}

// A shop's offer: the number huge on a seal in the accent that spins in, the
// words on strips over and under it. Without a number, the words on the strips.
Scene offer(const title::Style &s)
{
    const Deal deal = dealOf(s.text);
    constexpr double kPad = 0.2;
    const auto strips = [&](const QString &text) {
        return stack(broken(text, 12), s, 2.0 * kPad + 0.04, 0.02,
                     [](const Line &l) { return std::min(0.8, 4.2 / l.box.width()); });
    };
    const Block top = strips(deal.before), foot = strips(deal.after);
    Laid number{shaped(deal.number, s)};
    const bool sealed = !number.line.path.isEmpty();
    double seal = 0.0; // its radius
    if (sealed) {
        number.size = std::min(3.4 / number.line.box.width(), 1.9);
        seal = std::hypot(number.w() / 2.0, number.h() / 2.0) + 0.34;
    }
    const auto high = [&](const Block &b) { return b.lines.isEmpty() ? 0.0 : b.h + 2.0 * kPad; };
    // The strips lie over the seal's edge a little.
    const double lap = sealed ? 0.3 : 0.0;
    const double topH = high(top), footH = high(foot);
    const double h =
        topH + footH + 2.0 * seal - (topH > 0.0 ? lap : 0.0) - (footH > 0.0 ? lap : 0.0);
    const double w = std::max({top.w + 2.0 * kPad, foot.w + 2.0 * kPad, 2.0 * seal}) + 0.4;
    const double sealY = -h / 2.0 + (topH > 0.0 ? topH - lap : 0.0) + seal;
    const double topY = -h / 2.0 + topH / 2.0, footY = h / 2.0 - footH / 2.0;
    return {w, h + 0.3, [=](QPainter &p, double q) {
                p.setPen(Qt::NoPen);
                if (sealed) {
                    const double t = part(q, 0.0, 0.55);
                    p.save();
                    p.translate(0.0, sealY);
                    const double grow = std::max(0.001, easeBack(t));
                    p.scale(grow, grow);
                    p.save();
                    p.rotate(-120.0 * (1.0 - easeOut(t)) - 6.0);
                    constexpr int kTeeth = 22;
                    QPolygonF star;
                    for (int k = 0; k < 2 * kTeeth; ++k) {
                        const double a = std::numbers::pi * k / kTeeth;
                        const double r = seal * (k % 2 ? 0.9 : 1.0);
                        star << QPointF(r * std::cos(a), r * std::sin(a));
                    }
                    p.setBrush(colour(s.accent));
                    p.drawPolygon(star);
                    p.setBrush(Qt::NoBrush);
                    p.setPen(
                        QPen(colour(readableOn(s.accent, s.rgb), 0.55), 0.035, Qt::CustomDashLine));
                    p.drawEllipse(QPointF(), seal * 0.84, seal * 0.84);
                    p.restore();
                    p.rotate(-6.0);
                    p.fillPath(number.path(), colour(readableOn(s.accent, s.rgb)));
                    p.restore();
                }
                const auto draw = [&](const Block &b, double y, double from) {
                    const int n = int(b.lines.size());
                    for (int i = 0; i < n; ++i) {
                        const double t = part(q, from + 0.12 * i, from + 0.4 + 0.12 * i);
                        if (t <= 0.0)
                            continue;
                        const Laid &l = b.lines[i];
                        const uint32_t ground = sealed ? 0x141414 : i % 2 ? 0x141414 : s.accent;
                        QRectF r = l.rect().adjusted(-kPad, -kPad, kPad, kPad);
                        p.save();
                        p.translate(0.0, y);
                        p.rotate(-2.5);
                        r.setWidth(r.width() * easeOut(part(t, 0.0, 0.7)));
                        p.setPen(Qt::NoPen);
                        p.setBrush(colour(ground));
                        p.drawRect(r);
                        p.setClipRect(r);
                        p.fillPath(l.path(), colour(readableOn(ground, s.rgb)));
                        p.restore();
                    }
                };
                draw(top, topY, sealed ? 0.3 : 0.0);
                draw(foot, footY, sealed ? 0.4 : 0.3);
            }};
}

// A television's caption: a bar in the accent grows, a dark plate slides out
// from behind it, and the text comes up in it. What follows a colon, a dash or
// a line break goes under it, smaller.
Scene label(const title::Style &s)
{
    static const QRegularExpression cut(QStringLiteral("\\s*(?::\\s|\\s[-–—|·]\\s|\\n)\\s*"));
    QString first = s.text.trimmed(), second;
    if (const auto m = cut.match(first); m.hasMatch() && m.capturedStart() > 0) {
        second = first.mid(m.capturedEnd());
        first = first.left(m.capturedStart());
    }
    second.replace(QLatin1Char('\n'), QLatin1Char(' '));
    constexpr double kBar = 0.16, kPadX = 0.36, kPadY = 0.32, kSmall = 0.62;
    constexpr double kGap = 0.26;
    Block b = stack(broken(first, 16), s, kGap, 0.0, [](const Line &) { return 0.9; });
    const qsizetype heads = b.lines.size();
    const Block under =
        heavier(stack(second.isEmpty() ? QStringList() : broken(second, 26),
                      inFont(s, "Tenor Sans"), kGap, 0.0, [](const Line &) { return kSmall; }),
                0.03);
    if (!under.lines.isEmpty()) {
        const double all = b.h + kGap + under.h;
        for (Laid &l : b.lines)
            l.y += (b.h - all) / 2.0;
        for (Laid l : under.lines) {
            l.y += (all - under.h) / 2.0;
            b.lines.push_back(l);
        }
        b.h = all;
        b.w = std::max(b.w, under.w);
    }
    const double plate = b.w + 2.0 * kPadX, h = b.h + 2.0 * kPadY, w = plate + kBar;
    // All of them start at the left.
    for (Laid &l : b.lines)
        l.x = -w / 2.0 + kBar + kPadX + l.w() / 2.0;
    return {w, h,
            [=](QPainter &p, double q) {
                p.setPen(Qt::NoPen);
                const double up = easeOut(part(q, 0.0, 0.35));
                const double out = easeOut(part(q, 0.2, 0.7));
                p.setBrush(colour(0x101216, 0.86));
                p.drawRect(QRectF(-w / 2.0 + kBar, -h / 2.0, plate * out, h));
                p.setBrush(colour(s.accent));
                p.drawRect(QRectF(-w / 2.0, -h / 2.0 * up, kBar, h * up));
                p.setClipRect(QRectF(-w / 2.0 + kBar, -h / 2.0, plate * out, h));
                const int n = int(b.lines.size());
                for (int i = 0; i < n; ++i) {
                    const double t = easeOut(staggered(part(q, 0.35, 1.0), i, n));
                    p.setOpacity(t);
                    p.fillPath(b.lines[i].path().translated(0.0, 0.4 * (1.0 - t)),
                               colour(i < heads ? s.rgb : s.accent));
                }
                p.setOpacity(1.0);
            },
            0.0};
}

// Letters like glasses: water in the accent runs into them and stays a little
// over half way up, with a wave on it and drops thrown up.
Scene water(const title::Style &s)
{
    const Block b =
        stack(broken(s.text.toUpper(), 9), s, 0.2, 0.0, [](const Line &) { return 1.0; });
    constexpr double kFull = 0.58;
    return {b.w + 0.3, b.h + 0.5, [=](QPainter &p, double q) {
                const int n = int(b.lines.size());
                const QColor deep = colour(s.accent).darker(165),
                             top = colour(s.accent).lighter(125);
                for (int i = 0; i < n; ++i) {
                    const Laid &l = b.lines[i];
                    const double t = staggered(q, i, n, 0.75);
                    if (t <= 0.0)
                        continue;
                    const QRectF r = l.rect();
                    const QPainterPath letters = l.path();
                    p.setOpacity(part(t, 0.0, 0.25));
                    p.strokePath(letters, roundPen(colour(0x04283f, 0.85), 0.13));
                    p.fillPath(letters, colour(s.rgb));
                    // The surface, choppy while it runs in.
                    const double level =
                        r.bottom() - r.height() * kFull * easeBack(part(t, 0.1, 0.9));
                    const double high = r.height() * (0.035 + 0.12 * (1.0 - t));
                    const auto surface = [&](double x, double shift) {
                        return level + high * std::sin(2.0 * std::numbers::pi *
                                                       (x / 1.5 + 2.0 * t + shift + 0.37 * i));
                    };
                    const auto body = [&](double shift, double down) {
                        QPainterPath w(QPointF(r.left() - 0.1, r.bottom() + 0.2));
                        for (double x = r.left() - 0.1; x < r.right() + 0.15; x += 0.05)
                            w.lineTo(x, surface(x, shift) + down);
                        w.lineTo(r.right() + 0.15, r.bottom() + 0.2);
                        w.closeSubpath();
                        return w;
                    };
                    p.save();
                    p.setClipPath(letters);
                    p.fillPath(body(0.45, -0.05), colour(s.accent, 0.45));
                    QLinearGradient g(0.0, r.bottom() - r.height() * kFull, 0.0, r.bottom());
                    g.setColorAt(0.0, top);
                    g.setColorAt(1.0, deep);
                    p.fillPath(body(0.0, 0.0), g);
                    p.restore();
                    // Drops, up and back down as it settles.
                    if (t < 0.95) {
                        p.setPen(Qt::NoPen);
                        p.setBrush(top);
                        for (int k = 0; k < 9; ++k) {
                            const double f = part(t, 0.15 + 0.3 * noise(k, i), 0.95);
                            if (f <= 0.0 || f >= 1.0)
                                continue;
                            const double x = r.left() + r.width() * noise(k, i + 40);
                            const double up = (0.5 + 0.6 * noise(k, i + 60)) * 4.0 * f * (1.0 - f);
                            const double size = 0.03 + 0.04 * noise(k, i + 80);
                            p.drawEllipse(QPointF(x, level - up), size, size * 1.25);
                        }
                    }
                }
                p.setOpacity(1.0);
            }};
}

Scene sceneOf(const title::Style &s)
{
    switch (s.design) {
    case Design::Poster:
        return poster(s);
    case Design::Echo:
        return echo(s);
    case Design::Speed:
        return speed(s);
    case Design::Bars:
        return bars(s);
    case Design::Sticker:
        return sticker(s);
    case Design::Brush:
        return brush(s);
    case Design::Neon:
        return neon(s);
    case Design::Comic:
        return comic(s);
    case Design::Editorial:
        return editorial(s);
    case Design::Badge:
        return badge(s);
    case Design::Glitch:
        return glitch(s);
    case Design::Magazine:
        return magazine(s);
    case Design::Signature:
        return signature(s);
    case Design::Cinema:
        return cinema(s);
    case Design::Swiss:
        return swiss(s);
    case Design::Frame:
        return frame(s);
    case Design::Fill:
        return fill(s);
    case Design::Halves:
        return halves(s);
    case Design::Stencil:
        return stencil(s);
    case Design::Retro:
        return retro(s);
    case Design::Marquee:
        return marquee(s);
    case Design::Trails:
        return trails(s);
    case Design::Festive:
        return festive(s);
    case Design::Candy:
        return candy(s);
    case Design::Power:
        return power(s);
    case Design::Barbell:
        return barbell(s);
    case Design::Offer:
        return offer(s);
    case Design::Label:
        return label(s);
    case Design::Water:
        return water(s);
    case Design::None:
        break;
    }
    return {};
}

QList<Info> make()
{
    QList<Info> list;
    const auto add = [&](Design d, const QString &name, const QString &toolTip, const char *font,
                         uint32_t rgb, uint32_t accent) {
        list.push_back(
            {d, title::designId(d), name, toolTip, QString::fromLatin1(font), rgb, accent});
    };
    add(Design::Editorial, tr("Editorial"),
        tr("A magazine's italic serifs between thin rules, coming up quietly."), "DM Serif Display",
        0xffffff, 0xf0cf94);
    add(Design::Magazine, tr("Magazine"),
        tr("A cover's masthead: one word huge, the rest small and widely spaced around it."),
        "Abril Fatface", 0xffffff, 0xf0cf94);
    add(Design::Stencil, tr("Stencil"),
        tr("The video shows through words cut out of solid slabs that slide in."), "Anton",
        0xffffff, 0xffd400);
    add(Design::Signature, tr("Signature"),
        tr("Serif capitals with the last word written across them by hand."), "Italiana", 0xffffff,
        0xf0cf94);
    add(Design::Cinema, tr("Cinema"),
        tr("A film's title: thin capitals that drift apart over a fine line."), "Italiana",
        0xffffff, 0xffffff);
    add(Design::Frame, tr("Frame"), tr("Serifs across a thin frame that draws itself."),
        "Instrument Serif", 0xffffff, 0xffffff);
    add(Design::Fill, tr("Ink"),
        tr("Outlined italics that fill up from the left, with a hollow copy behind."),
        "DM Serif Display", 0xffffff, 0xff5a36);
    add(Design::Halves, tr("Halves"),
        tr("Very tall letters whose halves come in from either side."), "Six Caps", 0xffffff,
        0xffd400);
    add(Design::Swiss, tr("Swiss"),
        tr("Heavy letters set against a bar, with a square for a full stop."), "Archivo Black",
        0xffffff, 0xff3b30);
    add(Design::Retro, tr("Retro"),
        tr("Chrome capitals with a glint, and the last word in brush script over them."),
        "Michroma", 0xffffff, 0xff3fa4);
    add(Design::Trails, tr("Light trails"),
        tr("Written with a light in the dark, over streaks like a road's at night."), "Mr Dafoe",
        0xfff6e0, 0xff8a1e);
    add(Design::Marquee, tr("Marquee"),
        tr("A theatre's sign: heavy letters whose light bulbs come on one after the other."),
        "Archivo Black", 0xffe9b8, 0xc4162a);
    add(Design::Festive, tr("Festive"),
        tr("Golden script under a string of coloured Christmas lights."), "Pacifico", 0xffd873,
        0xa3121f);
    add(Design::Candy, tr("Candy cane"),
        tr("Fat letters in red and white stripes with snow on top, dropping in one by one."),
        "Lilita One", 0xffffff, 0xe0202e);
    add(Design::Power, tr("Power"),
        tr("Huge slanted letters that slam down and crack, with the numbers in colour."), "Anton",
        0xffffff, 0xd4ff1f);
    add(Design::Barbell, tr("Barbell"),
        tr("The plates slide onto a barbell and the words drop from it, the numbers in colour."),
        "Archivo Black", 0xffffff, 0xff3b30);
    add(Design::Offer, tr("Offer"),
        tr("A shop's seal: the number huge on a star that spins in, the words on strips around "
           "it. Write -50%, 2x1 or a price."),
        "Anton", 0xffffff, 0xff2d3f);
    add(Design::Label, tr("Label"),
        tr("A television's caption: a plate slides out from a coloured bar. What comes after a "
           "colon or a dash goes under it, smaller."),
        "Archivo Black", 0xffffff, 0xffc21a);
    add(Design::Water, tr("Water"),
        tr("Water runs into the letters and stays half way up, with a wave and drops."),
        "Archivo Black", 0xffffff, 0x18b4ff);
    add(Design::Poster, tr("Poster"),
        tr("Huge lines of one width, like a concert poster, rising into place."), "Anton", 0xffffff,
        0xffd400);
    add(Design::Speed, tr("Speed"),
        tr("Slanted racing letters in two tones that shoot in from the side with streaks."),
        "Racing Sans One", 0xffffff, 0xff7a1a);
    add(Design::Bars, tr("Bars"),
        tr("Each line on a slanted coloured bar that is drawn across before the words."),
        "Archivo Black", 0xffffff, 0xffd400);
    add(Design::Sticker, tr("Sticker"),
        tr("Fat, playful letters with a thick white edge that pop up one by one."), "Lilita One",
        0x35d0ff, 0xff4f8b);
    add(Design::Brush, tr("Brush"), tr("Brush letters over a stroke of paint."), "Knewave",
        0xffffff, 0xe8322a);
    add(Design::Neon, tr("Neon"), tr("A neon sign in script that flickers on."), "Pacifico",
        0xffffff, 0xff2fa8);
    add(Design::Comic, tr("Comic"), tr("Solid letters slamming into a comic's burst."), "Bangers",
        0xffffff, 0xff3b30);
    add(Design::Echo, tr("Echo"), tr("The text with hollow copies running up and down from it."),
        "Anton", 0xffffff, 0x7dffb2);
    add(Design::Glitch, tr("Glitch"), tr("Torn into slices of cyan and red that settle."), "Anton",
        0xffffff, 0xff1040);
    add(Design::Badge, tr("Badge"), tr("A patch: the lines in a double frame with stars."),
        "Bebas Neue", 0xffffff, 0xffb52e);
    return list;
}

} // namespace

const QList<Info> &all()
{
    static const QList<Info> designs = make();
    return designs;
}

const Info *find(Design design)
{
    for (const Info &i : all())
        if (i.design == design)
            return &i;
    return nullptr;
}

const Info *find(const QString &id)
{
    for (const Info &i : all())
        if (i.id == id)
            return &i;
    return nullptr;
}

title::Style styled(title::Style style, Design d)
{
    style.design = d;
    if (const Info *i = find(d)) {
        registerFonts();
        style.font = i->font;
        style.bold = false;
        // The one italic among them has no upright: asked for as it is.
        style.italic = i->font == QLatin1String("DM Serif Display");
        style.rgb = i->rgb;
        style.accent = i->accent;
    }
    return style;
}

namespace {
// Adds the bundled fonts; what stood in for a missing font before.
const QString &standIn()
{
    static const QString family = [] {
        const QString before = QFontInfo(QFont(QStringLiteral("Sans Serif"))).family();
        // The window's own text too, should its font be missing.
        for (const QString &asked :
             {QGuiApplication::font().family(), QStringLiteral("Sans Serif")})
            if (asked != before)
                QFont::insertSubstitution(asked, before);
        initFontResources();
        for (const char *file :
             {"Anton-Regular", "ArchivoBlack-Regular", "Bangers-Regular", "BebasNeue-Regular",
              "DMSerifDisplay-Italic", "Knewave-Regular", "LilitaOne-Regular", "Pacifico-Regular",
              "RacingSansOne-Regular", "AbrilFatface-Regular", "GreatVibes-Regular",
              "InstrumentSerif-Regular", "Italiana-Regular", "Michroma-Regular", "MrDafoe-Regular",
              "SixCaps", "TenorSans-Regular"})
            if (QFontDatabase::addApplicationFont(
                    QStringLiteral(":/fonts/%1.ttf").arg(QLatin1String(file))) < 0)
                qWarning("title font %s can't be loaded", file);
        return before;
    }();
    return family;
}
} // namespace

void registerFonts() { standIn(); }

QString familyFor(const QString &family)
{
    const QString &other = standIn();
    return QFontDatabase::hasFamily(family) ? family : other;
}

QPainterPath letters(const title::Style &style, bool oneLine)
{
    registerFonts();
    constexpr double kWidth = 4.0;
    const Block b =
        oneLine
            ? stack({style.text.simplified()}, style, 0.0, 0.0, [](const Line &) { return 1.0; })
            : stack(style.text.split(QLatin1Char('\n')), style, 0.12, 0.0,
                    [](const Line &l) { return std::min(kWidth / l.box.width(), 2.4); });
    QPainterPath all;
    all.setFillRule(Qt::WindingFill);
    for (const Laid &l : b.lines)
        all.addPath(l.path());
    return all;
}

QImage draw(const title::Style &style, int fontPx, double q)
{
    if (style.text.trimmed().isEmpty() || fontPx <= 0)
        return {};
    registerFonts();
    const Scene scene = sceneOf(style);
    if (!scene.paint || scene.w <= 0.0)
        return {};
    // Room for the shadow and the antialiased edge.
    constexpr double kRoom = 0.16;
    const int w = std::max(1, int(std::ceil((scene.w + 2.0 * kRoom) * fontPx)));
    const int h = std::max(1, int(std::ceil((scene.h + 2.0 * kRoom) * fontPx)));
    QImage img(w, h, QImage::Format_RGBA8888_Premultiplied);
    if (img.isNull())
        return {};
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.translate(w / 2.0, h / 2.0);
        p.scale(fontPx, fontPx);
        scene.paint(p, std::clamp(q, 0.0, 1.0));
    }
    if (scene.shadow <= 0.0)
        return img;
    QImage out = img;
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setOpacity(scene.shadow);
    p.drawImage(QPointF(0.0, 0.04 * fontPx), blurred(img, 0.12 * fontPx, Qt::black));
    p.setOpacity(1.0);
    p.drawImage(0, 0, img);
    return out;
}

} // namespace titledesign
