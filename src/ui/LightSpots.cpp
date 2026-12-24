#include "LightSpots.h"

#include "../track/TrackGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace lightspots {
namespace {

constexpr double kRad = std::numbers::pi / 180.0;
// A light is this much brighter than what is around it, and that is dark.
constexpr int kLeastBright = 165;
constexpr int kLeastOver = 55;
constexpr int kMostAround = 85;
constexpr int kMostAroundGlow = 115;
constexpr int kGlows = 205; // in a strong colour: a sign, a lit tree
// Around it: a square of this many degrees.
constexpr double kAroundDeg = 5.0;
// A bulb is dark on every side but where the next one of its string is; the
// edge of a lit wall or a rail isn't. Looked for this far from it.
constexpr double kRingDeg = 1.3;
constexpr int kMostSides = 1; // of 8 as bright
constexpr int kMostSidesGlow = 4;
// Lights are counted by the patch of sky they are in, this many degrees
// large, so that one large lamp counts as little as one bulb.
constexpr double kCellDeg = 2.5;
// Nothing below this is looked at.
constexpr double kLowestDeg = -8.0;
// What a view takes in on either side of its middle.
constexpr double kViewDeg = 34.0;
constexpr double kApartDeg = 55.0;
constexpr int kMost = 4;
// This much in one view is as good as it gets.
constexpr double kFull = 110.0;
constexpr double kLeastStrength = 0.04;

struct Lit {
    track::Vec3 dir;
    double weight = 0.0;
};

} // namespace

