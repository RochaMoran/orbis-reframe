#include "SwimSpots.h"

#include "BodyMotion.h"
#include "../export/FlatVideoReader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <tuple>

namespace swimspots {
namespace {

using Swim = montage::Source::Swim;
constexpr int kPixels = kWidth * kHeight;
constexpr double kPi = std::numbers::pi;
constexpr double kDeg = kPi / 180.0;

// With this much of what both lenses see water, the camera is in it...
constexpr double kUnder = 0.5;
// ... or this much, and hardly anything with the colours of the land.
constexpr double kMostlyUnder = 0.33;
constexpr double kLandUnder = 0.10;
constexpr qint64 kSurfacedMs = 3000; // above for this long: the next is a new plunge
// How much of the picture changes from one to the next with the camera held.
constexpr double kStandsStill = 0.015;
// Shares of the sphere: a pool worth looking at, somebody at the edge of it
// about to jump, the foam where they land.
constexpr double kPool = 0.05;
constexpr double kJumper = 0.012;
constexpr double kFoam = 0.0022;
constexpr double kLeastJump = 0.55;
constexpr double kLeastStroke = 0.12;
constexpr double kHeldStroke = 0.55; // swimming with the camera in the hand
constexpr qint64 kStrokeMs = 3000;
// The camera is set going and stopped by hand.
constexpr qint64 kHandledMs = 5000;
constexpr int kMostJumps = 6, kMostUnder = 10, kMostStrokes = 16;

// The geometry of the pictures: how much of the sphere each pixel stands for
// (all of them: 1), and its direction.
struct Map {
    std::array<double, kPixels> area{};
    std::array<double, kPixels> lat{};
    std::array<std::array<double, 3>, kPixels> dir{};
    std::array<bool, kPixels> front{};

