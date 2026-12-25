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

// Paper in bright colours: thrown up from both sides of the foot at the start,
// and after that a steady rain of it, every piece tumbling.
void confetti(QPainter &p, int w, int h, double sec)
{
    constexpr uint32_t kColours[] = {0xff3b5c, 0xffc21a, 0x2fd36b, 0x2f9bff, 0xb35cff, 0xff8a1e};
    const double unit = std::min(w, h);
    p.setPen(Qt::NoPen);
    const auto piece = [&](int i, double x, double y, double big, double alpha) {
        const QColor c = QColor::fromRgb(kColours[i % std::size(kColours)]);
        // Turning over: its height comes and goes, its back is darker.
        const double turn = std::cos(kTurn * (sec * (0.7 + 1.3 * noise(i, 11)) + noise(i, 12)));
        p.save();
        p.setOpacity(std::clamp(alpha, 0.0, 1.0));
        p.translate(x, y);
        p.rotate(360.0 * (noise(i, 13) + sec * (noise(i, 14) - 0.5) * 0.9));
        p.setBrush(turn < 0.0 ? c.darker(135) : c);
        const double tall = big * std::max(0.12, std::abs(turn));
        if (i % 4 == 0)
            p.drawEllipse(QRectF(-big * 0.42, -tall * 0.42, big * 0.84, tall * 0.84));
        else
            p.drawRect(QRectF(-big * 0.34, -tall * 0.55, big * 0.68, tall * 1.1));
        p.restore();
    };
    constexpr int kThrown = 110;
    for (int i = 0; i < kThrown; ++i) {
        const double t = sec - 0.25 * noise(i, 1);
        if (t <= 0.0 || t > 4.5)
            continue;
        const double side = i % 2 ? 1.0 : -1.0;
        // Fast off, held back by the air, then sinking.
        const double push = 1.0 - std::exp(-2.6 * t);
        const double x = w * (0.5 + side * 0.52) - side * push * (0.12 + 0.75 * noise(i, 2)) * w +
                         0.02 * w * std::sin(3.0 * t + i);
        const double y = h * 1.04 - push * (0.45 + 0.75 * noise(i, 3)) * h + 0.055 * t * t * h;
        piece(i, x, y, (0.018 + 0.020 * noise(i, 4)) * unit, (4.5 - t) / 0.8);
    }
    const int count = std::clamp(int(90.0 * w / h), 55, 160);
    for (int i = 0; i < count; ++i) {
        const double near = noise(i, 21) * noise(i, 22);
        const double fallen = (0.10 + 0.14 * near) * sec + noise(i, 23) * 1.15;
        const int time = int(fallen / 1.15);
        const double y = (fallen - 1.15 * time - 0.08) * h;
        const double x = noise(i, 24 + time) * w +
                         0.03 * unit * std::sin(kTurn * sec * (0.2 + 0.25 * noise(i, 25)) + i);
        piece(i + 500, x, y, (0.013 + 0.026 * near) * unit, std::min(1.0, sec / 1.5));
    }
}

// What an old projector adds: the gate's rounded corners, a frame that is
// never quite still, dust and hairs for a frame, scratches that wander, and
// light leaking in from a side now and then.
void film(QPainter &p, int w, int h, double sec)
{
    const double unit = std::min(w, h);
    const int frame = int(sec * 12.0); // a new speck as often as this
    // The leaks: one every few seconds, from one side or the other.
    constexpr double kLeakSec = 5.0;
    const int leak = int(sec / kLeakSec);
    const double in = sec / kLeakSec - leak;
    const double lit = std::pow(std::sin(std::numbers::pi * in), 2.0) *
                       (0.25 + 0.3 * noise(leak, 61)) * (0.92 + 0.08 * noise(frame, 62));
    const bool right = noise(leak, 63) > 0.5;
    const double cy = h * (0.15 + 0.7 * noise(leak, 64)), far = 0.75 * w;
    QRadialGradient g(QPointF(right ? w * 1.05 : -0.05 * w, cy), far);
    g.setColorAt(0.0, faded(QColor(255, 176, 74), lit * 1.5));
    g.setColorAt(0.45, faded(QColor(255, 92, 40), lit * 0.6));
    g.setColorAt(1.0, faded(QColor(255, 60, 40), 0.0));
    p.fillRect(QRectF(right ? w - 0.72 * w : 0.0, 0.0, 0.72 * w, h), g);
    // Scratches, down the whole frame.
    for (int k = 0; k < 2; ++k) {
        const int run = int(sec / 1.7 + 0.5 * k);
        if (noise(run, 71 + k) < 0.45)
            continue;
        const double x =
            w * (0.1 + 0.8 * noise(run, 73 + k)) + 0.004 * unit * (noise(frame, 75 + k) - 0.5);
        p.setPen(QPen(faded(k ? Qt::black : QColor(255, 246, 224), 0.25 + 0.3 * noise(frame, 77)),
                      std::max(0.8, 0.0016 * unit)));
        p.drawLine(QPointF(x, 0.0), QPointF(x + 0.004 * unit, h));
    }
    // Dust and hairs.
    const int specks = 5 + int(9.0 * noise(frame, 81));
    for (int i = 0; i < specks; ++i) {
        const QPointF at(w * noise(frame * 31 + i, 82), h * noise(frame * 31 + i, 83));
        const double big = (0.0015 + 0.006 * std::pow(noise(frame * 31 + i, 84), 3.0)) * unit;
        const QColor c = i % 3 ? QColor(16, 12, 8) : QColor(255, 246, 226);
        if (i == 0 && noise(frame, 85) > 0.6) {
            QPainterPath hair(at);
            hair.quadTo(at + QPointF(0.03, -0.02) * unit, at + QPointF(0.045, 0.025) * unit);
            p.strokePath(hair, QPen(faded(c, 0.7), std::max(0.8, 0.0016 * unit)));
            continue;
        }
        p.setPen(Qt::NoPen);
        p.setBrush(faded(c, 0.75));
        p.drawEllipse(at, big, big * (0.6 + 0.8 * noise(frame * 31 + i, 86)));
    }
    // The gate, over it all, darker toward it.
    const double jump = 0.0022 * unit * (noise(frame, 91) - 0.5) * 2.0;
    const double edge = 0.028 * unit;
    const QRectF gate = QRectF(0.0, 0.0, w, h).adjusted(edge, edge + jump, -edge, -edge + jump);
    QPainterPath out;
    out.addRect(QRectF(0.0, 0.0, w, h));
    QPainterPath open;
    open.addRoundedRect(gate, 0.075 * unit, 0.075 * unit);
    for (int k = 6; k >= 1; --k)
        p.strokePath(open, QPen(QColor(10, 6, 2, 13), 0.03 * unit * k));
    p.fillPath(out.subtracted(open), QColor(8, 6, 4));
}

