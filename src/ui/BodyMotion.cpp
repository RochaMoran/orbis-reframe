#include "BodyMotion.h"

#include "../track/TrackGeometry.h"

#include <FlatVideoReader.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bodymotion {
namespace {

// Pictures this large are enough to tell where someone is.
constexpr int kLongSide = 96;
// How far apart in a flat video they are looked at.
constexpr qint64 kEveryMs = 200;
// Keyframes no farther apart than this on average are enough.
constexpr qint64 kKeysMs = 1300;
// A change this small is the camera's noise; one of kFull and up counts whole.
constexpr int kNoise = 9, kFull = 45;
// With more of the picture than this changing, it was the camera that moved.
constexpr double kAllOfIt = 0.45;

} // namespace

Grey shrunk(const uint8_t *rgba, int width, int height, int longSide)
{
    const int by = std::max(1, (std::max(width, height) + longSide - 1) / longSide);
    Grey out{width / by, height / by, {}};
    out.px.resize(size_t(out.width) * out.height);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            uint32_t sum = 0;
            for (int j = 0; j < by; ++j) {
                const uint8_t *p = rgba + (size_t(y * by + j) * width + size_t(x) * by) * 4;
                for (int i = 0; i < by; ++i, p += 4)
                    sum += 77u * p[0] + 151u * p[1] + 28u * p[2];
            }
            out.px[size_t(y) * out.width + x] = uint8_t(sum / (256u * uint32_t(by * by)));
        }
    return out;
}

void Watcher::look(qint64 atMs, const Grey &before, const Grey &after)
{
    if (before.width != after.width || before.height != after.height || after.px.empty())
        return;
    if (m_looks.empty()) {
        m_width = after.width;
        m_height = after.height;
    } else if (m_width != after.width || m_height != after.height) {
        return;
    }
    Look l{atMs, std::vector<uint8_t>(after.px.size())};
    size_t changed = 0;
    for (size_t i = 0; i < l.moved.size(); ++i) {
        const int d = std::abs(int(after.px[i]) - int(before.px[i]));
        l.moved[i] = uint8_t(std::clamp((d - kNoise) * 255 / (kFull - kNoise), 0, 255));
        changed += d > kNoise;
    }
    if (double(changed) > kAllOfIt * double(l.moved.size()))
        std::fill(l.moved.begin(), l.moved.end(), uint8_t(0));
    m_looks.push_back(std::move(l));
}

QList<montage::Source::Move> Watcher::moves() const
{
    QList<montage::Source::Move> out;
    if (m_looks.empty())
        return out;
    const int w = m_width, h = m_height;
    // How often something moves about each place: over a neighbourhood, as an
    // arm isn't at the same pixels every time.
    std::vector<double> often(size_t(w) * h, 0.0);
    for (const Look &l : m_looks)
        for (size_t i = 0; i < often.size(); ++i)
            often[i] += l.moved[i] > 0;
    const int reach = std::max(1, std::max(w, h) / 24);
    const auto smooth = [&](bool across) {
        std::vector<double> to(often.size());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double sum = 0.0;
                int n = 0;
                for (int k = -reach; k <= reach; ++k) {
                    int i = across ? x + k : x, j = across ? y : y + k;
                    if (m_sphere)
                        i = (i + w) % w;
                    if (i < 0 || i >= w || j < 0 || j >= h)
                        continue;
                    sum += often[size_t(j) * w + i];
                    ++n;
                }
                to[size_t(y) * w + x] = sum / n;
            }
        often = std::move(to);
    };
    smooth(true);
    smooth(false);
    if (m_sphere)
        // Near the poles a pixel covers less.
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                often[size_t(y) * w + x] *= std::cos((0.5 - (y + 0.5) / h) * std::numbers::pi);
    const double most = *std::max_element(often.begin(), often.end());
    if (most <= 0.0)
        return out;
    std::vector<double> strengths;
    for (const Look &l : m_looks) {
        double sum = 0.0, sx = 0.0, sy = 0.0, cx = 0.0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(y) * w + x;
                if (!l.moved[i])
                    continue;
                const double part = often[i] / most;
                const double v = l.moved[i] * part * part;
                sum += v;
                sy += v * (y + 0.5) / h;
                const double at = (x + 0.5) / w;
                if (m_sphere) {
                    sx += v * std::sin(at * 2.0 * std::numbers::pi);
                    cx += v * std::cos(at * 2.0 * std::numbers::pi);
                } else {
                    sx += v * at;
                }
            }
        montage::Source::Move m;
        m.atMs = l.atMs;
        m.strength = sum;
        if (sum > 0.0) {
            m.y = sy / sum;
            m.x =
                m_sphere
                    ? std::remainder(std::atan2(sx, cx) / (2.0 * std::numbers::pi) - 0.5, 1.0) + 0.5
                    : sx / sum;
        }
        out.push_back(m);
        strengths.push_back(sum);
    }
    // Against how much it is when there is much of it.
    const auto high = strengths.begin() + std::ptrdiff_t(strengths.size() * 4 / 5);
    std::nth_element(strengths.begin(), high, strengths.end());
    const double full = std::max(*high, 1.0);
    for (montage::Source::Move &m : out)
        m.strength = std::min(m.strength / full, 2.0);
    return out;
}

