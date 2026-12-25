#pragma once

// The moments of a swim in a clip: somebody jumping in, the camera going under
// with whoever holds it, the time below, and strokes at the surface -- what
// Create video cuts by in a style made for it (montage::Style::swim). It goes
// by the pool's colour: water is turquoise, and all round the camera when that
// is under; foam is what turns white in it. A camera set down at the edge is
// compared with how the place looks with nobody there.

#include "../core/Montage.h"

#include <QString>

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace swimspots {

// The size of the pictures looked at: a whole sphere, equirectangular, or a
// flat video's picture squeezed into it.
inline constexpr int kWidth = 128;
inline constexpr int kHeight = 64;

// Pictures of a clip, `everyMs` apart from its start, 3 bytes a pixel.
struct Reel {
    bool sphere = true;
    int everyMs = 250;
    std::vector<std::vector<uint8_t>> frames;
    // Of a sphere: how each is steadied, exportpipe::ReframeView::stab.
    std::vector<std::array<float, 9>> stabs;
};
// `rgba` (`width` x `height`) as one of them.
std::vector<uint8_t> shrunk(const uint8_t *rgba, int width, int height);

// A flat video read into one. Empty when it can't be read or `progress` (0..1)
// returned false.
Reel read(const QString &path, const std::function<bool(double)> &progress);

// The moments in it, by time, a few of the best of each kind. Empty for one
// without a swim.
QList<montage::Source::Swim> find(const Reel &reel);

} // namespace swimspots
