#include "TitleDesign.h"

#include <QCoreApplication>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QGlyphRun>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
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

QString tr(const char *text) { return QCoreApplication::translate("TitleDesign", text); }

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
    add(Design::Editorial, tr("Editorial"),
        tr("A magazine's italic serifs between thin rules, coming up quietly."), "DM Serif Display",
        0xffffff, 0xf0cf94);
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
        style.italic = d == Design::Editorial;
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
        for (const char *file : {"Anton-Regular", "ArchivoBlack-Regular", "Bangers-Regular",
                                 "BebasNeue-Regular", "DMSerifDisplay-Italic", "Knewave-Regular",
                                 "LilitaOne-Regular", "Pacifico-Regular", "RacingSansOne-Regular"})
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
