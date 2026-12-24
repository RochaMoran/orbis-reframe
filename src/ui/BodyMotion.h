#pragma once

// Who is moving in a picture filmed by a camera that stands still: where, and
// how much from moment to moment -- what Create video turns to and cuts by in a
// style made for training (montage::Style::training). Somebody at an exercise
// moves in one and the same place for long; whoever walks by does it for a
// moment, and counts for little.

#include "../core/Montage.h"

#include <QString>

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace bodymotion {

// A small grey copy of a picture.
struct Grey {
    int width = 0, height = 0;
    std::vector<uint8_t> px;
};
// `rgba` (8 bits a channel) averaged down to at most `longSide` a side.
Grey shrunk(const uint8_t *rgba, int width, int height, int longSide);

// Told about pairs of pictures a moment apart, it finds the place with the
// most going on over all of them.
class Watcher {
public:
    // `sphere`: the pictures are equirectangular, going round at the sides.
    explicit Watcher(bool sphere)
        : m_sphere(sphere)
    {
    }
    // Two pictures of one size, `after` at `atMs`.
    void look(qint64 atMs, const Grey &before, const Grey &after);
    // One for each look, by time: `strength` 0 at rest and about 1 in the middle
    // of a set, `x` and `y` the middle of what moves (0..1 of the picture).
    QList<montage::Source::Move> moves() const;

private:
    struct Look {
        qint64 atMs = 0;
        std::vector<uint8_t> moved; // how much each pixel changed
    };
    bool m_sphere = false;
    int m_width = 0, m_height = 0;
    std::vector<Look> m_looks;
};

// The view (yaw and pitch, degrees) that has the point `x`, `y` of a sphere's
// picture in its middle, `stab` as exportpipe::ReframeView::stab.
std::pair<double, double> viewOf(double x, double y, const float stab[9]);

// A flat video looked through from start to end. Empty when it can't be read
// or `progress` (0..1) returned false.
QList<montage::Source::Move> watch(const QString &path,
                                   const std::function<bool(double)> &progress);

} // namespace bodymotion
