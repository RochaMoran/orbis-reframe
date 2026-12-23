#include "TemplatePreview.h"

#include "../core/ColorLut.h"
#include "../core/LookPresets.h"
#include "../core/PaneLayout.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace {

using Rgb = std::array<float, 3>;

Rgb mix(const Rgb &a, const Rgb &b, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

// The world seen along the unit direction (x, y, z), -Z ahead and +Y up, the
// camera `travelled` camera heights down the road.
Rgb world(float x, float y, float z, float travelled)
{
    constexpr float kPi = std::numbers::pi_v<float>;
    // The rider, behind the camera: a helmet with its visor over a jacket.
    const float azBack = std::atan2(x, z);
    const float elevation = std::asin(std::clamp(y, -1.0f, 1.0f));
    {
        const float hx = azBack / 0.26f, hy = (elevation + 0.12f) / 0.30f;
        if (hx * hx + hy * hy < 1.0f)
            return std::abs(hy - 0.1f) < 0.32f && std::abs(hx) < 0.75f ? Rgb{0.08f, 0.10f, 0.14f}
                                                                       : Rgb{0.93f, 0.36f, 0.12f};
        if (elevation < -0.38f && elevation > -1.15f &&
            std::abs(azBack) < 0.34f + 0.35f * (-0.38f - elevation))
            return std::abs(azBack) < 0.05f ? Rgb{0.85f, 0.85f, 0.88f} : Rgb{0.16f, 0.18f, 0.24f};
    }
    const Rgb haze{0.95f, 0.80f, 0.62f};
    if (y >= 0.0f) {
        const float az = std::atan2(x, -z);
        const float hills = 0.10f + 0.05f * std::sin(az * 3.0f + 0.6f) +
                            0.035f * std::sin(az * 7.0f) + 0.02f * std::sin(az * 13.0f + 2.0f);
        if (elevation < hills)
            return mix({0.36f, 0.42f, 0.55f}, {0.27f, 0.35f, 0.42f}, 1.0f - elevation / hills);
        // A low sun ahead and to the right.
        const float sun = x * 0.45f + y * 0.33f - z * 0.83f;
        const Rgb sky =
            mix(haze, {0.22f, 0.48f, 0.80f}, std::sqrt(elevation / (kPi / 2.0f)) * 1.3f);
        return sun > 0.992f ? Rgb{1.0f, 0.97f, 0.86f}
                            : mix(sky, {1.0f, 0.92f, 0.72f}, std::pow(std::max(sun, 0.0f), 24.0f));
    }
    // The ground, one camera height below.
    const float gx = x / -y, gz = z / -y;
    const float along = gz - travelled;
    const auto part = [](float v) { return v - std::floor(v); };
    Rgb c;
    if (std::abs(gx) < 2.0f) {
        const bool dash = std::abs(gx) < 0.09f && part(along / 4.0f) < 0.5f;
        const bool edge = std::abs(std::abs(gx) - 1.8f) < 0.07f;
        c = dash || edge ? Rgb{0.95f, 0.94f, 0.88f} : Rgb{0.27f, 0.28f, 0.31f};
    } else {
        c = part(along / 8.0f) < 0.5f ? Rgb{0.38f, 0.52f, 0.26f} : Rgb{0.33f, 0.47f, 0.23f};
    }
    return mix(c, haze, (std::hypot(gx, gz) - 6.0f) / 34.0f);
}

// `pose` drawn into `r` of `img`.
void drawView(QImage &img, const pane::Rect &r, const ReframePose &pose, float travelled,
              const color::Lut3D *lut)
{
    const view::Lens lens = view::lens(pose, r.aspect());
    const float h = view::halfHeight(lens.fovY, lens.distortion, lens.panini);
    const float cosR = std::cos(pose.roll), sinR = std::sin(pose.roll);
    const float cosP = std::cos(pose.pitch), sinP = std::sin(pose.pitch);
    const float cosY = std::cos(pose.yaw), sinY = std::sin(pose.yaw);
    constexpr int kSub = 2; // samples across a pixel
    for (int y = 0; y < r.h; ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(r.y + y)) + r.x;
        for (int x = 0; x < r.w; ++x) {
            Rgb sum{};
            for (int s = 0; s < kSub * kSub; ++s) {
                const float px = (float(x) + (float(s % kSub) + 0.5f) / kSub) / float(r.w);
                const float py = (float(y) + (float(s / kSub) + 0.5f) / kSub) / float(r.h);
                float v[3];
                if (!view::ndcToRay(px * 2.0f - 1.0f, py * 2.0f - 1.0f, h, float(r.aspect()),
                                    lens.distortion, v, lens.panini, lens.fisheye))
                    continue;
                // Roll about Z, pitch about X, yaw about Y, as every renderer.
                const float rx = v[0] * cosR - v[1] * sinR, ry = v[0] * sinR + v[1] * cosR;
                const float qy = ry * cosP - v[2] * sinP, qz = ry * sinP + v[2] * cosP;
                const Rgb c = world(rx * cosY + qz * sinY, qy, -rx * sinY + qz * cosY, travelled);
                for (int i = 0; i < 3; ++i)
                    sum[size_t(i)] += c[size_t(i)] / float(kSub * kSub);
            }
            float out[3] = {sum[0], sum[1], sum[2]};
            if (lut)
                lut->apply(sum.data(), out);
            const auto level = [](float f) { return std::clamp(int(f * 255.0f + 0.5f), 0, 255); };
            line[x] = qRgb(level(out[0]), level(out[1]), level(out[2]));
        }
    }
}

} // namespace

