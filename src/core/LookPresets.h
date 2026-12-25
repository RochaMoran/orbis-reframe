#pragma once

// The colour looks built into the app (the Effects library's Colour group).
// Each is a formula sampled into a 3D LUT, so a built-in look takes the same
// path through every renderer as a look loaded from a .cube file. A project
// stores a built-in look by its id; a look whose formula ever changes gets a
// new id, so a saved project keeps its picture.

#include <array>
#include <memory>
#include <string_view>

namespace color {

struct Lut3D;

namespace look {

// Black & White: monochrome with the channels weighted like a yellow filter
// on film (a blue sky a little darker, so clouds stand out) and a gentle
// filmic curve -- not the flat grey of the Colour panel's Saturation -100.
constexpr const char *kBlackWhite = "bw";
// Deep sky: what a polarizer does to a sky -- blues and cyans deeper and a
// little darker, so white clouds stand out; greys, skin, reds and greens as
// they were.
constexpr const char *kDeepSky = "deep-sky";
// Teal & orange: greens and blues pulled toward teal, skin and orange kept
// and a little richer, teal shadows and warm highlights, a little contrast.
constexpr const char *kTealOrange = "teal-orange";
// Faded film: lifted blacks, softly rolled-off whites, muted colours and a
// slightly warm shadow, like an old print.
constexpr const char *kFaded = "faded";
// Night lights: the noise in the dark sinks into black, lamps and signs come
// out brighter and richer in colour, the dark between them a little blue.
constexpr const char *kNightLights = "night-lights";
// Golden glow: candle light -- warm highlights and middles, reds and greens
// richer, the darkest parts a touch lifted.
constexpr const char *kGoldenGlow = "golden-glow";
// Iron: hard contrast that draws out muscle and metal, the colours held back
// (skin the least), the dark parts a little cold.
constexpr const char *kIron = "iron";
// Vivid: colours that jump off the screen -- richer, brighter middles, clean
// whites; skin is held back.
constexpr const char *kVivid = "vivid";
// Vintage film: a warm old print -- yellowed whites, blue-green lifted blacks,
// muted colours.
constexpr const char *kVintage = "vintage";
// Cyber: a city at night in a film -- violet shadows, magenta and cyan lights.
constexpr const char *kCyber = "cyber";
// Pool: the water a clean, deep turquoise instead of grey-green, and the skin
// the warmth back that it takes away.
constexpr const char *kPool = "pool";

// The built-in looks' ids, in the library's order.
constexpr std::array<const char *, 11> kPresets{kBlackWhite,  kDeepSky,    kTealOrange, kFaded,
                                                kNightLights, kGoldenGlow, kIron,       kVivid,
                                                kVintage,     kCyber,      kPool};

constexpr bool isPreset(std::string_view id)
{
    for (const char *p : kPresets)
        if (id == p)
            return true;
    return false;
}

// The built-in look `id` as a LUT, built on first use and shared after;
// nullptr for an id this build doesn't know (a later version's look).
std::shared_ptr<const Lut3D> presetLut(std::string_view id);

// Black & White at one colour (Rec.709-encoded, each 0..1): the formula
// presetLut(kBlackWhite) samples.
void blackWhite(const float in[3], float out[3]);
// The other looks' formulas, the same way.
void deepSky(const float in[3], float out[3]);
void tealOrange(const float in[3], float out[3]);
void faded(const float in[3], float out[3]);
void nightLights(const float in[3], float out[3]);
void goldenGlow(const float in[3], float out[3]);
void iron(const float in[3], float out[3]);
void vivid(const float in[3], float out[3]);
void vintage(const float in[3], float out[3]);
void cyber(const float in[3], float out[3]);
void pool(const float in[3], float out[3]);

} // namespace look
} // namespace color
