// SPDX-License-Identifier: MIT OR Apache-2.0
#pragma once

#include <orbis-core/stitch/LensModel.h>

#include <cstdint>
#include <string>

// Parses the Insta360 `.insv` lens calibration: the extended per-lens MEI string
// (orbiscore::ReadInsvExtendedCalibrationString, InsvTrailer.h) that every
// X5 clip carries, the shorter `offset_v3` form older models carry, or the
// short "Parameters" maker-note string (InsvMakerNotes::parameters,
// docs/formats/insta360-x5.md §5.2), an equidistant lens and the only one
// the ONE R writes, into the stitch's lens types
// (orbis-core/stitch/LensModel.h).

namespace orbiscore {

// Insta360's (lens 0 or 1): the roll counted from 90, a fixed sensor clock
// every model stores for both lenses, and lens 1 a half turn about the up
// axis from lens 0.
LensPose Insta360LensPose(int lens);

// Parses the extended "2_..." string into `out.lensesExt`. Accepts the raw
// underscore-delimited form or one with the underscores already turned into
// spaces, and tolerates the string being embedded in a longer buffer. Returns
// false and leaves `out` unchanged if the string doesn't hold `1 + 2*27` numeric
// tokens with both per-lens `xi`/`fx`/`fy`/`w` in a sane range -- so a caller can
// unconditionally try it on any candidate string. The distortion terms are
// read as Gyroflow reads them (LensModel.h has the layout): on the X5 and
// X4 Air, with each block on its lens (PlaceInsvCalibrationBlocks), the
// chart and the seam fit best that way. The blocks are left in the
// string's order.
bool ParseExtendedCalibrationString(const std::string &s, CameraCalibration &out);

// The 56-token string's distortion terms, idx 16-23, as the reader placed
// them before it read them Gyroflow's way (ParseExtendedCalibrationString):
// p1 p2 from idx 16-17, thin prism s1..s4 from idx 18-21, no growing
// tangential terms. Only to recognise what was measured against that
// reading (a saved chart calibration).
void ThinPrismReading(LensCalibExt &e);

// Field 80's value (InsvMakerNotes::multi_track_order) for a file whose
// calibration blocks are the other way round from its video tracks:
// telemetry-parser's TRACK0_STREAM10.
constexpr int64_t kInsvTrack0Stream10 = 1;

// The two blocks put on each other's lens: block 0 describes track 1's
// lens, block 1 track 0's. Each block's yaw and pitch are given in its
// lens's frame turned a half turn about the optical axis, so they change
// sign; the roll doesn't. Its own inverse.
void ReverseInsvCalibrationBlocks(LensCalibExt &a, LensCalibExt &b);

// Puts the calibration string's blocks on the lenses the file says they
// describe: reversed (ReverseInsvCalibrationBlocks) when field 80 is
// kInsvTrack0Stream10, in order otherwise -- when it says TRACK0_STREAM00
// (the A1) or nothing (a photo, a body with a file per lens). The X5, X4
// and X4 Air write TRACK0_STREAM10 on their videos and measure that way:
// the lenses meet several tenths of a degree closer at the seam, and the
// X5's chart, the cameras' own thumbnails and Studio's stitch agree
// (docs/formats/insta360-x5.md §5.3, insta360-x4.md, antigravity-a1.md).
void PlaceInsvCalibrationBlocks(int64_t multiTrackOrder, CameraCalibration &calib);

// Parses the 40-token `offset_v3` string (metadata field 54) into
// `out.lensesExt`: the same MEI model in a shorter layout, a leading count,
// then per lens
//
//   xi fx fy cx cy yaw pitch roll tx ty tz k1 k2 k3 p1 p2 w h type
//
// and one trailing token (docs/formats/insta360-one-x2.md §7). It has no k4
// and no thin-prism terms: those are 0. The ONE X2 carries only this one;
// the X5 carries both, and the 56-token string is the one to use there.
// Same sanity checks and contract as ParseExtendedCalibrationString.
bool ParseCalibrationV3String(const std::string &s, CameraCalibration &out);

// Parses the "Parameters" string (metadata field 5) into `out.lensesExt` as
// equidistant lenses, LensModel::ThetaPoly with no distortion terms: a
// leading count, then per lens
//
//   radius cx cy yaw pitch roll
//
// (the image circle's radius and centre, and the angles as the MEI strings
// give them), then the width and height of the frame the two lenses' pixels
// are given in, side by side, and one more token
// (docs/formats/insta360-one-r.md). The string doesn't say what angle the
// circle reaches: `fovDeg` is the angle across it, from the model's row
// (InsvModel::parametersFovDeg), and fx = fy = radius / (fovDeg / 2 in
// radians). Same contract as ParseExtendedCalibrationString: false, `out`
// unchanged, unless both radii, the frame and `fovDeg` are in range.
bool ParseParametersString(const std::string &s, double fovDeg, CameraCalibration &out);

} // namespace orbiscore
