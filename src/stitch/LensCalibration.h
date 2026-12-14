#pragma once

// A camera's own lens calibration, measured with the chart (src/calib/) in
// place of the one its files carry: the same MEI model, in the file's units,
// for one camera (serial) and one lens-guard setting. The stitch takes its
// lens parameters instead of the file's (stitch::ApplyLensCalibration); the
// guard is in them, so no guard profile goes on top.
//
// Header-only and plain data: the project (src/core) keeps a copy per clip.

#include <orbis-core/insta360/Calibration.h> // the readings matchFile knows
#include <orbis-core/stitch/LensModel.h>     // orbiscore::LensCalibExt

#include <array>
#include <cmath>
#include <string>

namespace stitch {

struct LensCalibration {
    // Per lens, the fitted model: xi, fx, fy, cx, cy, k, p, s and the
    // rotation (yaw, pitch, roll), in the file's units. The rest of each
    // LensCalibExt (frame size, focal window, lens offset) is the file's.
    std::array<orbiscore::LensCalibExt, 2> lenses;
    // The file calibration it was measured against. It applies to a clip
    // whose file carries the same one (the same camera, the same
    // calibration string), whatever the capture mode.
    std::array<orbiscore::LensCalibExt, 2> fileLenses;

    std::string serial;  // the camera's
    int lensGuard = 0;   // stitch::PreviewStitchConfig::LensGuard as int
    std::string created; // ISO 8601, UTC: what the user sees it by
    double squareMm = 0; // the chart's square, as measured
    // The fit's figures, for the result page and the clip's Stitching panel.
    double rmsPx[2] = {0, 0};
    double transferDeg = 0;         // lens 0 -> lens 1 agreement on the chart, median
    double coverageDeg[2] = {0, 0}; // furthest off-axis angle with corners

    // The model's parameters equal (what the stitch uses). The centres to a
    // millionth of a pixel: the file gives them to a thousandth, and a
    // reading that moves a block to the other lens's half and back
    // (orbiscore::ReverseInsvCalibrationBlocks) needn't land on the same
    // last bit.
    static bool sameModel(const orbiscore::LensCalibExt &a, const orbiscore::LensCalibExt &b)
    {
        if (a.xi != b.xi || a.fx != b.fx || a.fy != b.fy || std::abs(a.cx - b.cx) > 1e-6 ||
            std::abs(a.cy - b.cy) > 1e-6 || a.yaw != b.yaw || a.pitch != b.pitch ||
            a.roll != b.roll || a.tx != b.tx || a.ty != b.ty || a.tz != b.tz || a.w != b.w ||
            a.h != b.h || a.focalRefW != b.focalRefW)
            return false;
        for (int i = 0; i < 4; ++i)
            if (a.k[i] != b.k[i] || a.s[i] != b.s[i])
                return false;
        return a.p[0] == b.p[0] && a.p[1] == b.p[1];
    }
    // How it was measured against `file` (a clip's lens calibration):
    // - Current: as the reader reads the file now.
    // - Reversed: with the file's blocks on each other's lens
    //   (orbiscore::ReverseInsvCalibrationBlocks): a video's calibration on
    //   the same camera's photos, or the other way. A video states its
    //   track order (field 80), a photo doesn't, so the same string is read
    //   reversed on the X5's videos and in order on its photos -- each lens
    //   of the calibration is the other one in the photo.
    // - Earlier: as the reader read it before: on an X5, the radial models
    //   exchanged (orbiscore::ExchangeRadialModels) or not, the blocks in
    //   the string's order, the distortion terms read the old way
    //   (orbiscore::ThinPrismReading). Applied lens for lens, as it was then.
    enum class FileMatch {
        None,
        Current,
        Reversed,
        Earlier
    };
    FileMatch matchFile(const orbiscore::LensCalibExt &lens0,
                        const orbiscore::LensCalibExt &lens1) const
    {
        const auto same = [&](const orbiscore::LensCalibExt &a, const orbiscore::LensCalibExt &b) {
            return sameModel(fileLenses[0], a) && sameModel(fileLenses[1], b);
        };
        if (same(lens0, lens1))
            return FileMatch::Current;
        orbiscore::LensCalibExt r0 = lens0, r1 = lens1;
        orbiscore::ReverseInsvCalibrationBlocks(r0, r1);
        if (same(r0, r1))
            return FileMatch::Reversed;
        for (const bool reversed : {false, true}) {
            orbiscore::LensCalibExt a = reversed ? r0 : lens0, b = reversed ? r1 : lens1;
            orbiscore::ThinPrismReading(a);
            orbiscore::ThinPrismReading(b);
            if (same(a, b))
                return FileMatch::Earlier;
            orbiscore::ExchangeRadialModels(a, b);
            if (same(a, b))
                return FileMatch::Earlier;
        }
        return FileMatch::None;
    }
    // Whether it is this camera's: measured against `file` in any of those
    // ways.
    bool matchesFile(const orbiscore::LensCalibExt &lens0,
                     const orbiscore::LensCalibExt &lens1) const
    {
        return matchFile(lens0, lens1) != FileMatch::None;
    }

    bool operator==(const LensCalibration &o) const
    {
        return sameModel(lenses[0], o.lenses[0]) && sameModel(lenses[1], o.lenses[1]) &&
               sameModel(fileLenses[0], o.fileLenses[0]) &&
               sameModel(fileLenses[1], o.fileLenses[1]) && serial == o.serial &&
               lensGuard == o.lensGuard && created == o.created && squareMm == o.squareMm &&
               rmsPx[0] == o.rmsPx[0] && rmsPx[1] == o.rmsPx[1] && transferDeg == o.transferDeg &&
               coverageDeg[0] == o.coverageDeg[0] && coverageDeg[1] == o.coverageDeg[1];
    }
    bool operator!=(const LensCalibration &o) const { return !(*this == o); }
};

// `file` (a clip's two lenses as its file has them) with `cal`'s model in
// place: the lens parameters and rotations; frame size, focal window and
// lens offsets stay the clip's. So do the growing tangential terms (pr),
// which a chart fit holds at the clip's -- but a calibration measured
// against an earlier reading (LensCalibration::FileMatch::Earlier) was
// fitted without them, so it gets none. One measured with the file's blocks
// the other way round (FileMatch::Reversed) has its lenses moved over the
// same way first.
inline void ApplyLensCalibration(const LensCalibration &cal, orbiscore::LensCalibExt &lens0,
                                 orbiscore::LensCalibExt &lens1)
{
    const LensCalibration::FileMatch match = cal.matchFile(lens0, lens1);
    std::array<orbiscore::LensCalibExt, 2> from = cal.lenses;
    if (match == LensCalibration::FileMatch::Reversed)
        orbiscore::ReverseInsvCalibrationBlocks(from[0], from[1]);
    orbiscore::LensCalibExt *out[2] = {&lens0, &lens1};
    for (int i = 0; i < 2; ++i) {
        const orbiscore::LensCalibExt &c = from[i];
        orbiscore::LensCalibExt &e = *out[i];
        e.xi = c.xi;
        e.fx = c.fx;
        e.fy = c.fy;
        e.cx = c.cx;
        e.cy = c.cy;
        e.yaw = c.yaw;
        e.pitch = c.pitch;
        e.roll = c.roll;
        for (int k = 0; k < 4; ++k) {
            e.k[k] = c.k[k];
            e.s[k] = c.s[k];
        }
        e.p[0] = c.p[0];
        e.p[1] = c.p[1];
        if (match == LensCalibration::FileMatch::Earlier)
            e.pr[0] = e.pr[1] = 0;
    }
}

} // namespace stitch