// Under water: a burst as somebody goes in, then a few in chains, wobbling up,
// the larger ones faster.
void bubbles(QPainter &p, int w, int h, double sec)
{
    const double unit = std::min(w, h);
    static const QImage bubble = [] {
        constexpr int kPx = 96;
        QImage img(kPx, kPx, QImage::Format_RGBA8888_Premultiplied);
        img.fill(Qt::transparent);
        QPainter q(&img);
        q.setRenderHint(QPainter::Antialiasing);
        q.setPen(Qt::NoPen);
        const QPointF middle(kPx / 2.0, kPx / 2.0);
        QRadialGradient g(middle, kPx / 2.0);
        const QColor rim(226, 250, 255);
        g.setColorAt(0.0, faded(rim, 0.05));
        g.setColorAt(0.68, faded(rim, 0.14));
        g.setColorAt(0.88, faded(rim, 0.85));
        g.setColorAt(1.0, faded(rim, 0.0));
        q.setBrush(g);
        q.drawEllipse(middle, kPx / 2.0, kPx / 2.0);
        const QPointF shine(kPx * 0.33, kPx * 0.3);
        QRadialGradient s(shine, kPx * 0.15);
        s.setColorAt(0.0, faded(Qt::white, 0.95));
        s.setColorAt(1.0, faded(Qt::white, 0.0));
        q.setBrush(s);
        q.drawEllipse(shine, kPx * 0.15, kPx * 0.15);
        return img;
    }();
    // The burst: up from the foot, gone in three seconds.
    if (sec < 3.0)
        for (int i = 0; i < 110; ++i) {
            const double t = sec - 0.5 * noise(i, 1);
            if (t <= 0.0)
                continue;
            const double big = std::pow(noise(i, 2), 3.0);
            const double y = h * (1.1 - (0.45 + 0.5 * noise(i, 3) + 0.4 * big) * t);
            const double x = w * noise(i, 4) + 0.02 * unit * std::sin(kTurn * (t + noise(i, 5)));
            stamp(p, bubble, x, y, (0.006 + 0.045 * big) * unit, 0.9 * (3.0 - sec));
        }
    // The chains: some spots at the foot let out one after the other.
    const int chains = std::clamp(int(9.0 * w / h), 6, 16);
    constexpr int kEach = 7;
    for (int c = 0; c < chains; ++c)
        for (int k = 0; k < kEach; ++k) {
            const int i = c * kEach + k;
            const double big = std::pow(noise(i, 11), 2.5);
            const double pace = 0.16 + 0.05 * noise(c, 12) + 0.08 * big;
            const double risen = pace * sec + noise(c, 13) + 0.09 * k;
            const double y = 1.12 - 1.24 * (risen - std::floor(risen));
            const double x = noise(c, 14 + int(risen)) * w + 0.03 * unit * (noise(i, 15) - 0.5) +
                             0.014 * unit * std::sin(kTurn * (0.8 * sec + noise(i, 16)));
            stamp(p, bubble, x, y * h, (0.005 + 0.026 * big) * unit, 0.8);
        }
    p.setOpacity(1.0);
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
    else if (cover.kind == Kind::Confetti)
        confetti(p, width, height, sec);
    else if (cover.kind == Kind::Film)
        film(p, width, height, sec);
    else if (cover.kind == Kind::Bubbles)
        bubbles(p, width, height, sec);
    return img;
}

} // namespace scenery