TemplatePreview::TemplatePreview(const templates::Move &move) { setMove(move, 1.0); }

TemplatePreview::TemplatePreview(const templates::Template &t)
    : m_inset(t.insetOpposite)
    , m_look(t.look)
    , m_title(t.titleText)
{
    if (const templates::Move *m = templates::findMove(t.move))
        setMove(*m, t.lengthFactor);
    if (t.speed > 1.0)
        m_roadSpeed *= t.speed / 2.0; // all of it would only flicker
}

void TemplatePreview::setMove(const templates::Move &move, double lengthFactor)
{
    m_lengthMs = std::llround(move.seconds() * lengthFactor * 1000.0);
    m_posterMs = std::llround(double(m_lengthMs) * move.posterAt);
    m_track.replaceSpan(0, m_lengthMs,
                        templates::keysFor(move, {0, m_lengthMs}, {}, ReframePose{}, 0));
}

QImage TemplatePreview::render(qint64 ms, const QSize &size, qreal dpr) const
{
    QImage img(size * dpr, QImage::Format_RGB32);
    const auto lut =
        m_look.isEmpty() ? nullptr : color::look::presetLut(m_look.toLatin1().constData());
    const float travelled = float(double(ms) / 1000.0 * m_roadSpeed);
    const ReframePose pose = m_track.isEmpty() ? ReframePose{} : m_track.sample(ms);
    pane::Split split;
    if (m_inset) {
        split.layout = pane::Layout::Inset;
        split.insetSize = 0.38f;
    }
    const std::vector<pane::Rect> rects = pane::rects(split, img.width(), img.height());
    for (size_t i = 0; i < rects.size(); ++i) {
        ReframePose p = pose;
        p.yaw += pane::fillYawOffset(split.layout, int(i));
        drawView(img, rects[i], p, travelled, lut.get());
    }

    // Onto a rounded tile, with the title.
    QImage tile(img.size(), QImage::Format_ARGB32_Premultiplied);
    tile.fill(Qt::transparent);
    QPainter p(&tile);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath corners;
    corners.addRoundedRect(QRectF(tile.rect()), 4 * dpr, 4 * dpr);
    p.setClipPath(corners);
    p.drawImage(0, 0, img);
    if (rects.size() > 1) {
        p.setPen(QPen(QColor(255, 255, 255, 200), dpr));
        p.drawRect(QRectF(rects[1].x, rects[1].y, rects[1].w, rects[1].h));
    }
    if (!m_title.isEmpty()) {
        QFont font = p.font();
        font.setBold(true);
        font.setPixelSize(int(size.height() * dpr * 0.19));
        p.setFont(font);
        const QRectF at(0, 0, tile.width(), tile.height() * 0.9);
        p.setPen(QColor(0, 0, 0, 170));
        p.drawText(at.translated(dpr, dpr), Qt::AlignCenter, m_title);
        p.setPen(Qt::white);
        p.drawText(at, Qt::AlignCenter, m_title);
    }
    p.end();
    tile.setDevicePixelRatio(dpr);
    return tile;
}