std::pair<double, double> viewOf(double x, double y, const float stab[9])
{
    const double lon = (x - 0.5) * 2.0 * std::numbers::pi, lat = (0.5 - y) * std::numbers::pi;
    const double d[3] = {std::cos(lat) * std::sin(lon), std::sin(lat),
                         -std::cos(lat) * std::cos(lon)};
    double q[3];
    for (int i = 0; i < 3; ++i)
        q[i] = stab[i] * d[0] + stab[3 + i] * d[1] + stab[6 + i] * d[2];
    double yaw = 0.0, pitch = 0.0;
    track::yawPitchFromDir({q[0], q[1], q[2]}, yaw, pitch);
    return {yaw * 180.0 / std::numbers::pi, pitch * 180.0 / std::numbers::pi};
}

QList<montage::Source::Move> watch(const QString &path, const std::function<bool(double)> &progress)
{
    exportpipe::FlatVideoReader reader;
    std::string err;
    if (!reader.open(path.toStdString(), err))
        return {};
    const auto info = reader.info();
    const double scale = std::min(1.0, double(kLongSide) / std::max(info.width, info.height));
    const int w = std::max(2, int(std::lround(info.width * scale)));
    const int h = std::max(2, int(std::lround(info.height * scale)));
    reader.setOutputSize(w, h);
    Watcher watcher(false);
    // The keyframes do where there is about one a second, and take a fraction
    // of the time; else every frame is decoded.
    reader.setKeyframesOnly(true);
    std::vector<std::pair<qint64, Grey>> keys;
    exportpipe::VideoFrame frame;
    while (reader.readNext(frame)) {
        if (!progress(std::min(1.0, double(frame.ptsMs) / double(info.durationMs))))
            return {};
        keys.emplace_back(frame.ptsMs,
                          shrunk(frame.rgba.data(), frame.width, frame.height, kLongSide));
    }
    if (qint64(keys.size()) * kKeysMs >= info.durationMs) {
        for (size_t i = 1; i < keys.size(); ++i)
            watcher.look((keys[i - 1].first + keys[i].first) / 2, keys[i - 1].second,
                         keys[i].second);
        return watcher.moves();
    }
    keys.clear();
    reader.setKeyframesOnly(false);
    if (!reader.seek(0))
        return {};
    Grey before;
    for (qint64 at = 0; at < info.durationMs; at += kEveryMs) {
        if (!progress(double(at) / double(info.durationMs)))
            return {};
        const exportpipe::VideoFrame *f = reader.frameAtUs(at * 1000);
        if (!f)
            break;
        Grey now = shrunk(f->rgba.data(), f->width, f->height, kLongSide);
        if (!before.px.empty())
            watcher.look(at, before, now);
        before = std::move(now);
    }
    return watcher.moves();
}

} // namespace bodymotion
