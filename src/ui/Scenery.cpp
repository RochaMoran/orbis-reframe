#include "Scenery.h"

#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <numbers>

namespace scenery {
namespace {

constexpr double kTurn = 2.0 * std::numbers::pi;

// Numbers that look random and are the same on every run.
double noise(int a, int b)
{
    uint32_t h = uint32_t(a) * 374761393u + uint32_t(b) * 668265263u + 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return double((h ^ (h >> 16)) & 0xffffff) / 16777215.0;
}

QColor faded(QColor c, double alpha)
{
    c.setAlphaF(float(std::clamp(alpha, 0.0, 1.0)));
    return c;
}

// A round picture drawn once and then stamped at every size: `core` of its
// radius is solid.
QImage disc(int px, const QColor &c, double core)
{
    QImage img(px, px, QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    QRadialGradient g(px / 2.0, px / 2.0, px / 2.0);
    g.setColorAt(0.0, c);
    g.setColorAt(core, c);
    g.setColorAt(1.0, faded(c, 0.0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(0, 0, px, px);
    return img;
}

void stamp(QPainter &p, const QImage &img, double x, double y, double r, double alpha)
{
    p.setOpacity(std::clamp(alpha, 0.0, 1.0));
    p.drawImage(QRectF(x - r, y - r, 2.0 * r, 2.0 * r), img);
}

// Many small flakes far off and a few large soft ones close by, each falling
// at its own pace and swaying.
void snow(QPainter &p, int w, int h, double sec)
{
    const QImage flake = disc(64, Qt::white, 0.35), soft = disc(64, Qt::white, 0.0);
    const int count = std::clamp(int(150.0 * w / h), 60, 280);
    for (int i = 0; i < count; ++i) {
        // Mostly far ones.
        const double near = std::pow(noise(i, 1), 3.0);
        const double r = (0.0018 + 0.0115 * near) * h;
        const double speed = 0.07 + 0.22 * near + 0.04 * noise(i, 2);
        const double fallen = speed * sec + noise(i, 3) * 1.1;
        const int time = int(fallen / 1.1); // how often it has been down
        const double y = (fallen - 1.1 * time - 0.05) * h;
        const double sway =
            (0.010 + 0.016 * near) * h * std::sin(kTurn * (sec * (0.12 + 0.2 * noise(i, 4))) + i);
        const double x = noise(i, 5 + time) * (w + 4.0 * r) - 2.0 * r + sway;
        stamp(p, near > 0.45 ? soft : flake, x, y, r * (near > 0.45 ? 1.7 : 1.0),
              0.6 + 0.35 * noise(i, 6));
    }
}

// A wire in even swags along the top with a bulb every so often: every other
// one lights up on each beat and dims until the next but one.
void garland(QPainter &p, const title::Cover &cover, int w, int h, double sec)
{
    const double unit = std::min(w, h);
    const int swags = std::max(2, int(std::lround(double(w) / (0.36 * h > w ? 0.5 * w : 0.5 * h))));
    const double each = double(w) / swags, deep = 0.075 * unit, top = 0.012 * h;
    const auto wire = [&](double x) {
        const double u = std::fmod(x / each, 1.0) * 2.0 - 1.0;
        return top + deep * (1.0 - u * u);
    };
    QPainterPath line(QPointF(0.0, top));
    for (double x = 0.0; x <= w + 2.0; x += std::max(1.0, w / 240.0))
        line.lineTo(x, wire(std::min(x, w - 0.01)));
    p.strokePath(
        line, QPen(QColor(16, 40, 26), 0.007 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const double beats = sec * 1000.0 / cover.beatMs;
    const int beat = int(beats);
    const int perSwag = std::max(4, int(std::lround(each / (0.085 * unit))));
    for (int i = 0; i < swags * perSwag; ++i) {
        const double x = (i + 0.5) * each / perSwag;
        const int since = (i + beat) % 2; // beats since it lit up
        const double lit = 0.25 + 0.75 * std::exp(-1.1 * (beats - beat + since));
        bulb(p, {x, wire(x)}, 0.052 * unit, bulbColour(i), lit);
    }
}

// City lights out of focus: large faint discs with a brighter rim, drifting.
void bokeh(QPainter &p, const title::Cover &cover, int w, int h, double sec)
{
    constexpr std::array<uint32_t, 5> kColours{0xffb347, 0xff7a3c, 0xffe0a3, 0xff4d6d, 0x59c8ff};
    std::array<QImage, kColours.size()> discs;
    for (std::size_t k = 0; k < discs.size(); ++k) {
        const QColor c = QColor::fromRgb(kColours[k]);
        discs[k] = QImage(192, 192, QImage::Format_RGBA8888_Premultiplied);
        discs[k].fill(Qt::transparent);
        QPainter d(&discs[k]);
        d.setRenderHint(QPainter::Antialiasing);
        QRadialGradient g(96.0, 96.0, 94.0);
        g.setColorAt(0.0, faded(c, 0.45));
        g.setColorAt(0.8, faded(c, 0.6));
        g.setColorAt(0.93, faded(c.lighter(125), 1.0));
        g.setColorAt(1.0, faded(c, 0.0));
        d.setPen(Qt::NoPen);
        d.setBrush(g);
        d.drawEllipse(2, 2, 188, 188);
    }
    const double unit = std::min(w, h);
    const double beats = sec * 1000.0 / cover.beatMs;
    constexpr int kCount = 34;
    for (int i = 0; i < kCount; ++i) {
        const double r = (0.025 + 0.075 * noise(i, 1)) * unit;
        const double x = noise(i, 2) * w + 0.03 * unit * std::sin(kTurn * 0.05 * sec + i);
        // Most of them toward the top and the foot, the middle left clear.
        const double u = noise(i, 3) * 2.0 - 1.0;
        const double y = h * (0.5 + 0.55 * std::copysign(std::pow(std::abs(u), 0.45), u)) -
                         0.05 * unit * std::sin(kTurn * 0.04 * sec + 2.0 * i);
        const double twinkle = 0.75 + 0.25 * std::cos(kTurn * (beats / 4.0 + noise(i, 5)));
        stamp(p, discs[std::size_t(noise(i, 6) * 4.999)], x, y, r,
              (0.28 + 0.34 * noise(i, 7)) * twinkle);
    }
}

} // namespace

QColor bulbColour(int i)
{
    constexpr uint32_t kColours[] = {0xff3b30, 0xffc21a, 0x2fd36b, 0x2f9bff, 0xff5fb0};
    return QColor::fromRgb(kColours[std::size_t(i) % std::size(kColours)]);
}

void bulb(QPainter &p, const QPointF &top, double size, const QColor &c, double lit)
{
    p.save();
    p.translate(top);
    p.scale(size, size);
    p.setPen(Qt::NoPen);
    const QPointF middle(0.0, 0.62);
    QRadialGradient glow(middle, 1.5);
    glow.setColorAt(0.0, faded(c, 0.75 * lit));
    glow.setColorAt(0.35, faded(c, 0.35 * lit));
    glow.setColorAt(1.0, faded(c, 0.0));
    p.setBrush(glow);
    p.drawEllipse(middle, 1.5, 1.5);
    p.setBrush(QColor(22, 52, 34));
    p.drawRoundedRect(QRectF(-0.13, 0.0, 0.26, 0.28), 0.05, 0.05);
    QPainterPath body(QPointF(0.0, 1.05));
    body.cubicTo(-0.42, 0.78, -0.32, 0.24, 0.0, 0.24);
    body.cubicTo(0.32, 0.24, 0.42, 0.78, 0.0, 1.05);
    const auto mix = [&](const QColor &to, double k) {
        return QColor::fromRgbF(float(c.redF() + (to.redF() - c.redF()) * k),
                                float(c.greenF() + (to.greenF() - c.greenF()) * k),
                                float(c.blueF() + (to.blueF() - c.blueF()) * k));
    };
    QRadialGradient glass(QPointF(-0.04, 0.55), 0.5);
    glass.setColorAt(0.0, lit > 0.5 ? mix(Qt::white, 1.5 * (lit - 0.5)) : mix(Qt::black, 0.2));
    glass.setColorAt(1.0, mix(Qt::black, 0.45 * (1.0 - lit)));
    p.setBrush(glass);
    p.drawPath(body);
    p.restore();
}

QImage draw(const title::Cover &cover, int width, int height, double sec)
{
    using Kind = title::Cover::Kind;
    QImage img(width, height, QImage::Format_RGBA8888_Premultiplied);
    if (img.isNull())
        return img;
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    if (cover.kind == Kind::Snow)
        snow(p, width, height, sec);
    else if (cover.kind == Kind::Garland)
        garland(p, cover, width, height, sec);
    else if (cover.kind == Kind::Bokeh)
        bokeh(p, cover, width, height, sec);
    return img;
}

} // namespace scenery
