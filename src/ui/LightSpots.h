#pragma once

// Where the lights are in a night's picture: strings of bulbs, lit trees,
// signs, a fair, fireworks -- what Create video turns the view to in a style
// made for them (montage::View::Lights). Many small ones over a stretch of the
// dark count for more than one bright lamp, and coloured ones for more than
// white. What shines from below the horizon (headlights on the road, the
// vehicle's own chrome) isn't looked at.

#include "../core/Montage.h"

#include <cstdint>

namespace lightspots {

// `rgba`: a whole sphere, equirectangular, `width` x `height`, 8 bits a
// channel. `stab` (row-major 3x3) turns a steadied direction into one of that
// sphere, as exportpipe::ReframeView::stab. The brightest groups first, a few
// at the most, well apart from each other.
QList<montage::Source::Light> find(const uint8_t *rgba, int width, int height, const float stab[9]);

} // namespace lightspots