QList<montage::Source::Light> find(const uint8_t *rgba, int width, int height, const float stab[9])
{
    if (!rgba || width < 64 || height < 32)
        return {};
    // How bright each pixel is, by its strongest channel: a blue or red lamp
    // is as much of a light as a white one.
    const auto pixel = [&](int x, int y) { return rgba + (size_t(y) * width + x) * 4; };
    const auto value = [&](int x, int y) {
        const uint8_t *p = pixel(x, y);
        return int(std::max({p[0], p[1], p[2]}));
    };
    std::vector<uint32_t> sums(size_t(width + 1) * (height + 1), 0);
    for (int y = 0; y < height; ++y) {
        uint32_t row = 0;
        for (int x = 0; x < width; ++x) {
            row += uint32_t(value(x, y));
            sums[size_t(y + 1) * (width + 1) + x + 1] = sums[size_t(y) * (width + 1) + x + 1] + row;
        }
    }
    const int reach = std::max(2, int(std::lround(kAroundDeg / 2.0 * width / 360.0)));

    const int cols = int(360.0 / kCellDeg), rows = int(180.0 / kCellDeg);
    std::vector<double> cells(size_t(cols) * rows, 0.0);
    for (int y = 0; y < height; ++y) {
        const double lat = (0.5 - (y + 0.5) / height) * std::numbers::pi;
        for (int x = 0; x < width; ++x) {
            const int v = value(x, y);
            if (v < kLeastBright)
                continue;
            const int x0 = std::max(0, x - reach), x1 = std::min(width, x + reach + 1);
            const int y0 = std::max(0, y - reach), y1 = std::min(height, y + reach + 1);
            const auto at = [&](int cx, int cy) { return sums[size_t(cy) * (width + 1) + cx]; };
            const int around =
                int((at(x1, y1) - at(x0, y1) - at(x1, y0) + at(x0, y0)) / ((x1 - x0) * (y1 - y0)));
            const uint8_t *p = pixel(x, y);
            const double colour = double(v - std::min({p[0], p[1], p[2]})) / v;
            const bool glows = v >= kGlows && colour > 0.55;
            if (around > (glows ? kMostAroundGlow : kMostAround) || v < around + kLeastOver)
                continue;
            int sides = 0;
            const double across = kRingDeg * width / 360.0 / std::max(0.2, std::cos(lat));
            const double down = kRingDeg * width / 360.0;
            for (int k = 0; k < 8; ++k) {
                const double a = k * std::numbers::pi / 4.0;
                const int rx = x + int(std::lround(across * std::cos(a)));
                const int ry = std::clamp(y + int(std::lround(down * std::sin(a))), 0, height - 1);
                sides += value((rx + width) % width, ry) > v - kLeastOver;
            }
            if (sides > (glows ? kMostSidesGlow : kMostSides))
                continue;
            const double lon = ((x + 0.5) / width - 0.5) * 2.0 * std::numbers::pi;
            const std::array<double, 3> c{std::cos(lat) * std::sin(lon), std::sin(lat),
                                          -std::cos(lat) * std::cos(lon)};
            const track::Vec3 q{stab[0] * c[0] + stab[3] * c[1] + stab[6] * c[2],
                                stab[1] * c[0] + stab[4] * c[1] + stab[7] * c[2],
                                stab[2] * c[0] + stab[5] * c[1] + stab[8] * c[2]};
            double yaw = 0.0, pitch = 0.0;
            track::yawPitchFromDir(q, yaw, pitch);
            if (pitch < kLowestDeg * kRad)
                continue;
            const int col =
                std::clamp(int((yaw / (2.0 * std::numbers::pi) + 0.5) * cols), 0, cols - 1);
            const int row = std::clamp(int((pitch / std::numbers::pi + 0.5) * rows), 0, rows - 1);
            double &cell = cells[size_t(row) * cols + col];
            // Leaves under a street lamp: yellowish green, which no bulb is.
            const bool leaf = p[1] >= p[0] && p[0] > 0.55 * p[1] && p[2] < 0.75 * p[1];
            cell = std::max(cell, leaf ? 0.15 : 0.4 + 1.2 * colour);
        }
    }

    std::vector<Lit> lit;
    for (int row = 0; row < rows; ++row) {
        const double pitch = ((row + 0.5) / rows - 0.5) * std::numbers::pi;
        for (int col = 0; col < cols; ++col)
            if (const double w = cells[size_t(row) * cols + col]; w > 0.0) {
                const double yaw = ((col + 0.5) / cols - 0.5) * 2.0 * std::numbers::pi;
                // Those overhead make the picture more than a street's.
                const double high = 0.6 + 0.8 * std::clamp(pitch / (35.0 * kRad), 0.0, 1.0);
                lit.push_back({track::dirFromYawPitch(yaw, pitch), w * high * std::cos(pitch)});
            }
    }

    // The view with the most in it, then others clear of the ones taken.
    QList<montage::Source::Light> out;
    std::vector<track::Vec3> taken;
    while (out.size() < kMost) {
        double most = 0.0;
        track::Vec3 best;
        for (double pitch = 0.0; pitch <= 60.0; pitch += 7.5)
            for (double yaw = -180.0; yaw < 180.0; yaw += 7.5) {
                const track::Vec3 dir = track::dirFromYawPitch(yaw * kRad, pitch * kRad);
                if (std::any_of(taken.begin(), taken.end(), [&](const track::Vec3 &t) {
                        return track::angleBetween(t, dir) < kApartDeg * kRad;
                    }))
                    continue;
                double sum = 0.0;
                for (const Lit &l : lit)
                    if (const double off = track::angleBetween(l.dir, dir) / (kViewDeg * kRad);
                        off < 1.0)
                        sum += l.weight * (1.0 - off * off);
                if (sum > most) {
                    most = sum;
                    best = dir;
                }
            }
        if (most / kFull < kLeastStrength)
            break;
        taken.push_back(best);
        // Its middle, and how far they spread from there.
        track::Vec3 middle{0.0, 0.0, 0.0};
        double weight = 0.0;
        for (const Lit &l : lit)
            if (track::angleBetween(l.dir, best) < kViewDeg * kRad) {
                middle = {middle.x + l.weight * l.dir.x, middle.y + l.weight * l.dir.y,
                          middle.z + l.weight * l.dir.z};
                weight += l.weight;
            }
        middle = track::normalized(middle);
        double spread = 0.0;
        for (const Lit &l : lit)
            if (track::angleBetween(l.dir, best) < kViewDeg * kRad)
                spread += l.weight * track::angleBetween(l.dir, middle);
        double yaw = 0.0, pitch = 0.0;
        track::yawPitchFromDir(middle, yaw, pitch);
        out.push_back(
            {yaw / kRad, pitch / kRad, std::min(1.0, most / kFull), spread / weight / kRad});
    }
    return out;
}

} // namespace lightspots