    explicit Map(bool sphere)
    {
        double all = 0.0;
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x) {
                const int i = y * kWidth + x;
                const double lon = ((x + 0.5) / kWidth - 0.5) * 2.0 * kPi;
                lat[i] = (0.5 - (y + 0.5) / kHeight) * kPi;
                dir[i] = {std::cos(lat[i]) * std::sin(lon), std::sin(lat[i]),
                          std::cos(lat[i]) * std::cos(lon)};
                front[i] = sphere ? dir[i][2] >= 0.0 : x % 2 == 0;
                area[i] = sphere ? std::cos(lat[i]) : 1.0;
                all += area[i];
            }
        for (double &a : area)
            a /= all;
    }
};

struct Pixel {
    int r, g, b;
    int light() const { return (3 * r + 6 * g + b) / 10; }
    // A pool's water. (A sky has more red in it for its green.)
    bool water() const { return g - r > 0.33 * b && b > 70 && g > 0.62 * b; }
    // Skin, wood, earth; plants.
    bool land() const { return (r > g + 8 && g >= b - 5) || g > b + 10; }
};
Pixel at(const std::vector<uint8_t> &frame, int i)
{
    return {frame[size_t(i) * 3], frame[size_t(i) * 3 + 1], frame[size_t(i) * 3 + 2]};
}

template <class T> T median(std::vector<T> v)
{
    if (v.empty())
        return T{};
    const auto mid = v.begin() + std::ptrdiff_t(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

// The mean of each value and those within `reach` of it.
std::vector<double> smoothed(const std::vector<double> &v, int reach)
{
    std::vector<double> sums(v.size() + 1, 0.0), out(v.size());
    for (size_t i = 0; i < v.size(); ++i)
        sums[i + 1] = sums[i] + v[i];
    for (int i = 0; i < int(v.size()); ++i) {
        const int a = std::max(0, i - reach), b = std::min(int(v.size()), i + reach + 1);
        out[size_t(i)] = (sums[size_t(b)] - sums[size_t(a)]) / (b - a);
    }
    return out;
}

// Whoever is in or at the water near a camera held in the hand: dark or of a
// skin's colour, with water about.
std::optional<Swim::Spot> body(const std::vector<uint8_t> &frame, const Map &map, bool under)
{
    constexpr double kReachDeg = 28.0;
    constexpr double kLeast = 0.03;
    std::array<double, kPixels> like{}, wet{};
    for (int i = 0; i < kPixels; ++i) {
        const Pixel p = at(frame, i);
        const bool water = p.g - p.r > 0.28 * p.b;
        wet[i] = water ? map.area[i] : 0.0;
        if (p.g > p.b && p.g >= p.r)
            continue; // leaves
        const double dark = water ? 0.0
                                  : std::clamp((150 - p.light()) / 90.0, 0.0, 1.0) *
                                        std::clamp((95 - (p.b - p.r)) / 50.0, 0.0, 1.0);
        const bool skin = p.r > p.b && p.r > p.g + 6 && p.light() < 190 && p.light() > 30;
        double v = std::max(0.6 * dark, skin ? 1.0 : 0.0) * map.area[i];
        // The hand that holds it is at the foot; what stands on the land shows
        // above the horizon.
        if (map.lat[i] < -62.0 * kDeg)
            v *= 0.25;
        else if (map.lat[i] > -4.0 * kDeg)
            v *= under ? 0.8 : 0.15;
        like[i] = v;
    }
    const double reach = std::cos(kReachDeg * kDeg);
    std::optional<Swim::Spot> best;
    double most = kLeast;
    for (int y = 2; y < kHeight; y += 4)
        for (int x = 2; x < kWidth; x += 4) {
            const auto &c = map.dir[y * kWidth + x];
            double sum = 0.0, water = 0.0, all = 0.0;
            for (int i = 0; i < kPixels; ++i) {
                const auto &d = map.dir[i];
                const double w = (c[0] * d[0] + c[1] * d[1] + c[2] * d[2] - reach) / (1.0 - reach);
                if (w <= 0.0)
                    continue;
                sum += w * like[i];
                water += w * wet[i];
                all += w * map.area[i];
            }
            const double about = std::min(1.0, water / all / 0.45);
            const double score = sum / all * about * about;
            if (score > most) {
                most = score;
                best = Swim::Spot{0, (x + 0.5) / kWidth, (y + 0.5) / kHeight};
            }
        }
    return best;
}

// What one picture after the other shows.
struct Track {
    std::vector<double> water, both, land, moved;
    std::vector<bool> still, under;
    // With the camera standing still, shares of the picture: people in the
    // water, whatever is new outside it, foam, the pool.
    std::vector<double> people, outside, foam, pool;
    std::vector<std::optional<Swim::Spot>> where;
};

} // namespace

std::vector<uint8_t> shrunk(const uint8_t *rgba, int width, int height)
{
    std::vector<uint8_t> out(size_t(kPixels) * 3);
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) {
            const int x0 = x * width / kWidth, x1 = std::max(x0 + 1, (x + 1) * width / kWidth);
            const int y0 = y * height / kHeight, y1 = std::max(y0 + 1, (y + 1) * height / kHeight);
            int sum[3] = {};
            for (int v = y0; v < y1; ++v)
                for (int u = x0; u < x1; ++u)
                    for (int c = 0; c < 3; ++c)
                        sum[c] += rgba[(size_t(v) * width + u) * 4 + c];
            for (int c = 0; c < 3; ++c)
                out[size_t(y * kWidth + x) * 3 + c] = uint8_t(sum[c] / ((x1 - x0) * (y1 - y0)));
        }
    return out;
}

Reel read(const QString &path, const std::function<bool(double)> &progress)
{
    Reel out;
    out.sphere = false;
    exportpipe::FlatVideoReader reader;
    std::string err;
    if (!reader.open(path.toStdString(), err))
        return out;
    const qint64 lengthMs = reader.info().durationMs;
    reader.setOutputSize(kWidth * 2, kHeight * 2);
    for (qint64 ms = 0; ms < lengthMs; ms += out.everyMs) {
        if (ms % 2000 == 0 && !progress(double(ms) / double(lengthMs)))
            return {};
        const exportpipe::VideoFrame *f = reader.frameAtUs(ms * 1000);
        if (!f)
            break;
        out.frames.push_back(shrunk(f->rgba.data(), f->width, f->height));
    }
    return out;
}

QList<Swim> find(const Reel &reel)
{
    const int n = int(reel.frames.size());
    if (n < 4)
        return {};
    static const Map kSphere(true), kFlat(false);
    const Map &map = reel.sphere ? kSphere : kFlat;
    // So many pictures in this long.
    const auto in = [&](qint64 ms) { return std::max(1, int(ms / reel.everyMs)); };

    Track t;
    for (int i = 0; i < n; ++i) {
        double front = 0.0, back = 0.0, land = 0.0, moved = 0.0;
        for (int k = 0; k < kPixels; ++k) {
            const Pixel p = at(reel.frames[size_t(i)], k);
            if (p.water())
                (map.front[k] ? front : back) += map.area[k];
            land += p.land() ? map.area[k] : 0.0;
            if (i > 0 && std::abs(p.light() - at(reel.frames[size_t(i) - 1], k).light()) > 28)
                moved += map.area[k];
        }
        t.water.push_back(front + back);
        t.both.push_back(2.0 * std::min(front, back));
        t.land.push_back(land);
        t.moved.push_back(moved);
        t.under.push_back(t.both.back() > kUnder || (t.both.back() > kMostlyUnder &&
                                                     land < kLandUnder && front + back > 0.5));
    }
    const int around = in(3000);
    for (int i = 0; i < n; ++i)
        t.still.push_back(median(std::vector<double>(
                              t.moved.begin() + std::max(0, i - around),
                              t.moved.begin() + std::min(n, i + around + 1))) < kStandsStill);

    t.people = t.outside = t.foam = t.pool = std::vector<double>(size_t(n), 0.0);
    t.where.resize(size_t(n));
    const int stretch = in(40000), step = in(1500);
    for (int from = 0; from < n; from += stretch) {
        // How it looks with nobody there: what each pixel mostly is.
        std::vector<int> looks;
        for (int i = std::max(0, from - stretch / 2); i < std::min(n, from + stretch + stretch / 2);
             i += step)
            if (t.still[size_t(i)])
                looks.push_back(i);
        if (looks.size() < 6)
            continue;
        std::vector<Pixel> empty(kPixels);
        for (int k = 0; k < kPixels; ++k) {
            std::array<std::vector<int>, 3> v;
            for (int i : looks) {
                const Pixel p = at(reel.frames[size_t(i)], k);
                v[0].push_back(p.r);
                v[1].push_back(p.g);
                v[2].push_back(p.b);
            }
            empty[size_t(k)] = {median(v[0]), median(v[1]), median(v[2])};
        }
        for (int i = from; i < std::min(n, from + stretch); ++i) {
            if (!t.still[size_t(i)])
                continue;
            double sum = 0.0, east = 0.0, north = 0.0, up = 0.0;
            for (int k = 0; k < kPixels; ++k) {
                const Pixel p = at(reel.frames[size_t(i)], k), &was = empty[size_t(k)];
                const double area = map.area[k];
                const bool changed = std::max({std::abs(p.r - was.r), std::abs(p.g - was.g),
                                               std::abs(p.b - was.b)}) > 45;
                if (!was.water() || (reel.sphere && map.lat[k] > 0.1)) {
                    // (Not the camera's own foot.)
                    if (changed && map.lat[k] > -1.0)
                        t.outside[size_t(i)] += area;
                    continue;
                }
                t.pool[size_t(i)] += area;
                const bool brighter = p.light() > was.light() + 15;
                const bool person = changed && !brighter && p.g - p.r <= 0.28 * p.b;
                const bool white = brighter && p.r - was.r > 45;
                if (person)
                    t.people[size_t(i)] += area;
                if (white)
                    t.foam[size_t(i)] += area;
                if (person || white) {
                    const double x = (k % kWidth + 0.5) / kWidth, y = (k / kWidth + 0.5) / kHeight;
                    sum += area;
                    up += area * y;
                    if (reel.sphere) {
                        east += area * std::sin(x * 2.0 * kPi);
                        north += area * std::cos(x * 2.0 * kPi);
                    } else {
                        east += area * x;
                    }
                }
            }
            if (sum > 0.0008) {
                const double turn = std::atan2(east, north) / (2.0 * kPi);
                t.where[size_t(i)] = Swim::Spot{
                    0, reel.sphere ? (turn < 0.0 ? turn + 1.0 : turn) : east / sum, up / sum};
            }
        }
    }

    const auto msOf = [&](int i) { return qint64(i) * reel.everyMs; };
    const auto placed = [&](Swim::Spot s, int i) {
        s.atMs = msOf(i);
        if (size_t(i) < reel.stabs.size())
            std::tie(s.yawDeg, s.pitchDeg) =
                bodymotion::viewOf(s.x, s.y, reel.stabs[size_t(i)].data());
        return s;
    };
    // Where they are from `from` to `to`, about twice a second.
    const auto spots = [&](int from, int to, bool under) {
        QList<Swim::Spot> out;
        for (int i = std::max(0, from); i <= std::min(n - 1, to); i += in(500)) {
            std::optional<Swim::Spot> s = t.where[size_t(i)];
            if (!s && !t.still[size_t(i)] && reel.sphere)
                s = body(reel.frames[size_t(i)], map, under && t.under[size_t(i)]);
            if (s)
                out.push_back(placed(*s, i));
        }
        return out;
    };
    QList<Swim> jumps, below, strokes;

    // Under water, and going in.
    const int bridged = in(1000);
    int last = -in(kSurfacedMs) - 1;
    for (int i = 0; i < n; ++i) {
        if (!t.under[size_t(i)])
            continue;
        int end = i;
        for (int k = i + 1; k < n && k <= end + bridged; ++k)
            if (t.under[size_t(k)])
                end = k;
        const double much = *std::max_element(t.both.begin() + i, t.both.begin() + end + 1);
        if (end > i || much > 0.6) {
            Swim s;
            if (i - last > in(kSurfacedMs) && i > 0) {
                s.kind = Swim::Kind::Plunge;
                s.atMs = msOf(i);
                s.strength = std::min(1.0, 0.6 + 0.4 * much);
                s.spots = spots(i - in(1500), i + in(2000), true);
                jumps.push_back(s);
            }
            s.kind = Swim::Kind::Under;
            s.atMs = msOf(i);
            s.spanMs = msOf(end + 1) - s.atMs;
            s.strength = std::clamp(double(s.spanMs) / 2000.0, 0.4, 1.0);
            s.spots = spots(i, end, true);
            below.push_back(s);
            last = end;
        }
        i = end;
    }

    // Jumping in: somebody large by the pool, gone a moment later, and foam.
    const auto most = [&](const std::vector<double> &v, int from, int to) {
        return *std::max_element(v.begin() + std::max(0, from), v.begin() + std::min(n, to));
    };
    const auto least = [&](const std::vector<double> &v, int from, int to) {
        return *std::min_element(v.begin() + std::max(0, from), v.begin() + std::min(n, to));
    };
    QList<Swim> leaps;
    for (int i = in(1500); i < n - in(2000); ++i) {
        if (!t.still[size_t(i)] || t.pool[size_t(i)] < kPool ||
            t.foam[size_t(i)] < most(t.foam, i - in(750), i + in(1000)))
            continue;
        // Who climbs out and picks the camera up is gone from the edge too.
        if (std::find(t.still.begin() + i, t.still.begin() + i + in(1500) + 1, false) !=
            t.still.begin() + i + in(1500) + 1)
            continue;
        const double before = median(std::vector<double>(
            t.foam.begin() + std::max(0, i - in(6000)), t.foam.begin() + std::max(1, i - in(750))));
        const double splash = most(t.foam, i, i + in(1000)) - before;
        const double jumper = most(t.outside, i - in(1250), i + 1);
        if (splash < kFoam || jumper < kJumper ||
            least(t.outside, i + in(500), i + in(2000)) > 0.5 * jumper)
            continue;
        Swim s;
        s.kind = Swim::Kind::Jump;
        s.atMs = msOf(i);
        s.strength = 0.5 * std::min(jumper / 0.03, 1.0) + 0.5 * std::min(splash / 0.006, 1.0);
        if (s.strength < kLeastJump || !t.where[size_t(i)])
            continue;
        s.spots = {placed(*t.where[size_t(i)], i)};
        leaps.push_back(s);
    }
    const auto byStrength = [](const Swim &a, const Swim &b) { return a.strength > b.strength; };
    std::stable_sort(leaps.begin(), leaps.end(), byStrength);
    for (const Swim &s : leaps)
        if (std::none_of(jumps.begin(), jumps.end(),
                         [&](const Swim &o) { return std::abs(o.atMs - s.atMs) < kStrokeMs; }))
            jumps.push_back(s);

    // Strokes: somebody in the water with foam about them, or, with the camera
    // in the hand, water about and everything on the move.
    std::vector<double> stirred(size_t(n), 0.0), held(size_t(n), 0.0);
    for (int from = 0, part = in (5000), wide = in(15000); from < n; from += part) {
        const double calm = median(std::vector<double>(t.foam.begin() + std::max(0, from - wide),
                                                       t.foam.begin() + std::min(n, from + wide)));
        for (int i = from; i < std::min(n, from + part); ++i)
            stirred[size_t(i)] = std::max(0.0, t.foam[size_t(i)] - calm);
    }
    for (int i = 0; i < n; ++i)
        held[size_t(i)] = i >= in(kHandledMs) && i < n - in(kHandledMs) && !t.still[size_t(i)] &&
                                  t.water[size_t(i)] > 0.25 && t.land[size_t(i)] < 0.25 &&
                                  !t.under[size_t(i)]
                              ? kHeldStroke
                              : 0.0;
    const int half = in(kStrokeMs / 3);
    const std::vector<double> people = smoothed(t.people, half), stir = smoothed(stirred, half);
    held = smoothed(held, half);
    // How far whoever is there gets around picture `i`, 0..1: across it, or
    // nearer or further. Somebody who stands about at the edge stirs the water
    // too.
    const auto swims = [&](int i) {
        struct Part {
            double x = 0.0, size = 0.0;
            int seen = 0;
        } parts[2];
        std::optional<double> first;
        const int reach = in(kStrokeMs * 2 / 3), third = reach * 2 / 3;
        for (int k = std::max(0, i - reach); k <= std::min(n - 1, i + reach); ++k) {
            if (!t.where[size_t(k)] || std::abs(k - i) < reach - third)
                continue;
            double x = t.where[size_t(k)]->x;
            if (!first)
                first = x;
            if (reel.sphere)
                x = *first + std::remainder(x - *first, 1.0);
            Part &p = parts[k > i];
            p.x += x;
            p.size += t.people[size_t(k)];
            ++p.seen;
        }
        if (!parts[0].seen || !parts[1].seen)
            return 0.0;
        const auto mean = [](double sum, const Part &p) { return sum / p.seen; };
        const double across = std::abs(mean(parts[1].x, parts[1]) - mean(parts[0].x, parts[0])) *
                              (reel.sphere ? 360.0 : 80.0);
        const double grown = std::abs(std::log((mean(parts[1].size, parts[1]) + 5e-4) /
                                               (mean(parts[0].size, parts[0]) + 5e-4)));
        return std::min(1.0, std::max(across / 20.0, grown / 1.3));
    };
    std::vector<std::pair<double, int>> order;
    for (int i = half; i < n - half; ++i) {
        double s =
            std::min(people[size_t(i)] / 0.004, 1.0) * std::min(stir[size_t(i)] / 0.002, 1.0);
        if (s >= kLeastStroke)
            s *= 0.35 + 0.65 * swims(i);
        s = std::max(s, held[size_t(i)]);
        if (s >= kLeastStroke)
            order.push_back({s, i});
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &[strength, i] : order) {
        if (strokes.size() >= kMostStrokes)
            break;
        const qint64 from = std::max<qint64>(0, msOf(i) - kStrokeMs / 2);
        if (std::any_of(strokes.begin(), strokes.end(),
                        [&](const Swim &o) { return std::abs(o.atMs - from) < kStrokeMs; }))
            continue;
        Swim s;
        s.kind = Swim::Kind::Stroke;
        s.atMs = from;
        s.spanMs = kStrokeMs;
        s.strength = strength;
        s.spots = spots(i - in(kStrokeMs / 2), i + in(kStrokeMs / 2), false);
        // How large they look, for how far to close in.
        if (t.still[size_t(i)] && reel.sphere)
            s.sizeDeg = 2.0 * std::sqrt(4.0 * people[size_t(i)]) / kDeg;
        strokes.push_back(s);
    }

    std::stable_sort(jumps.begin(), jumps.end(), byStrength);
    std::stable_sort(below.begin(), below.end(), byStrength);
    QList<Swim> out = jumps.mid(0, kMostJumps) + below.mid(0, kMostUnder) + strokes;
    std::stable_sort(out.begin(), out.end(),
                     [](const Swim &a, const Swim &b) { return a.atMs < b.atMs; });
    return out;
}

} // namespace swimspots
