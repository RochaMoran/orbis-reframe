#include "Montage.h"

#include "ClipItem.h"
#include "LookPresets.h"
#include "MotionTelemetry.h"
#include "TitleClock.h"

#include <QCoreApplication>
#include <QHash>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <numbers>
#include <numeric>
#include <random>
#include <utility>

namespace montage {
namespace {

using templates::MoveKey;
using Ease = keytrack::Ease;

QString tr(const char *text) { return QCoreApplication::translate("montage", text); }
QString id(const char *text) { return QString::fromLatin1(text); }

// How far round a dud its view is taken to be no better.
constexpr qint64 kDudMs = 2500;
// A shot no shorter than this gets a move on its cut.
constexpr double kMinSwungSec = 0.7;
// Frames a second slow motion must still show to look smooth.
constexpr double kMinSlowFps = 23.5;
// How long a flash takes to die away.
constexpr double kFlashMs = 330.0;
// How long the view takes to swing round at a cut, and to close in.
constexpr double kWhipSec = 0.3;
constexpr double kPunchSec = 0.45;
// A face sits this far above the middle of the frame.
constexpr double kFaceAboveDeg = 4.0;
// How far through a take without a cut its view is on the face.
constexpr double kTakeFaceAt = 0.62;
// A moment this close to one looked at shows what was seen there.
constexpr qint64 kFaceNearMs = 8000;
// How far down the frame the words cut out of an opening sit.
constexpr float kCutoutY = 0.5f;

// A view `at` (0..1) of the way through a shot (Step::path).
MoveKey pathKey(double at, double zoom, double yaw = 0.0, double pitch = 0.0)
{
    MoveKey k;
    k.sec = at;
    k.zoom = zoom;
    k.yawDeg = yaw;
    k.pitchDeg = pitch;
    return k;
}

QList<Style> makeStyles()
{
    QList<Style> list;
    const auto flash = [](Step s) {
        s.flash = true;
        return s;
    };
    const auto hit = [](Step s) {
        s.flash = s.shake = true;
        return s;
    };
    const auto says = [](Step s) {
        s.caption = true;
        return s;
    };
    const auto counted = [](Step s) {
        s.number = true;
        return s;
    };
    const auto in = [](Step s, const char *look) {
        s.look = id(look);
        return s;
    };
    const auto zoomed = [](Step s, double from, double to) {
        s.path = {pathKey(0.0, from), pathKey(1.0, to)};
        return s;
    };
    {
        Style s;
        s.id = id("lyric-ride");
        s.group = Group::Words;
        s.wordsLead = true;
        s.design = id("signature");
        s.pulse = 0.03;
        s.pulseEvery = 4;
        s.followsSong = true;
        s.ridesFirst = true;
        s.largeTitles = true;
        s.name = tr("Lyric Ride");
        s.toolTip = tr("One clip without a cut. Opens black with the video inside the title's "
                       "words, a window opens on it, and the song's words come one by one with "
                       "flashes on the beat.");
        s.beatMs = 500.0;
        Step take;
        take.path = {pathKey(0.0, 0.9), pathKey(0.4, 1.0), pathKey(0.75, 1.0, 38.0, -10.0),
                     pathKey(1.0, 0.95, 42.0, -10.0)};
        s.pattern = {take};
        s.order = Style::Order::OneTake;
        s.titlePreset = id("heading");
        s.cutout = true;
        s.openingBeats = 16;
        s.flashEvery = 8;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("velocity");
        s.design = id("stencil");
        s.words = Style::Words::Stacked;
        s.pulse = 0.035;
        s.followsSong = true;
        s.ridesFirst = true;
        s.largeTitles = true;
        s.name = tr("Velocity");
        s.toolTip = tr("Races along and brakes to real time on the beat, with a flash and a "
                       "shake on each hit.");
        s.beatMs = 480.0;
        s.opening = {{4, View::Road, {}, 1.0}};
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            hit({4, View::Rider, {}, 1.0, Cut::Whip, true}),
            {2, View::Road, {}, 4.0, Cut::Punch},
            hit({2, View::Side, {}, 1.0}),
            hit({4, View::Road, {}, 1.0, Cut::Whip, true}),
            {1, View::Side, {}, 3.0},
            {1, View::Road, {}, 3.0},
            flash({2, View::Rider, {}, 1.0}),
        };
        s.ending = {hit({4, View::Road, id("pull-back"), 1.0})};
        s.look = id(color::look::kTealOrange);
        s.titlePreset = id("heading-pop");
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("gym-hype");
        s.group = Group::Training;
        s.design = id("power");
        s.name = tr("Gym Hype");
        s.toolTip = tr("For training: races up to each strong rep, then slow motion, a shake and "
                       "a flash as it hits. Finds who is moving, skips the rests, and stops in "
                       "black and white under your text.");
        s.beatMs = 430.0;
        s.training = true;
        const auto at = [](Step step, double from, double to) {
            step.path = {pathKey(0.0, from), pathKey(1.0, to)};
            return step;
        };
        const auto stop = [&](int beats) {
            Step step{beats, View::Mover, {}, 1.0, Cut::Hard, false, false};
            step.freeze = true;
            return hit(step);
        };
        s.opening = {stop(6)};
        s.pattern = {
            hit({4, View::Mover, {}, 0.5, Cut::Hard, true}),
            at({1, View::Mover, {}, 2.0}, 1.1, 1.05),
            at({1, View::Mover, {}, 1.0}, 0.72, 0.68),
            flash(at({2, View::Mover, {}, 0.5}, 0.9, 0.7)),
            hit({4, View::Mover, {}, 0.5, Cut::Punch, true}),
            at({1, View::Mover, {}, 1.0}, 1.1, 1.05),
            at({1, View::Mover, {}, 1.0}, 0.85, 0.8),
            at({1, View::Mover, {}, 1.0}, 0.66, 0.62),
            at({1, View::Mover, {}, 2.0}, 1.0, 0.95),
            stop(4),
        };
        s.ending = {hit(at({6, View::Mover, {}, 0.5}, 1.05, 0.72))};
        s.look = id(color::look::kIron);
        s.titlePreset = id("heading-pop");
        s.words = Style::Words::Lines;
        s.accent = 0xd4ff1f;
        s.pulse = 0.05;
        s.followsSong = true;
        s.largeTitles = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("workout");
        s.group = Group::Training;
        s.design = id("power");
        s.name = tr("Workout");
        s.toolTip = tr("Your routine, exercise by exercise: type a line for each clip, such as "
                       "Squat 4x12. Each comes up over its clip in black and white, then the best "
                       "reps, some of them in slow motion.");
        s.beatMs = 460.0;
        s.training = true;
        s.order = Style::Order::Routine;
        const auto at = [](Step step, double from, double to) {
            step.path = {pathKey(0.0, from), pathKey(1.0, to)};
            return step;
        };
        Step card = at({3, View::Mover, {}, 0.5}, 1.0, 0.9);
        card.names = true;
        card.look = id(color::look::kBlackWhite);
        s.opening = {at({4, View::Mover, {}, 0.5}, 0.8, 1.05)};
        s.pattern = {
            hit(card),
            hit({4, View::Mover, {}, 0.5, Cut::Hard, true}),
            at({1, View::Mover, {}, 1.0}, 0.72, 0.68),
            at({1, View::Mover, {}, 1.0}, 1.1, 1.05),
            flash(at({2, View::Mover, {}, 0.5}, 0.9, 0.7)),
            at({1, View::Mover, {}, 2.0}, 1.1, 1.0),
            at({1, View::Mover, {}, 1.0}, 0.8, 0.76),
        };
        s.ending = {hit(at({6, View::Mover, {}, 0.5}, 0.75, 1.05))};
        s.look = id(color::look::kIron);
        s.titlePreset = id("heading-pop");
        s.words = Style::Words::Lines;
        s.accent = 0xd4ff1f;
        s.pulse = 0.035;
        s.pulseEvery = 2;
        s.largeTitles = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("blast-off");
        s.design = id("stencil");
        s.name = tr("Blast Off");
        s.toolTip = tr("5, 4, 3, 2, 1 with the video inside the numbers, a colour each; the view "
                       "flies through the last one and off into whips and ramps.");
        s.beatMs = 450.0;
        s.opening = {{1, View::Road, {}, 3.0},
                     {1, View::Side, {}, 3.0},
                     {1, View::Rider, {}, 1.0},
                     {1, View::Road, {}, 4.0},
                     {1, View::Road, {}, 2.0}};
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {1, View::Side, {}, 4.0},
            {1, View::Rider, {}, 1.0},
            {2, View::Road, {}, 4.0, Cut::Punch},
            hit({4, View::Rider, {}, 1.0, Cut::Whip, true}),
            {1, View::Road, {}, 4.0},
            {1, View::Side, {}, 3.0},
            hit({2, View::Road, id("crash-zoom"), 1.0}),
            {4, View::Road, id("barrel-roll"), 2.0, Cut::Punch},
        };
        s.ending = {hit({6, View::Road, id("planet-close"), 1.0})};
        s.look = id(color::look::kTealOrange);
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.cutout = true;
        s.openingWords = {id("5"), id("4"), id("3"), id("2"), id("1")};
        s.grounds = {0xff3b30, 0xffd400, 0x18c8ff, 0xff3fa4, 0x101014};
        s.throughLast = true;
        s.words = Style::Words::Stacked;
        s.pulse = 0.045;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("full-throttle");
        s.design = id("cutout-through");
        s.name = tr("Full Throttle");
        s.toolTip = tr("Never lets go: one stretch after the other races up to six times as fast "
                       "and drops to real time on the beat, with a whip or a punch into each.");
        s.beatMs = 450.0;
        s.opening = {{2, View::Road, {}, 4.0}, {2, View::Side, {}, 4.0}};
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {2, View::Road, {}, 6.0, Cut::Punch},
            hit({4, View::Side, {}, 1.0, Cut::Whip, true}),
            {1, View::Road, {}, 6.0},
            {1, View::Side, {}, 4.0},
            hit({4, View::Rider, {}, 1.0, Cut::Whip, true}),
            {2, View::Road, {}, 6.0, Cut::Punch},
            hit({2, View::Road, id("crash-zoom"), 1.0}),
        };
        s.ending = {hit({4, View::Road, id("pull-back"), 1.0, Cut::Punch})};
        s.look = id(color::look::kTealOrange);
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.accent = 0xff5a36;
        s.pulse = 0.04;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("word-rush");
        s.group = Group::Words;
        s.design = id("cutout-colour");
        s.name = tr("Word Rush");
        s.toolTip = tr("Your title and the song's words, one at a time, cut out of bright colours "
                       "between fast shots.");
        s.beatMs = 440.0;
        const auto card = [](View view) {
            Step c{1, view, {}, 3.0};
            c.card = true;
            return c;
        };
        s.opening = {card(View::Road), card(View::Side), card(View::Road), card(View::Side)};
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            card(View::Side),
            card(View::Road),
            {2, View::Rider, {}, 1.0, Cut::Whip},
            {1, View::Side, {}, 3.0},
            {1, View::Road, {}, 4.0},
            card(View::Road),
            hit({2, View::Road, id("crash-zoom"), 1.0}),
            {1, View::Side, {}, 3.0},
            card(View::Side),
        };
        s.ending = {hit({6, View::Road, id("planet-close"), 1.0})};
        s.titlePreset = id("heading");
        s.largeTitles = true;
        s.words = Style::Words::Rush;
        s.pulse = 0.045;
        s.followsSong = true;
        s.ridesFirst = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("rapid-fire");
        s.design = id("halves");
        s.name = tr("Rapid Fire");
        s.toolTip = tr("A new shot on nearly every beat, more of your clips than any other style, "
                       "with a longer one to breathe where the song hits.");
        s.beatMs = 430.0;
        s.opening = {hit({4, View::Road, {}, 1.0, Cut::Hard, true})};
        s.pattern = {
            {1, View::Side, {}, 3.0},       {1, View::Road, {}, 4.0},
            {1, View::Rider, {}, 1.0},      {1, View::Side, {}, 2.0},
            hit({2, View::Road, {}, 1.0}),  {1, View::Road, {}, 5.0},
            {1, View::Side, {}, 3.0},       hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {1, View::Rider, {}, 1.0},      {1, View::Road, {}, 3.0},
            {1, View::Side, {}, 3.0},       {1, View::Road, {}, 5.0},
            hit({2, View::Rider, {}, 1.0}),
        };
        s.ending = {hit({4, View::Road, id("pull-back"), 1.0})};
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.pulse = 0.05;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("colour-burst");
        s.design = id("magazine");
        s.name = tr("Colour Burst");
        s.toolTip = tr("Fast shots in black and white that burst into full colour on the beat.");
        s.beatMs = 460.0;
        const auto grey = [](Step step) {
            step.look = id(color::look::kBlackWhite);
            return step;
        };
        s.opening = {grey({4, View::Road, {}, 2.0})};
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            grey({1, View::Side, {}, 3.0}),
            grey({1, View::Rider, {}, 1.0}),
            hit({2, View::Road, id("crash-zoom"), 1.0}),
            grey({2, View::Road, {}, 4.0}),
            hit({2, View::Side, {}, 1.0}),
            grey({1, View::Road, {}, 3.0}),
            grey({1, View::Side, {}, 3.0}),
            hit({4, View::Rider, {}, 1.0, Cut::Hard, true}),
            grey({2, View::Side, {}, 2.0, Cut::Whip}),
        };
        s.ending = {hit({6, View::Road, id("pull-back"), 1.0})};
        s.look = id(color::look::kDeepSky);
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.pulse = 0.04;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("spin-out");
        s.design = id("retro");
        s.name = tr("Spin Out");
        s.toolTip = tr("What only a 360° camera can do, fast: planets, rolls and spins thrown in "
                       "between racing shots.");
        s.beatMs = 470.0;
        s.opening = {{4, View::Road, id("planet-open"), 2.0}};
        s.pattern = {
            hit({2, View::Road, {}, 1.0}),
            {4, View::Road, id("barrel-roll"), 3.0, Cut::Punch},
            {1, View::Side, {}, 3.0},
            {1, View::Road, {}, 4.0},
            {4, View::Road, id("spin"), 2.0, Cut::Whip},
            hit({2, View::Rider, {}, 1.0}),
            flash({4, View::Road, id("planet-spin"), 4.0}),
            {2, View::Road, id("crash-zoom"), 1.0, Cut::Whip},
            {1, View::Side, {}, 3.0},
            {1, View::Rider, {}, 1.0},
        };
        s.ending = {hit({6, View::Road, id("planet-close"), 1.0})};
        s.look = id(color::look::kTealOrange);
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.accent = 0xff3fa4;
        s.pulse = 0.035;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("night-lights");
        s.group = Group::Parties;
        s.design = id("trails");
        s.name = tr("Night Lights");
        s.toolTip = tr("For the dark: street lamps, signs and headlights come out bright and "
                       "race past in streaks, the title written with light.");
        s.beatMs = 460.0;
        s.opening = {{4, View::Lights, id("push-in"), 1.0}};
        s.pattern = {
            hit({4, View::Lights, {}, 1.0, Cut::Hard, true}),
            {1, View::Side, {}, 4.0},
            {1, View::Road, {}, 6.0},
            {2, View::Lights, {}, 1.0},
            {4, View::Road, id("planet-spin"), 4.0, Cut::Punch},
            {4, View::Lights, {}, 1.0, Cut::Whip, true},
            {2, View::Road, {}, 6.0, Cut::Punch},
            hit({2, View::Lights, id("crash-zoom"), 1.0}),
            {1, View::Side, {}, 4.0},
            {1, View::Rider, {}, 1.0},
            {2, View::Road, {}, 4.0},
        };
        s.ending = {hit({6, View::Road, id("planet-close"), 1.0})};
        s.look = id(color::look::kNightLights);
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.accent = 0xff8a1e;
        s.pulse = 0.035;
        s.followsSong = true;
        s.lights = true;
        s.scenery = {{title::Cover::Kind::Bokeh, false}};
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("light-show");
        s.group = Group::Parties;
        s.design = id("marquee");
        s.name = tr("Light Show");
        s.toolTip = tr("Velocity for the lights: races along and brakes on the beat turned to "
                       "strings of bulbs, lit trees, a fair or fireworks, and follows them. "
                       "The rider only now and then.");
        s.beatMs = 480.0;
        s.opening = {{4, View::Lights, id("push-in"), 1.0}};
        s.pattern = {
            hit({4, View::Lights, {}, 1.0, Cut::Hard, true}),
            hit({4, View::Lights, {}, 1.0, Cut::Whip, true}),
            {2, View::Road, {}, 4.0, Cut::Punch},
            hit({2, View::Lights, {}, 1.0}),
            hit({4, View::Lights, {}, 1.0, Cut::Whip, true}),
            {1, View::Lights, {}, 2.0},
            {1, View::Road, {}, 4.0},
            flash({2, View::Rider, {}, 1.0}),
            hit({4, View::Lights, {}, 1.0, Cut::Punch, true}),
            {2, View::Lights, {}, 1.0},
            {2, View::Road, {}, 4.0, Cut::Whip},
        };
        s.ending = {hit({6, View::Lights, id("planet-close"), 1.0})};
        s.look = id(color::look::kNightLights);
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.accent = 0xffc83d;
        s.pulse = 0.035;
        s.followsSong = true;
        s.lights = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("christmas");
        s.group = Group::Parties;
        s.design = id("festive");
        s.name = tr("Christmas");
        s.toolTip = tr("Snow falls over everything in a golden glow, with a string of lights that "
                       "blinks on the beat and small planets like snow globes. Turns to the "
                       "decorations more than to the rider.");
        s.beatMs = 500.0;
        s.opening = {{6, View::Lights, id("planet-open"), 1.0}};
        s.pattern = {
            {4, View::Lights, id("push-in"), 1.0, Cut::Fade},
            {2, View::Lights, {}, 1.0},
            {2, View::Road, {}, 2.0},
            flash({4, View::Lights, {}, 1.0, Cut::Hard, true}),
            {4, View::Lights, {}, 1.0, Cut::Fade},
            {2, View::Rider, {}, 1.0},
            {4, View::Road, id("planet-spin"), 2.0, Cut::Punch},
            {4, View::Lights, id("push-in"), 1.0, Cut::Fade},
            {2, View::Side, {}, 1.0},
            {2, View::Lights, {}, 1.0},
        };
        s.ending = {{8, View::Lights, id("planet-close"), 1.0, Cut::Punch}};
        s.look = id(color::look::kGoldenGlow);
        s.titlePreset = id("heading");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.accent = 0xffc83d;
        s.pulse = 0.02;
        s.pulseEvery = 2;
        s.followsSong = true;
        s.lights = true;
        s.scenery = {{title::Cover::Kind::Snow, true}, {title::Cover::Kind::Garland, false}};
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("beat-drop");
        s.design = id("fill");
        s.pulse = 0.045;
        s.followsSong = true;
        s.ridesFirst = true;
        s.largeTitles = true;
        s.name = tr("Beat Drop");
        s.toolTip = tr("Builds up slowly behind the title's letters, cuts to black, and bursts "
                       "into fast cuts where the music drops.");
        s.beatMs = 470.0;
        s.opening = {{12, View::Road, {}, 1.0}};
        s.pattern = {
            hit({2, View::Rider, {}, 1.0}),
            {1, View::Road, {}, 3.0},
            {1, View::Side, {}, 3.0},
            hit({2, View::Road, id("crash-zoom"), 1.0}),
            {1, View::Side, {}, 2.0},
            {1, View::Rider, {}, 1.0},
            hit({4, View::Road, id("barrel-roll"), 2.0}),
            {2, View::Road, {}, 3.0, Cut::Punch},
            {2, View::Side, {}, 1.0, Cut::Whip},
        };
        s.ending = {hit({6, View::Road, id("planet-close"), 1.0})};
        s.look = id(color::look::kTealOrange);
        s.titlePreset = id("heading");
        s.cutout = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("glitch-hype");
        s.design = id("glitch");
        s.pulse = 0.045;
        s.followsSong = true;
        s.ridesFirst = true;
        s.largeTitles = true;
        s.name = tr("Glitch Hype");
        s.toolTip = tr("Huge words that jump apart in cyan and red, a shaking view and hard, "
                       "fast cuts.");
        s.beatMs = 440.0;
        s.opening = {hit({4, View::Road, {}, 2.0}), hit({2, View::Rider, {}, 1.0})};
        s.pattern = {
            hit({2, View::Road, {}, 3.0}),
            {1, View::Side, {}, 1.0},
            {1, View::Rider, {}, 1.0},
            hit({2, View::Side, {}, 3.0}),
            {2, View::Road, id("crash-zoom"), 1.0},
            hit({1, View::Rider, {}, 1.0}),
            {1, View::Road, {}, 4.0},
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
        };
        s.ending = {hit({4, View::Rider, {}, 1.0})};
        s.look = id(color::look::kBlackWhite);
        s.titlePreset = id("heading");
        s.wordByWord = true;
        s.glitch = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("year-recap");
        s.group = Group::Memories;
        s.design = id("magazine");
        s.largeTitles = true;
        s.name = tr("Year Recap");
        s.toolTip = tr("Your year in one video: opens with the video inside the year, then goes "
                       "through your clips month by month, each with its name.");
        s.beatMs = 500.0;
        s.opening = {{12, View::Road, {}, 1.0}};
        s.pattern = {
            flash({4, View::Road, id("push-in"), 1.0}),
            {2, View::Rider, {}, 1.0, Cut::Whip},
            {2, View::Side, {}, 1.0, Cut::Whip},
            {4, View::Road, {}, 1.0, Cut::Punch, true},
            {2, View::Side, {}, 2.0},
            {2, View::Rider, {}, 1.0},
        };
        s.ending = {flash({8, View::Road, id("planet-close"), 1.0})};
        s.order = Style::Order::InOrder;
        s.titlePreset = id("heading");
        s.cutout = true;
        s.months = true;
        s.yearTitle = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("kinetic-type");
        s.group = Group::Words;
        s.wordsLead = true;
        s.design = id("poster");
        s.name = tr("Kinetic Type");
        s.toolTip = tr("The song's words build up line by line in white and yellow over fast "
                       "riding shots that jump on the beat.");
        s.beatMs = 480.0;
        s.opening = {hit({4, View::Road, {}, 1.0, Cut::Hard, true})};
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {2, View::Rider, {}, 1.0, Cut::Whip},
            {2, View::Side, {}, 2.0, Cut::Whip},
            {4, View::Road, id("sweep"), 1.0, Cut::Punch},
            hit({2, View::Rider, {}, 1.0}),
            {2, View::Road, id("crash-zoom"), 1.0},
        };
        s.ending = {hit({6, View::Road, id("pull-back"), 1.0})};
        s.look = id(color::look::kTealOrange);
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.pulse = 0.04;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("sing-along");
        s.group = Group::Words;
        s.wordsLead = true;
        s.design = id("signature");
        s.name = tr("Sing Along");
        s.toolTip = tr("One clip without a cut and the song's words a few at a time, each lit up "
                       "as it is sung.");
        s.beatMs = 520.0;
        Step take;
        take.path = {pathKey(0.0, 0.85), pathKey(0.3, 1.05, -20.0), pathKey(0.65, 0.95, 25.0),
                     pathKey(1.0, 1.1, 0.0)};
        s.pattern = {take};
        s.order = Style::Order::OneTake;
        s.titlePreset = id("heading");
        s.largeTitles = true;
        s.openingBeats = 4;
        s.words = Style::Words::Karaoke;
        s.accent = 0xff3d81;
        s.pulse = 0.03;
        s.pulseEvery = 2;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("freeze-frame");
        s.group = Group::Words;
        s.design = id("magazine");
        s.name = tr("Freeze Frame");
        s.toolTip = tr("The picture stops in black and white and your text slides in, then the "
                       "ride goes on. One line of text for each stop.");
        s.beatMs = 480.0;
        Step stop{8, View::Rider, {}, 1.0};
        stop.freeze = stop.flash = true;
        Step road = stop;
        road.view = View::Road;
        s.opening = {stop};
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {2, View::Side, {}, 2.0, Cut::Whip},
            {2, View::Rider, {}, 1.0, Cut::Whip},
            {2, View::Road, {}, 3.0, Cut::Punch},
            road,
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {2, View::Road, id("crash-zoom"), 1.0},
            {2, View::Side, {}, 1.0, Cut::Whip},
            stop,
        };
        s.ending = {hit({6, View::Road, id("planet-close"), 1.0})};
        s.titlePreset = id("heading");
        s.largeTitles = true;
        s.words = Style::Words::Lines;
        s.pulse = 0.035;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("countdown");
        s.design = id("stencil");
        s.name = tr("Countdown");
        s.toolTip = tr("3, 2, 1 with the video inside the numbers, and off into fast cuts on the "
                       "beat.");
        s.beatMs = 470.0;
        // A number a beat, each on a shot of its own.
        s.opening = {{1, View::Road, {}, 3.0},
                     {1, View::Rider, {}, 1.0},
                     {1, View::Side, {}, 3.0},
                     {1, View::Road, {}, 4.0}};
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {1, View::Side, {}, 3.0},
            {1, View::Rider, {}, 1.0},
            {2, View::Road, id("crash-zoom"), 1.0},
            hit({4, View::Road, id("barrel-roll"), 2.0}),
            {2, View::Rider, {}, 1.0, Cut::Whip},
            {2, View::Side, {}, 2.0, Cut::Whip},
        };
        s.ending = {hit({6, View::Road, id("planet-close"), 1.0})};
        s.look = id(color::look::kTealOrange);
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.cutout = true;
        s.openingWords = {id("3"), id("2"), id("1"), tr("GO")};
        s.words = Style::Words::Stacked;
        s.accent = 0x33e0ff;
        s.pulse = 0.045;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("trailer");
        s.group = Group::Memories;
        s.design = id("cinema");
        s.name = tr("Movie Trailer");
        s.toolTip = tr("Slow shots between black bars, cards with the video inside your lines of "
                       "text, and a faster end before the title.");
        s.beatMs = 560.0;
        Step card{4, View::Road, {}, 1.0};
        card.card = true;
        s.opening = {{6, View::Road, id("push-in"), 1.0}};
        s.pattern = {
            card,
            {6, View::Side, id("sweep"), 1.0},
            {4, View::Rider, id("push-in"), 1.0, Cut::Fade},
            card,
            {4, View::Road, {}, 1.0},
            {2, View::Side, {}, 1.0},
            {2, View::Rider, {}, 1.0},
            card,
            hit({2, View::Road, {}, 3.0}),
            {1, View::Side, {}, 2.0},
            {1, View::Road, {}, 3.0},
            {2, View::Rider, {}, 1.0},
        };
        s.ending = {card, hit({6, View::Road, id("pull-back"), 1.0})};
        s.look = id(color::look::kFaded);
        s.cameraDb = -22.0;
        s.titlePreset = id("heading");
        s.largeTitles = true;
        s.words = Style::Words::Lines;
        s.ridesFirst = true;
        s.bars = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("dual-cam");
        s.design = id("swiss");
        s.name = tr("Dual Cam");
        s.toolTip = tr("The road and the rider at once, half the frame each, broken up by full "
                       "shots on the beat.");
        s.beatMs = 500.0;
        Step both{8, View::Road, {}, 1.0};
        both.duo = true;
        s.opening = {flash(both)};
        s.pattern = {
            hit({2, View::Rider, {}, 1.0}),
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            flash(both),
            {2, View::Side, {}, 2.0},
            hit({4, View::Road, id("crash-zoom"), 1.0}),
            flash(both),
        };
        s.ending = {flash(both)};
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.words = Style::Words::Stacked;
        s.accent = 0xff7a1a;
        s.pulse = 0.03;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("moto-hype");
        s.design = id("halves");
        s.name = tr("Moto Hype");
        s.toolTip = tr("Fast cuts on the beat, whips from one clip to the next, stretches that "
                       "race and drop to real time, and a big title.");
        s.beatMs = 460.0;
        s.opening = {{6, View::Road, id("planet-open")}};
        s.pattern = {
            {4, View::Road, {}, 1.0, Cut::Punch, true},
            {2, View::Rider, {}, 1.0, Cut::Whip},
            {2, View::Road, {}, 2.0, Cut::Whip},
            {1, View::Side, {}, 2.0},
            {1, View::Rider, {}, 1.0},
            {2, View::Road, id("crash-zoom"), 1.0},
            {4, View::Road, id("barrel-roll"), 2.0, Cut::Punch},
            {2, View::Side, {}, 1.0, Cut::Whip},
            {2, View::Rider, {}, 0.5, Cut::Whip},
            {4, View::Road, id("look-back"), 1.0, Cut::Punch},
            {1, View::Road, {}, 3.0},
            {1, View::Side, {}, 3.0},
            {2, View::Road, {}, 3.0, Cut::Punch},
        };
        s.ending = {{6, View::Road, id("planet-close"), 1.0, Cut::Punch}};
        s.look = id(color::look::kTealOrange);
        s.titlePreset = id("heading-pop");
        s.wordByWord = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("road-trip");
        s.group = Group::Memories;
        s.design = id("signature");
        s.name = tr("Road Trip");
        s.toolTip = tr("The places you passed, in the order you did: planets, slow sweeps, "
                       "crossfades, and the date over each clip.");
        s.beatMs = 520.0;
        s.opening = {{8, View::Road, id("planet-open")}};
        s.pattern = {
            {6, View::Side, id("sweep"), 1.0, Cut::Fade},
            {4, View::Road, {}, 4.0},
            {6, View::Rider, {}, 1.0, Cut::Fade},
            {4, View::Side, {}, 1.0, Cut::Whip},
            {8, View::Road, id("planet-spin"), 2.0, Cut::Fade},
            {4, View::Road, {}, 1.0},
            {6, View::Road, id("pull-back"), 1.0, Cut::Fade},
        };
        s.ending = {{8, View::Road, id("planet-close"), 1.0, Cut::Fade}};
        s.order = Style::Order::InOrder;
        s.look = id(color::look::kDeepSky);
        s.cameraDb = -18.0;
        s.titlePreset = id("heading");
        s.dateText = title::kDateField;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("cinematic");
        s.group = Group::Memories;
        s.design = id("editorial");
        s.name = tr("Cinematic");
        s.toolTip = tr("Long takes, slow moves, faded film colours and a quiet title, with dips "
                       "to black.");
        s.beatMs = 700.0;
        s.opening = {{8, View::Road, id("push-in")}};
        s.pattern = {
            {8, View::Side, {}, 0.5, Cut::Dip},
            {6, View::Rider, id("push-in"), 1.0, Cut::Fade},
            {8, View::Road, id("sweep"), 1.0, Cut::Fade},
            {6, View::Road, {}, 0.5, Cut::Dip},
            {8, View::Road, id("pull-back"), 1.0, Cut::Fade},
        };
        s.ending = {{8, View::Road, id("push-in"), 0.5, Cut::Dip}};
        s.order = Style::Order::InOrder;
        s.look = id(color::look::kFaded);
        s.cameraDb = -20.0;
        s.titlePreset = id("heading");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("rider-pov");
        s.group = Group::Memories;
        s.design = id("swiss");
        s.name = tr("Rider POV");
        s.toolTip = tr("The road and the rider by turns, and both at once with a small pane in "
                       "the corner.");
        s.beatMs = 500.0;
        s.opening = {{4, View::Road, {}, 1.0}, {4, View::Rider, {}, 1.0, Cut::Whip}};
        s.pattern = {
            {8, View::Road, {}, 1.0, Cut::Whip, false, true},
            {4, View::Rider, {}, 1.0, Cut::Whip},
            {4, View::Road, {}, 2.0, Cut::Punch},
            {4, View::Side, {}, 1.0, Cut::Whip},
            {6, View::Road, id("look-back"), 1.0},
            {2, View::Road, {}, 3.0, Cut::Punch},
        };
        s.ending = {{6, View::Rider, id("planet-close"), 1.0, Cut::Whip}};
        s.titlePreset = id("heading-outlined");
        s.cameraDb = -14.0;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("day-recap");
        s.group = Group::Memories;
        s.design = id("frame");
        s.name = tr("Day Recap");
        s.toolTip = tr("The best moment of each clip, in the order you filmed them, with the time "
                       "of day.");
        s.beatMs = 500.0;
        s.pattern = {
            {4, View::Road, id("planet-open")},
            {4, View::Rider, {}, 1.0, Cut::Whip},
            {4, View::Side, {}, 1.0, Cut::Whip},
            {4, View::Road, {}, 1.0, Cut::Punch, true},
        };
        s.order = Style::Order::OneEach;
        s.cameraDb = -16.0;
        s.titlePreset = id("heading-pop");
        s.dateText = title::kDateField + QStringLiteral(" · ") + title::kTimeField;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("product-launch");
        s.group = Group::Business;
        s.design = id("swiss");
        s.name = tr("Product Launch");
        s.toolTip =
            tr("Close, slow glimpses in black and white, then a flash: your product in full colour "
               "under its name, and a line of your text for each thing it does.");
        s.beatMs = 500.0;
        s.opening = {
            in(zoomed({4, View::Side, {}, 0.5}, 0.72, 0.62), color::look::kBlackWhite),
            in(zoomed({2, View::Road, {}, 0.5, Cut::Dip}, 0.6, 0.66), color::look::kBlackWhite),
            in(zoomed({2, View::Side, {}, 0.5}, 0.8, 0.6), color::look::kBlackWhite),
        };
        s.pattern = {
            says(hit(zoomed({4, View::Road, {}, 1.0}, 0.7, 1.1))),
            {2, View::Side, {}, 2.0, Cut::Punch},
            says(zoomed({4, View::Rider, {}, 1.0, Cut::Whip}, 1.0, 0.8)),
            flash(zoomed({1, View::Road, {}, 1.0}, 0.7, 0.66)),
            zoomed({1, View::Side, {}, 1.0}, 0.85, 0.8),
            says(zoomed({4, View::Side, {}, 0.5, Cut::Punch}, 0.75, 0.95)),
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {2, View::Rider, {}, 1.0, Cut::Whip},
        };
        s.ending = {
            hit({6, View::Road, id("pull-back"), 1.0}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.pulse = 0.03;
        s.pulseEvery = 2;
        s.followsSong = true;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. your product's name");
        s.wordsHint = tr("A line for each thing it does:\nWaterproof\nLasts all day\nFrom $25");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("flash-sale");
        s.group = Group::Business;
        s.design = id("offer");
        s.name = tr("Flash Sale");
        s.toolTip = tr("Loud and quick: the discount or the price huge on a seal, confetti, bright "
                       "colours and a cut on nearly every beat. Write -50%, 2x1 or a price.");
        s.beatMs = 440.0;
        s.opening = {
            says(hit(zoomed({6, View::Road, {}, 1.0}, 0.75, 1.05))),
        };
        s.pattern = {
            zoomed({1, View::Side, {}, 2.0}, 0.8, 0.75),
            zoomed({1, View::Rider, {}, 1.0}, 0.7, 0.66),
            flash(zoomed({2, View::Road, {}, 1.0}, 1.05, 0.8)),
            says(hit(zoomed({4, View::Side, {}, 1.0}, 0.8, 1.0))),
            zoomed({1, View::Road, {}, 3.0}, 0.95, 0.9),
            zoomed({1, View::Side, {}, 1.0}, 0.65, 0.62),
            {2, View::Rider, {}, 1.0, Cut::Whip},
            says(hit(zoomed({4, View::Road, {}, 1.0, Cut::Punch}, 1.05, 0.78))),
            hit({2, View::Road, id("crash-zoom"), 1.0}),
        };
        s.ending = {
            hit(zoomed({6, View::Road, {}, 1.0}, 0.7, 1.05)),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.pulse = 0.05;
        s.followsSong = true;
        s.scenery = {{title::Cover::Kind::Confetti, false}};
        s.titleHint = tr("e.g. SALE -50%");
        s.wordsHint = tr("A line for each offer:\nShoes from $20\n2x1 on Friday\nOnly this week");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("brand-story");
        s.group = Group::Business;
        s.design = id("editorial");
        s.name = tr("Brand Story");
        s.toolTip = tr("Who you are and how you work: calm shots in warm light that melt into each "
                       "other, with your story a line at a time.");
        s.beatMs = 620.0;
        s.opening = {
            says({8, View::Road, id("push-in"), 1.0}),
        };
        s.pattern = {
            zoomed({6, View::Side, {}, 0.5, Cut::Fade}, 0.9, 0.78),
            says({8, View::Rider, id("push-in"), 1.0, Cut::Fade}),
            zoomed({4, View::Road, {}, 1.0, Cut::Fade}, 0.75, 0.9),
            says({8, View::Side, {}, 0.5, Cut::Dip}),
            {6, View::Road, id("sweep"), 1.0, Cut::Fade},
        };
        s.ending = {
            {8, View::Road, id("pull-back"), 1.0, Cut::Fade},
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.order = Style::Order::InOrder;
        s.look = id(color::look::kGoldenGlow);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.cameraDb = -20.0;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. your business's name");
        s.wordsHint =
            tr("Your story, a line at a time:\nMade by hand\nSince 2015\nIn the heart of town");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("top-list");
        s.group = Group::Business;
        s.design = id("bars");
        s.name = tr("Top List");
        s.toolTip = tr("1, 2, 3... with the video inside each number, a colour each, and then your "
                       "line for it: reasons, tips, places, products.");
        s.beatMs = 480.0;
        s.opening = {
            says(hit({4, View::Road, {}, 1.0, Cut::Hard, true})),
        };
        s.pattern = {
            counted({2, View::Side, {}, 2.0}),
            says(hit(zoomed({4, View::Road, {}, 1.0}, 0.78, 1.0))),
            zoomed({2, View::Rider, {}, 1.0, Cut::Whip}, 0.85, 0.75),
        };
        s.ending = {
            hit({6, View::Road, id("pull-back"), 1.0}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.grounds = {0xffd400, 0xff3b30, 0x18c8ff, 0xff3fa4, 0x2fd36b};
        s.pulse = 0.04;
        s.titleHint = tr("e.g. 3 reasons to come");
        s.wordsHint = tr("A line for each number:\nThe best view\nFree parking\nOpen until late");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("before-after");
        s.group = Group::Business;
        s.design = id("swiss");
        s.name = tr("Before & After");
        s.toolTip = tr("Your clips in pairs, the first of each before and the second after: the "
                       "old one faded, a flash, and the new one in full colour. For a makeover, a "
                       "repair, a training plan.");
        s.beatMs = 500.0;
        // A pair of clips after the other: what it was, and what it became.
        const auto was = [](Step step) {
            step.label = tr("BEFORE");
            step.look = id(color::look::kFaded);
            return step;
        };
        const auto became = [](Step step) {
            step.after = true;
            return step;
        };
        Step reveal = became(hit(zoomed({4, View::Road, {}, 1.0}, 0.68, 1.05)));
        reveal.label = tr("AFTER");
        s.opening = {
            was(zoomed({4, View::Road, {}, 1.0}, 0.95, 0.85)),
        };
        s.pattern = {
            reveal,
            says(became(zoomed({4, View::Side, {}, 1.0}, 0.8, 0.95))),
            became(zoomed({2, View::Road, {}, 1.0, Cut::Punch}, 0.7, 0.66)),
            was(zoomed({4, View::Road, {}, 1.0, Cut::Dip}, 0.95, 0.82)),
        };
        s.ending = {
            became(hit(zoomed({6, View::Road, {}, 1.0}, 0.72, 1.1))),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.order = Style::Order::Pairs;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.pulse = 0.02;
        s.pulseEvery = 2;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. THE NEW LOOK");
        s.wordsHint = tr("What changed, a line each:\nNew paint\nTwo days of work");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("customer-voice");
        s.group = Group::Business;
        s.design = id("label");
        s.name = tr("Customer Voice");
        s.toolTip = tr("Somebody talking: long shots with the clips' own sound up front and the "
                       "song low behind it, and what they say or who they are on a clean plate.");
        s.beatMs = 600.0;
        s.opening = {
            says(zoomed({8, View::Rider, {}, 1.0}, 0.95, 0.85)),
        };
        s.pattern = {
            zoomed({12, View::Rider, {}, 1.0, Cut::Fade}, 0.9, 0.78),
            says(zoomed({10, View::Rider, {}, 1.0}, 0.72, 0.76)),
            {6, View::Road, id("push-in"), 1.0, Cut::Fade},
            says(zoomed({12, View::Rider, {}, 1.0, Cut::Fade}, 0.85, 0.95)),
        };
        s.ending = {
            zoomed({8, View::Rider, {}, 1.0, Cut::Fade}, 0.8, 0.95),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.order = Style::Order::InOrder;
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.cameraDb = 0.0;
        s.songDb = -18.0;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. Ana: customer since 2020");
        s.wordsHint =
            tr("What they say, a line at a time:\nThe best service in town\nI always come back");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("event-promo");
        s.group = Group::Business;
        s.design = id("marquee");
        s.name = tr("Event Promo");
        s.toolTip = tr("For a concert, a race or a party: the name in light bulbs, the date and "
                       "the place one after the other, soft lights and fast cuts on the beat.");
        s.beatMs = 460.0;
        s.opening = {
            says(hit({6, View::Road, id("planet-open"), 1.0})),
        };
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            zoomed({1, View::Side, {}, 1.0}, 0.8, 0.75),
            zoomed({1, View::Rider, {}, 1.0}, 0.7, 0.68),
            says(hit(zoomed({4, View::Side, {}, 1.0, Cut::Punch}, 1.0, 0.8))),
            {2, View::Rider, {}, 1.0, Cut::Whip},
            {2, View::Road, {}, 3.0, Cut::Whip},
            says(hit(zoomed({4, View::Rider, {}, 1.0}, 0.75, 0.95))),
            hit({4, View::Road, id("barrel-roll"), 2.0, Cut::Punch}),
        };
        s.ending = {
            hit({6, View::Road, id("planet-close"), 1.0}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.pulse = 0.04;
        s.followsSong = true;
        s.scenery = {{title::Cover::Kind::Bokeh, false}};
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. SUMMER FEST");
        s.wordsHint = tr("When, where, how much:\nSaturday 15, 8 PM\nCentral Park\nTickets $10");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("place-tour");
        s.group = Group::Business;
        s.design = id("label");
        s.name = tr("Place Tour");
        s.toolTip = tr("Shows a house, a hotel or a shop the way only a 360° camera can: slow "
                       "turns round each room, in order, with its name on a clean plate.");
        s.beatMs = 600.0;
        s.opening = {
            says({8, View::Road, id("planet-open"), 1.0}),
        };
        s.pattern = {
            says({8, View::Road, id("sweep"), 1.0, Cut::Fade}),
            zoomed({4, View::Side, {}, 1.0, Cut::Fade}, 0.95, 0.85),
            says({8, View::Road, id("spin"), 1.0, Cut::Fade}),
            {4, View::Side, id("push-in"), 1.0, Cut::Whip},
            {6, View::Road, id("pull-back"), 1.0, Cut::Fade},
        };
        s.ending = {
            {8, View::Road, id("planet-close"), 1.0, Cut::Fade},
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.order = Style::Order::InOrder;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.titleHint = tr("e.g. House for sale");
        s.wordsHint = tr("A line for each room, in the order of the clips:\nLiving room: 40 "
                         "m2\nKitchen: all new\nTerrace: sea view");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("food-promo");
        s.group = Group::Business;
        s.design = id("brush");
        s.name = tr("Food Promo");
        s.toolTip = tr("Makes them hungry: close, slow shots in rich colours that jump nearer on "
                       "the beat, with each dish and its price brushed over it.");
        s.beatMs = 540.0;
        s.opening = {
            says(hit(zoomed({6, View::Road, {}, 0.5}, 0.72, 0.6))),
        };
        s.pattern = {
            zoomed({2, View::Side, {}, 0.5}, 0.66, 0.58),
            flash(zoomed({2, View::Road, {}, 1.0}, 0.9, 0.7)),
            says(zoomed({4, View::Side, {}, 0.5, Cut::Punch}, 0.75, 0.62)),
            zoomed({1, View::Road, {}, 1.0}, 0.8, 0.78),
            zoomed({1, View::Road, {}, 1.0}, 0.66, 0.64),
            zoomed({2, View::Rider, {}, 1.0, Cut::Whip}, 0.95, 0.85),
            says(hit(zoomed({4, View::Road, {}, 0.5}, 0.6, 0.8))),
        };
        s.ending = {
            hit(zoomed({6, View::Road, {}, 0.5}, 0.62, 0.95)),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.pulse = 0.045;
        s.pulseEvery = 2;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. TODAY'S MENU");
        s.wordsHint = tr("A dish and its price a line:\nBurger $8\nTacos 3 for $5\nWe deliver");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("adrenaline");
        s.group = Group::Action;
        s.design = id("power");
        s.name = tr("Adrenaline");
        s.toolTip = tr("Holds its breath and lets go: slow motion in black and white, then the "
                       "view races up to six times as fast into full colour, again and again.");
        s.beatMs = 430.0;
        s.opening = {
            in(zoomed({4, View::Rider, {}, 0.5}, 0.8, 0.68), color::look::kBlackWhite),
        };
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Punch, true}),
            {2, View::Road, {}, 6.0, Cut::Whip},
            in(flash(zoomed({2, View::Rider, {}, 0.5}, 0.75, 0.66)), color::look::kBlackWhite),
            hit({2, View::Road, id("crash-zoom"), 1.0}),
            {1, View::Side, {}, 4.0},
            {1, View::Road, {}, 6.0},
            hit({4, View::Side, {}, 1.0, Cut::Whip, true}),
            in(zoomed({2, View::Side, {}, 0.5}, 0.7, 0.8), color::look::kBlackWhite),
            {4, View::Road, id("barrel-roll"), 3.0, Cut::Punch},
        };
        s.ending = {
            hit({6, View::Road, id("pull-back"), 1.0, Cut::Punch}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kTealOrange);
        s.words = Style::Words::Stacked;
        s.accent = 0xff3b30;
        s.zoomsFlat = true;
        s.pulse = 0.05;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("drop-zone");
        s.group = Group::Action;
        s.design = id("cutout-through");
        s.name = tr("Drop Zone");
        s.toolTip = tr("Falls out of the sky: tiny planets and tunnels that drop onto the road at "
                       "speed, landing on the beat.");
        s.beatMs = 460.0;
        s.opening = {
            {4, View::Road, id("planet-open"), 3.0},
        };
        s.pattern = {
            hit({2, View::Road, {}, 1.0}),
            {1, View::Side, {}, 4.0},
            {1, View::Road, {}, 5.0},
            {4, View::Road, id("tunnel"), 3.0, Cut::Punch},
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {2, View::Rider, {}, 1.0, Cut::Whip},
            flash({4, View::Side, id("planet-spin"), 3.0}),
            hit({2, View::Rider, {}, 1.0}),
            {2, View::Road, {}, 6.0, Cut::Whip},
        };
        s.ending = {
            hit({6, View::Road, id("planet-close"), 1.0}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kDeepSky);
        s.words = Style::Words::Stacked;
        s.accent = 0x33e0ff;
        s.zoomsFlat = true;
        s.pulse = 0.04;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("chase");
        s.group = Group::Action;
        s.design = id("speed");
        s.name = tr("Chase");
        s.toolTip = tr("As if somebody were after you: ahead and behind at once, whips from one to "
                       "the other, a film's black bars and cold steel colours.");
        s.beatMs = 440.0;
        Step both{6, View::Road, {}, 1.0};
        both.duo = true;
        s.opening = {
            hit({4, View::Road, {}, 4.0}),
        };
        s.pattern = {
            flash(both),
            {2, View::Rider, {}, 1.0, Cut::Whip},
            hit({2, View::Road, {}, 4.0, Cut::Whip}),
            {4, View::Road, id("look-back"), 1.0},
            {1, View::Side, {}, 4.0},
            {1, View::Road, {}, 5.0},
            hit({4, View::Road, {}, 1.0, Cut::Whip, true}),
            both,
            hit({2, View::Rider, {}, 1.0}),
        };
        s.ending = {
            hit({6, View::Road, id("pull-back"), 1.0, Cut::Punch}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kIron);
        s.words = Style::Words::Stacked;
        s.accent = 0xff7a1a;
        s.bars = true;
        s.zoomsFlat = true;
        s.pulse = 0.035;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("bullet-time");
        s.group = Group::Action;
        s.design = id("fill");
        s.name = tr("Bullet Time");
        s.toolTip = tr("Time nearly stops and the view flies round you, then everything catches up "
                       "at once. Best with clips filmed at 50 frames a second or more.");
        s.beatMs = 480.0;
        s.opening = {
            zoomed({6, View::Rider, {}, 0.5}, 0.85, 0.7),
        };
        s.pattern = {
            hit({4, View::Road, {}, 0.5, Cut::Hard, true}),
            {6, View::Rider, id("spin"), 0.5, Cut::Punch},
            {2, View::Road, {}, 6.0, Cut::Whip},
            flash(zoomed({2, View::Side, {}, 0.5}, 0.8, 0.7)),
            hit({4, View::Side, {}, 0.5, Cut::Whip, true}),
            {4, View::Road, id("sweep"), 0.5, Cut::Punch},
            {1, View::Road, {}, 5.0},
            {1, View::Side, {}, 5.0},
        };
        s.ending = {
            hit({8, View::Road, id("planet-close"), 0.5}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kTealOrange);
        s.words = Style::Words::Stacked;
        s.accent = 0xff5a36;
        s.zoomsFlat = true;
        s.pulse = 0.025;
        s.pulseEvery = 2;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("highlight-reel");
        s.group = Group::Action;
        s.design = id("bars");
        s.name = tr("Highlight Reel");
        s.toolTip = tr("Like the goals on the sports news: the best plays, the picture stopping in "
                       "full colour with a name or a number on slanted bars.");
        s.beatMs = 460.0;
        Step play{6, View::Road, {}, 1.0};
        play.freeze = true;
        play.look = id(color::look::kVivid);
        Step player = play;
        player.view = View::Rider;
        s.opening = {
            hit(player),
        };
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            zoomed({1, View::Side, {}, 2.0}, 0.9, 0.85),
            zoomed({1, View::Rider, {}, 1.0}, 0.75, 0.7),
            hit(play),
            {2, View::Road, {}, 4.0, Cut::Whip},
            hit(zoomed({2, View::Side, {}, 0.5}, 0.7, 0.9)),
            hit({2, View::Road, id("crash-zoom"), 1.0}),
            hit(player),
            {2, View::Rider, {}, 1.0, Cut::Whip},
        };
        s.ending = {
            hit({6, View::Road, id("pull-back"), 1.0}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.accent = 0xffd400;
        s.pulse = 0.04;
        s.followsSong = true;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. SEASON 2026");
        s.wordsHint = tr("A line for each stop:\nNumber 10\nThe last minute\n3 - 1");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("cyber-run");
        s.group = Group::Action;
        s.design = id("neon");
        s.name = tr("Cyber Run");
        s.toolTip = tr("A race through a city of the future: violet shadows, pink and cyan lights, "
                       "torn titles, and cuts like a game's.");
        s.beatMs = 440.0;
        s.opening = {
            hit({4, View::Road, {}, 4.0}),
        };
        s.pattern = {
            hit({4, View::Road, {}, 1.0, Cut::Hard, true}),
            {1, View::Side, {}, 4.0},
            {1, View::Road, {}, 5.0},
            hit({2, View::Rider, {}, 1.0}),
            {4, View::Road, id("barrel-roll"), 4.0, Cut::Punch},
            flash({2, View::Side, {}, 1.0, Cut::Whip}),
            {2, View::Road, {}, 6.0},
            hit({2, View::Road, id("crash-zoom"), 1.0}),
            {1, View::Rider, {}, 1.0},
            {1, View::Side, {}, 3.0},
        };
        s.ending = {
            hit({6, View::Road, id("planet-close"), 1.0}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kCyber);
        s.words = Style::Words::Stacked;
        s.accent = 0x00f0ff;
        s.glitch = true;
        s.zoomsFlat = true;
        s.pulse = 0.045;
        s.followsSong = true;
        s.ridesFirst = true;
        s.fadeToBlack = true;
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("party-time");
        s.group = Group::Parties;
        s.design = id("sticker");
        s.name = tr("Party Time");
        s.toolTip = tr("Confetti from the first beat to the last, fat bouncing letters and bright "
                       "colours. For a birthday, a graduation or a goal.");
        s.beatMs = 480.0;
        s.opening = {
            hit({6, View::Rider, {}, 1.0}),
        };
        s.pattern = {
            hit(zoomed({2, View::Rider, {}, 1.0}, 0.75, 0.7)),
            zoomed({2, View::Side, {}, 1.0, Cut::Whip}, 1.0, 0.85),
            {4, View::Road, id("planet-spin"), 2.0, Cut::Punch},
            hit(zoomed({2, View::Rider, {}, 1.0}, 0.95, 0.8)),
            zoomed({1, View::Side, {}, 1.0}, 0.8, 0.78),
            zoomed({1, View::Road, {}, 1.0}, 0.95, 0.9),
            hit({4, View::Rider, {}, 1.0, Cut::Hard, true}),
            zoomed({2, View::Road, {}, 2.0, Cut::Whip}, 0.9, 1.0),
        };
        s.ending = {
            hit({6, View::Rider, id("planet-close"), 1.0}),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kVivid);
        s.words = Style::Words::Stacked;
        s.accent = 0xff4f8b;
        s.zoomsFlat = true;
        s.pulse = 0.045;
        s.followsSong = true;
        s.scenery = {{title::Cover::Kind::Confetti, true}};
        s.titleHint = tr("e.g. HAPPY BIRTHDAY ANA");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("postcards");
        s.group = Group::Memories;
        s.design = id("badge");
        s.name = tr("Postcards");
        s.toolTip = tr("Your trip as a stack of postcards: the picture stops in an old print's "
                       "colours, and the name of the place is stamped on it.");
        s.beatMs = 520.0;
        Step card{8, View::Side, {}, 1.0, Cut::Whip};
        card.freeze = card.flash = true;
        card.look = id(color::look::kVintage);
        Step road = card;
        road.view = View::Road;
        s.opening = {
            road,
        };
        s.pattern = {
            {4, View::Road, {}, 2.0, Cut::Punch},
            zoomed({2, View::Rider, {}, 1.0, Cut::Whip}, 0.9, 0.8),
            card,
            {4, View::Road, id("sweep"), 1.0},
            {4, View::Road, {}, 4.0, Cut::Punch},
            road,
            zoomed({4, View::Rider, {}, 1.0, Cut::Fade}, 0.8, 0.95),
        };
        s.ending = {
            {8, View::Road, id("planet-close"), 1.0, Cut::Fade},
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.order = Style::Order::InOrder;
        s.look = id(color::look::kDeepSky);
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.titleHint = tr("e.g. GREETINGS FROM GRANADA");
        s.wordsHint = tr("A place for each stop, in the order of the clips:\nThe old bridge\nLake "
                         "at sunset\nHome again");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("super-8");
        s.group = Group::Memories;
        s.design = id("frame");
        s.name = tr("Super 8");
        s.toolTip = tr("A reel found in the attic: rounded corners, dust, scratches and leaking "
                       "light over warm, faded colours.");
        s.beatMs = 560.0;
        s.opening = {
            {6, View::Road, {}, 1.0},
        };
        s.pattern = {
            zoomed({4, View::Rider, {}, 1.0}, 0.9, 0.85),
            {4, View::Side, {}, 1.0},
            zoomed({2, View::Road, {}, 1.0}, 0.8, 0.82),
            flash({6, View::Road, id("sweep"), 1.0}),
            zoomed({4, View::Rider, {}, 1.0}, 0.75, 0.72),
            {2, View::Side, {}, 1.0},
            zoomed({6, View::Road, {}, 1.0, Cut::Dip}, 0.95, 0.85),
        };
        s.ending = {
            {8, View::Road, id("pull-back"), 1.0, Cut::Dip},
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.order = Style::Order::InOrder;
        s.look = id(color::look::kVintage);
        s.cameraDb = -20.0;
        s.zoomsFlat = true;
        s.scenery = {{title::Cover::Kind::Film, true}};
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. SUMMER OF 2026");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("love-story");
        s.group = Group::Memories;
        s.design = id("signature");
        s.name = tr("Love Story");
        s.toolTip = tr("For a wedding, an anniversary or somebody you miss: slow motion that melts "
                       "from one moment into the next, in golden light.");
        s.beatMs = 640.0;
        s.opening = {
            {6, View::Rider, id("push-in"), 0.5},
        };
        s.pattern = {
            zoomed({8, View::Side, {}, 0.5, Cut::Fade}, 0.95, 0.82),
            zoomed({6, View::Rider, {}, 0.5, Cut::Fade}, 0.75, 0.9),
            {8, View::Road, id("sweep"), 1.0, Cut::Fade},
            zoomed({6, View::Rider, {}, 1.0, Cut::Fade}, 0.9, 0.75),
            {8, View::Road, id("pull-back"), 0.5, Cut::Dip},
        };
        s.ending = {
            {8, View::Rider, id("pull-back"), 0.5, Cut::Fade},
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kGoldenGlow);
        s.words = Style::Words::Stacked;
        s.accent = 0xffd9a0;
        s.zoomsFlat = true;
        s.scenery = {{title::Cover::Kind::Bokeh, false}};
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. ANA AND LUIS");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("mini-vlog");
        s.group = Group::Memories;
        s.design = id("label");
        s.name = tr("Mini Vlog");
        s.toolTip = tr("Your day as you would tell it: the clips in order with their own sound, "
                       "quick jumps closer, and a short note on some of them.");
        s.beatMs = 520.0;
        s.opening = {
            says(zoomed({6, View::Rider, {}, 1.0}, 0.95, 0.85)),
        };
        s.pattern = {
            zoomed({4, View::Rider, {}, 1.0}, 0.7, 0.68),
            {4, View::Road, {}, 2.0, Cut::Whip},
            says(zoomed({6, View::Side, {}, 1.0}, 0.95, 0.85)),
            {2, View::Road, {}, 4.0, Cut::Punch},
            zoomed({6, View::Rider, {}, 1.0, Cut::Whip}, 0.9, 0.82),
            zoomed({4, View::Rider, {}, 1.0}, 0.68, 0.66),
            says({6, View::Road, id("sweep"), 1.0}),
        };
        s.ending = {
            zoomed({6, View::Rider, {}, 1.0, Cut::Whip}, 0.8, 0.95),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.order = Style::Order::InOrder;
        s.words = Style::Words::Lines;
        s.zoomsFlat = true;
        s.cameraDb = -4.0;
        s.songDb = -12.0;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. A DAY WITH ME");
        s.wordsHint = tr("A short note for each part of the day:\n7 AM: coffee first\nOn the "
                         "road\nBest lunch ever");
        list.push_back(s);
    }
    // Swims: which moment a shot shows, and long enough to see all of it.
    const auto swum = [](Moment m, Step s) {
        s.moment = m;
        return s;
    };
    constexpr double kPoolDb = -9.0; // the water is heard under the song
    {
        Style s;
        s.id = id("big-splash");
        s.group = Group::Water;
        s.design = id("water");
        s.name = tr("Big Splash");
        s.toolTip = tr("For jumping in: it races to the edge, slows down as you hit the water, "
                       "shows the splash again from another view, and follows you under.");
        s.beatMs = 470.0;
        s.opening = {
            swum(Moment::Splash, hit({8, View::Rider, {}, 0.8, Cut::Hard, true})),
        };
        s.pattern = {
            swum(Moment::Again, flash(zoomed({4, View::Rider, {}, 0.8, Cut::Punch}, 0.75, 0.62))),
            swum(Moment::Under, zoomed({6, View::Rider, {}, 0.8, Cut::Fade}, 1.0, 0.85)),
            swum(Moment::Stroke, zoomed({6, View::Rider, {}, 1.0, Cut::Whip}, 0.95, 0.8)),
            swum(Moment::Splash, hit({8, View::Rider, {}, 0.8, Cut::Hard, true})),
            swum(Moment::Again, flash({4, View::Rider, id("planet-spin"), 1.0, Cut::Punch})),
            swum(Moment::Stroke, zoomed({6, View::Rider, {}, 1.0, Cut::Whip}, 0.8, 0.95)),
            swum(Moment::Under, zoomed({6, View::Rider, {}, 0.8, Cut::Fade}, 0.85, 1.0)),
        };
        s.ending = {
            swum(Moment::Splash, hit(zoomed({8, View::Rider, {}, 0.8}, 0.75, 1.2))),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kPool);
        s.words = Style::Words::Stacked;
        s.accent = 0x18b4ff;
        s.swim = true;
        s.zoomsFlat = true;
        s.pulse = 0.025;
        s.pulseEvery = 2;
        s.cameraDb = kPoolDb;
        s.scenery = {{title::Cover::Kind::Bubbles, false}};
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. INTO THE WATER");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("pool-session");
        s.group = Group::Water;
        s.design = id("speed");
        s.name = tr("Pool Session");
        s.toolTip = tr("A whole training in the pool: long looks at your strokes, now closer, now "
                       "wider, with a jump and a breath under water between them. Lively, but "
                       "never too quick to see.");
        s.beatMs = 480.0;
        s.opening = {
            swum(Moment::Stroke, hit(zoomed({6, View::Rider, {}, 1.0}, 1.0, 0.85))),
        };
        s.pattern = {
            swum(Moment::Splash, hit({6, View::Rider, {}, 0.8, Cut::Whip, true})),
            swum(Moment::Stroke, zoomed({8, View::Rider, {}, 1.0, Cut::Punch}, 0.95, 0.75)),
            swum(Moment::Under, zoomed({6, View::Rider, {}, 1.0, Cut::Fade}, 1.0, 0.9)),
            swum(Moment::Stroke, flash(zoomed({4, View::Rider, {}, 1.0, Cut::Hard}, 0.7, 0.66))),
            swum(Moment::Stroke, zoomed({8, View::Rider, {}, 1.0, Cut::Whip}, 0.85, 1.05)),
            swum(Moment::Stroke, {4, View::Rider, id("planet-spin"), 1.5, Cut::Punch}),
        };
        s.ending = {
            swum(Moment::Stroke, hit(zoomed({8, View::Rider, {}, 1.0}, 0.75, 1.2))),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kPool);
        s.words = Style::Words::Stacked;
        s.accent = 0x3be0ff;
        s.swim = true;
        s.zoomsFlat = true;
        s.pulse = 0.03;
        s.pulseEvery = 2;
        s.cameraDb = kPoolDb;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. SWIM DAY");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("deep-blue");
        s.group = Group::Water;
        s.design = id("water");
        s.name = tr("Deep Blue");
        s.toolTip = tr("Calm and under water: slow, long shots that melt into one another, with "
                       "bubbles rising through all of it.");
        s.beatMs = 620.0;
        s.opening = {
            swum(Moment::Plunge, {8, View::Rider, {}, 0.8}),
        };
        s.pattern = {
            swum(Moment::Under, zoomed({8, View::Rider, {}, 0.8, Cut::Fade}, 1.05, 0.9)),
            swum(Moment::Under, zoomed({6, View::Rider, {}, 0.8, Cut::Fade}, 0.85, 1.0)),
            swum(Moment::Stroke, zoomed({8, View::Rider, {}, 0.8, Cut::Fade}, 1.0, 0.8)),
            swum(Moment::Under, {8, View::Rider, id("push-in"), 0.8, Cut::Fade}),
            swum(Moment::Plunge, {8, View::Rider, {}, 0.8, Cut::Dip}),
        };
        s.ending = {
            swum(Moment::Under, zoomed({8, View::Rider, {}, 0.8, Cut::Fade}, 0.85, 1.2)),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.look = id(color::look::kPool);
        s.accent = 0x18b4ff;
        s.swim = true;
        s.zoomsFlat = true;
        s.cameraDb = -12.0;
        s.scenery = {{title::Cover::Kind::Bubbles, true}};
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. UNDER WATER");
        list.push_back(s);
    }
    {
        Style s;
        s.id = id("swim-diary");
        s.group = Group::Water;
        s.design = id("label");
        s.name = tr("Swim Diary");
        s.toolTip = tr("For learning to swim: the best of each practice in the order you filmed "
                       "it, with a note on what you were trying. Make one every few weeks and see "
                       "how far you have come.");
        s.beatMs = 520.0;
        s.opening = {
            swum(Moment::Splash, says(zoomed({8, View::Rider, {}, 1.0}, 1.0, 0.9))),
        };
        s.pattern = {
            swum(Moment::Stroke, says(zoomed({8, View::Rider, {}, 1.0, Cut::Whip}, 0.95, 0.8))),
            swum(Moment::Under, zoomed({6, View::Rider, {}, 1.0, Cut::Fade}, 1.0, 0.9)),
            swum(Moment::Stroke, says(zoomed({8, View::Rider, {}, 1.0, Cut::Punch}, 0.8, 0.95))),
            swum(Moment::Splash, zoomed({6, View::Rider, {}, 0.8, Cut::Whip}, 0.95, 0.85)),
        };
        s.ending = {
            swum(Moment::Stroke, zoomed({8, View::Rider, {}, 0.8, Cut::Fade}, 0.8, 1.05)),
        };
        s.titlePreset = id("heading-pop");
        s.largeTitles = true;
        s.order = Style::Order::InOrder;
        s.look = id(color::look::kPool);
        s.words = Style::Words::Lines;
        s.accent = 0x3be0ff;
        s.swim = true;
        s.zoomsFlat = true;
        s.cameraDb = -7.0;
        s.fadeToBlack = true;
        s.titleHint = tr("e.g. LEARNING TO SWIM");
        s.wordsHint = tr("What you practised, in the order you filmed it:\nDay 1: jumping in\n"
                         "Breaststroke: slow and long\nUnder water: 10 seconds");
        list.push_back(s);
    }
    return list;
}

// Random numbers that come out the same with every standard library.
class Dice {
public:
    // Another run of numbers for each seed and each `of` (a style's id).
    Dice(unsigned seed, const QString &of)
        : m_engine(std::accumulate(of.begin(), of.end(), seed * 7919u + 17u,
                                   [](unsigned h, QChar c) { return h * 31u + c.unicode(); }))
    {
    }
    double unit() { return double(m_engine()) / 4294967296.0; }
    int below(int n) { return std::min(n - 1, int(unit() * n)); }
    template <class T> void shuffle(QList<T> &list)
    {
        for (int i = int(list.size()) - 1; i > 0; --i)
            list.swapItemsAt(i, below(i + 1));
    }

private:
    std::mt19937 m_engine;
};

struct Grid {
    QList<float> loud; // each beat's loudness over the usual one; empty: not known
    qint64 songInMs = 0;
    QList<double> at; // the beats of the video, ms, the first at 0, the last its end
};

// The song's beats at a pace to cut to: 0.35 to 0.75 s.
Song paced(Song song)
{
    if (song.beatsMs.size() < 2)
        return song;
    const auto mean = [&] {
        return (song.beatsMs.last() - song.beatsMs.first()) / double(song.beatsMs.size() - 1);
    };
    while (mean() < 350.0 && song.beatsMs.size() > 4) {
        Song slow = song;
        slow.beatsMs.clear();
        slow.loudness.clear();
        for (int i = song.downbeat % 2; i < song.beatsMs.size(); i += 2) {
            slow.beatsMs.push_back(song.beatsMs[i]);
            slow.loudness.push_back(song.loudness.value(i));
        }
        slow.downbeat = song.downbeat / 2;
        song = slow;
    }
    while (mean() > 750.0) {
        Song fast = song;
        fast.beatsMs.clear();
        fast.loudness.clear();
        for (int i = 0; i < song.beatsMs.size(); ++i) {
            fast.beatsMs.push_back(song.beatsMs[i]);
            fast.loudness.push_back(song.loudness.value(i));
            if (i + 1 < song.beatsMs.size()) {
                fast.beatsMs.push_back((song.beatsMs[i] + song.beatsMs[i + 1]) / 2.0);
                fast.loudness.push_back(song.loudness.value(i));
            }
        }
        fast.downbeat = song.downbeat * 2 % 4;
        song = fast;
    }
    return song;
}

// Which part of the song plays: from the start of a bar, where the music gets
// louder just as the opening ends. Another seed takes another such place.
Grid gridFor(const Song &raw, double beatMs, const Options &options, int openingBeats, Dice &dice,
             bool best)
{
    Grid g;
    const qint64 lengthMs = options.lengthMs;
    const Song song = paced(raw);
    const int have = int(song.beatsMs.size());
    if (have < 8) {
        // No beat to go by: the style's pace, over what there is of a song.
        const qint64 length = song.durationMs > 0 ? std::min(lengthMs, song.durationMs) : lengthMs;
        const int beats = std::max(4, int(std::floor(double(length) / beatMs + 0.01)));
        if (options.songFromMs > 0)
            g.songInMs = std::clamp<qint64>(song.durationMs - std::llround(beats * beatMs), 0,
                                            options.songFromMs);
        for (int i = 0; i <= beats; ++i)
            g.at.push_back(i * beatMs);
        return g;
    }
    const double mean = (song.beatsMs.last() - song.beatsMs.first()) / (have - 1);
    const int wanted = std::max(8, int(std::lround(double(lengthMs) / mean / 4.0)) * 4);
    const int beats = std::min(wanted, have - 1);
    struct Start {
        int beat;
        double score;
    };
    QList<Start> starts;
    const auto level = [&](int from, int to) {
        double s = 0.0;
        for (int i = from; i < to; ++i)
            s += song.loudness.value(i);
        return to > from ? s / (to - from) : 0.0;
    };
    for (int s = song.downbeat % 4; s + beats < have; s += 4)
        starts.push_back(
            {s, level(s + openingBeats, s + beats) - 0.6 * level(s, s + openingBeats)});
    int start = 0;
    if (options.songFromMs >= 0) {
        const auto off = [&](int i) {
            return std::abs(song.beatsMs[i] - double(options.songFromMs));
        };
        for (int i = 1; i + beats < have; ++i)
            if (off(i) < off(start))
                start = i;
    } else if (!starts.isEmpty()) {
        std::stable_sort(starts.begin(), starts.end(),
                         [](const Start &a, const Start &b) { return a.score > b.score; });
        start = starts[best ? 0 : dice.below(std::min<int>(4, int(starts.size())))].beat;
    }
    g.songInMs = std::llround(song.beatsMs[start]);
    for (int i = start; i <= start + beats; ++i)
        g.at.push_back(song.beatsMs[i] - song.beatsMs[start]);
    if (const double usual = level(start, start + beats); usual > 1e-4)
        for (int i = start; i < start + beats; ++i)
            g.loud.push_back(float(song.loudness.value(i) / usual));
    return g;
}

// How long the opening is, as the song is lined up with it.
int openingOf(const Style &style)
{
    int beats = style.order == Style::Order::OneTake ? style.openingBeats : 0;
    for (const Step &s : style.opening)
        beats += s.beats;
    return beats;
}

// A step with its place on the grid.
struct Placed {
    Step step;
    int from = 0;
    int to = 0;        // beats
    int exercise = -1; // Order::Routine's
};

// Order::Routine: which clip each exercise is seen in, and its line of the
// text (-1: none was typed for it).
struct Exercise {
    int source = 0;
    int line = -1;
};
// An exercise gets no fewer beats than this.
constexpr int kLeastExercise = 6;

// The first clip goes with the first line and so on; with more lines than
// clips, each clip holds several exercises, one after the other. As many as
// `most`, the first of them.
QList<Exercise> exercisesOf(const QList<int> &usable, int lines, int most)
{
    QList<Exercise> out;
    const int clips = int(usable.size());
    const int all = std::max(clips, lines);
    for (int i = 0; i < all; ++i)
        out.push_back(
            {usable[lines > clips ? int(qint64(i) * clips / lines) : i], i < lines ? i : -1});
    out.resize(std::min<qsizetype>(out.size(), std::max(1, most)));
    return out;
}

// The mean of `v` over [from, to), as far as it goes; 1 where it doesn't.
double meanOf(const QList<float> &v, int from, int to)
{
    from = std::max(0, from);
    to = std::min(to, int(v.size()));
    return to > from ? std::accumulate(v.begin() + from, v.begin() + to, 0.0) / (to - from) : 1.0;
}

// `exercises`: Order::Routine's, cut down to those there is time for.
QList<Placed> layOut(const Style &style, const Grid &grid, int sources, Dice &dice, bool best,
                     QList<Exercise> &exercises)
{
    const int beats = int(grid.at.size()) - 1;
    QList<Placed> out;
    int at = 0;
    const auto put = [&](Step s, int length) {
        out.push_back({s, at, at + length});
        at += length;
    };
    if (style.order == Style::Order::OneTake) {
        put(style.pattern.first(), beats);
        return out;
    }
    if (style.order == Style::Order::OneEach) {
        // One shot for each source (a lone one: several moments of it),
        // sharing the beats out evenly.
        const int shots = std::clamp(sources == 1 ? beats / 4 : sources, 1, std::max(1, beats / 2));
        for (int i = 0; i < shots; ++i) {
            Step s = style.pattern[i == 0 ? 0 : 1 + (i - 1) % (int(style.pattern.size()) - 1)];
            put(s, beats * (i + 1) / shots - at);
        }
        return out;
    }
    const auto length = [](const QList<Step> &steps) {
        return std::accumulate(steps.begin(), steps.end(), 0,
                               [](int n, const Step &s) { return n + s.beats; });
    };
    // A short video opens and ends quicker.
    const int ends = length(style.opening) + length(style.ending);
    const double squeeze = std::min(1.0, 0.5 * beats / std::max(1, ends));
    const auto squeezed = [&](int n) { return std::max(1, int(std::lround(n * squeeze))); };
    for (const Step &s : style.opening)
        put(s, squeezed(s.beats));
    int ending = 0;
    for (const Step &s : style.ending)
        ending += squeezed(s.beats);
    const int body = beats - ending;
    if (style.order == Style::Order::Routine) {
        // Each its share, on whole bars' halves.
        const int from = at;
        const int n =
            int(std::min<qsizetype>(exercises.size(), std::max(1, (body - from) / kLeastExercise)));
        exercises.resize(n);
        for (Placed &p : out)
            p.exercise = 0;
        for (int e = 0; e < n; ++e) {
            const int end =
                e + 1 == n ? body : from + 2 * int(std::lround((body - from) * (e + 1) / 2.0 / n));
            // Without a line there is nothing to introduce.
            for (qsizetype k = exercises[e].line < 0 ? 1 : 0; at < end; ++k) {
                const Step &s = style.pattern[k % style.pattern.size()];
                if (s.names && k > 0)
                    continue;
                const int left = end - at;
                put(s, left - s.beats < 1 ? left : s.beats);
                out.last().exercise = e;
            }
        }
        for (const Step &s : style.ending) {
            put(s, std::min(squeezed(s.beats), beats - at));
            out.last().exercise = n - 1;
        }
        return out;
    }
    int k = best ? 0 : dice.below(int(style.pattern.size()));
    while (at < body) {
        const Step &s = style.pattern[k++ % style.pattern.size()];
        const int left = body - at;
        // No scrap of a shot before the ending.
        int want = s.beats;
        if (style.followsSong && !s.freeze && !s.ramp && !s.duo) {
            const double level = meanOf(grid.loud, at, at + 4);
            if (level < 0.7)
                want *= 2;
            else if (level > 1.25 && want >= 4 && s.move.isEmpty())
                want /= 2;
        }
        // (A moment of a swim takes a while to see.)
        const int n = left - want < (style.swim ? 4 : 2) ? left : want;
        put(s, n);
    }
    for (const Step &s : style.ending)
        put(s, std::min(squeezed(s.beats), beats - at));
    return out;
}

// The moment looked at nearest `atMs`; `seen`: with a face.
const Source::Face *faceNear(const Source &s, qint64 atMs, bool seen)
{
    const Source::Face *best = nullptr;
    for (const Source::Face &f : s.faces)
        if ((f.seen || !seen) && (!best || std::abs(f.atMs - atMs) < std::abs(best->atMs - atMs)))
            best = &f;
    return best;
}

// A part picked by hand (sliceOf), and one to show in one piece.
bool isPicked(const Source &s) { return !s.parts.isEmpty(); }
bool isWhole(const Source &s) { return isPicked(s) && s.parts.first().whole; }
// ... and one whose view was picked, too.
bool isAimed(const Source &s) { return isPicked(s) && !s.flat && !s.parts.first().looks.isEmpty(); }

// Whether there is a face to turn to in much of `s`.
bool showsFaces(const Source &s)
{
    const auto seen =
        std::count_if(s.faces.begin(), s.faces.end(), [](const Source::Face &f) { return f.seen; });
    return !s.flat && seen > 0 && seen * 4 >= s.faces.size();
}

// The usual direction of its faces.
double faceYaw(const Source &s)
{
    double x = 0.0, y = 0.0;
    for (const Source::Face &f : s.faces)
        if (f.seen) {
            x += std::cos(f.yawDeg * std::numbers::pi / 180.0);
            y += std::sin(f.yawDeg * std::numbers::pi / 180.0);
        }
    return std::atan2(y, x) * 180.0 / std::numbers::pi;
}

// More than a clear bend counts no more: the wildest motion in a clip is
// often the camera or the parked bike being handled, and would win every time.
constexpr float kMostEnergy = 0.7f;
// ... but in a style for training it is all that counts.
constexpr double kRepsCount = 3.0;
// Lights this good (Source::Light::strength) are worth turning to.
constexpr double kLeastLit = 0.1;
// This much later the vehicle has other lights around it.
constexpr double kSameSceneMs = 8000.0;
// How much worse a shot is for being in a scene shown already.
constexpr double kSceneAgain = 2.5;
// How near a shot a look for lights still tells what is in it.
constexpr qint64 kLitNearMs = 1500;
// The same lights a moment later are at most this far from where they were.
constexpr double kSameLightsDeg = 45.0;
// The view turns no faster than this after them, degrees a second.
constexpr double kFollowDegPerSec = 40.0;
// ... and after somebody swimming, more calmly: what is known of where they
// are is rough.
constexpr double kSwimDegPerSec = 25.0;

double apartDeg(const Source::Light &a, const Source::Light &b)
{
    return std::hypot(std::remainder(a.yawDeg - b.yawDeg, 360.0) *
                          std::cos(a.pitchDeg * std::numbers::pi / 180.0),
                      a.pitchDeg - b.pitchDeg);
}

// How good a shot of `l` is: less with the rider in front of them.
double worthOf(const Source &s, const Source::Light &l)
{
    const bool behindRider =
        s.ride && l.pitchDeg < 35.0 &&
        std::abs(std::remainder(l.yawDeg - s.roadYawDeg - 180.0, 360.0)) < 45.0;
    return l.strength * (behindRider ? 0.35 : 1.0);
}

const Source::Light *bestOf(const Source &s, const Source::LightLook &look)
{
    const Source::Light *best = nullptr;
    for (const Source::Light &l : look.seen)
        if (!best || worthOf(s, l) > worthOf(s, *best))
            best = &l;
    return best;
}

// How good the lights to see all through [from, to] of `s` are, with `yawDeg`
// only those a view there has in it: the looks in it taken together, as some
// gone after a moment make a poor shot. None in it: the ones near it.
double litIn(const Source &s, qint64 fromMs, qint64 toMs, std::optional<double> yawDeg)
{
    const auto over = [&](qint64 from, qint64 to) -> std::optional<double> {
        double sum = 0.0;
        int looks = 0;
        const auto first =
            std::lower_bound(s.lights.begin(), s.lights.end(), from,
                             [](const Source::LightLook &l, qint64 ms) { return l.atMs < ms; });
        for (auto look = first; look != s.lights.end() && look->atMs <= to; ++look) {
            double best = 0.0;
            for (const Source::Light &l : look->seen)
                if (!yawDeg)
                    best = std::max(best, worthOf(s, l));
                else if (std::abs(std::remainder(l.yawDeg - *yawDeg, 360.0)) < 50.0)
                    best = std::max(best, l.strength);
            sum += best;
            ++looks;
        }
        return looks ? std::optional(sum / looks) : std::nullopt;
    };
    if (const auto in = over(fromMs, toMs))
        return *in;
    return over(fromMs - kLitNearMs, toMs + kLitNearMs).value_or(0.0);
}

// Whether there are any worth turning to in `s`.
bool showsLights(const Source &s)
{
    return !s.flat &&
           std::any_of(s.lights.begin(), s.lights.end(), [&](const Source::LightLook &look) {
               const Source::Light *l = bestOf(s, look);
               return l && worthOf(s, *l) >= kLeastLit;
           });
}

// Where the lights a shot of [from, to] of a source is turned to are, as it
// goes by them.
class LitPath {
public:
    LitPath(const Source &s, qint64 fromMs, qint64 toMs)
    {
        QList<const Source::LightLook *> looks;
        qsizetype start = -1;
        double most = 0.0;
        for (const Source::LightLook &look : s.lights) {
            if (look.atMs < fromMs - kLitNearMs || look.atMs > toMs + kLitNearMs)
                continue;
            const Source::Light *l = bestOf(s, look);
            if (l && worthOf(s, *l) > most) {
                most = worthOf(s, *l);
                start = looks.size();
            }
            looks.push_back(&look);
        }
        if (most < kLeastLit)
            return;
        const Source::Light first = *bestOf(s, *looks[start]);
        m_points.push_back({looks[start]->atMs, first});
        for (int way : {1, -1}) {
            Source::Light last = first;
            for (qsizetype i = start + way; i >= 0 && i < looks.size(); i += way) {
                const Source::Light *near = nullptr;
                for (const Source::Light &l : looks[i]->seen)
                    if (apartDeg(l, last) < kSameLightsDeg &&
                        (!near || apartDeg(l, last) < apartDeg(*near, last)))
                        near = &l;
                if (!near)
                    break; // gone by
                Source::Light next = *near;
                next.yawDeg = last.yawDeg + std::remainder(next.yawDeg - last.yawDeg, 360.0);
                last = next;
                if (way > 0)
                    m_points.push_back({looks[i]->atMs, next});
                else
                    m_points.prepend({looks[i]->atMs, next});
            }
        }
    }
    bool seen() const { return !m_points.isEmpty(); }
    Source::Light at(double ms) const
    {
        for (qsizetype i = 0; i < m_points.size(); ++i) {
            const Point &b = m_points[i];
            if (ms > double(b.atMs))
                continue;
            if (i == 0)
                return b.light;
            const Point &a = m_points[i - 1];
            const double f = (ms - double(a.atMs)) / double(std::max<qint64>(1, b.atMs - a.atMs));
            const auto mid = [f](double x, double y) { return x + (y - x) * f; };
            return {mid(a.light.yawDeg, b.light.yawDeg), mid(a.light.pitchDeg, b.light.pitchDeg),
                    mid(a.light.strength, b.light.strength),
                    mid(a.light.spreadDeg, b.light.spreadDeg)};
        }
        return m_points.last().light;
    }

private:
    struct Point {
        qint64 atMs;
        Source::Light light;
    };
    QList<Point> m_points;
};

// Where whoever moves in [from, to] of `s` is: the middle of it, by how much
// they do. None in it: at the nearest look.
std::optional<Source::Move> moverIn(const Source &s, qint64 fromMs, qint64 toMs)
{
    if (s.moves.isEmpty())
        return std::nullopt;
    Source::Move sum;
    double east = 0.0, north = 0.0, all = 0.0;
    sum.x = sum.y = 0.0;
    const auto add = [&](const Source::Move &m, double w) {
        all += w;
        sum.x += w * m.x;
        sum.y += w * m.y;
        sum.pitchDeg += w * m.pitchDeg;
        east += w * std::sin(m.yawDeg * std::numbers::pi / 180.0);
        north += w * std::cos(m.yawDeg * std::numbers::pi / 180.0);
    };
    const Source::Move *near = nullptr;
    const qint64 middle = (fromMs + toMs) / 2;
    for (const Source::Move &m : s.moves) {
        if (m.strength <= 0.0)
            continue;
        if (m.atMs >= fromMs && m.atMs <= toMs)
            add(m, m.strength);
        if (!near || std::abs(m.atMs - middle) < std::abs(near->atMs - middle))
            near = &m;
    }
    if (!near)
        return std::nullopt;
    if (all <= 0.0)
        return *near;
    sum.x /= all;
    sum.y /= all;
    sum.pitchDeg /= all;
    sum.yawDeg = std::atan2(east, north) * 180.0 / std::numbers::pi;
    sum.strength = 1.0;
    sum.atMs = middle;
    return sum;
}

// Getting going and pulling up: this much at either end of a long clip.
constexpr qint64 kEndsMs = 25000;
// Setting the camera down and picking it up: at most this much.
constexpr qint64 kHandsMs = 8000;

// What a shot needs of its source.
struct Wanted {
    qint64 spanMs = 0;
    double yawDeg = 0.0;
    bool face = false;
    enum class Lights {
        No,
        InView, // the better for lights in it
        Any     // turned to them, wherever they are
    };
    Lights lights = Lights::No;
    // Looks for somebody at an exercise (Style::training).
    bool reps = false;
    // The part of it raced through first, as long on screen as the rest: 0
    // when it runs at one speed.
    qint64 fastMs = 0;
};

// How much is worth seeing in [from, from + span] of `s`.
class Scores {
public:
    explicit Scores(const Source &s)
        : m_source(s)
        , m_sum(1, 0.0)
    {
        for (float e : s.energy)
            m_sum.push_back(m_sum.back() + std::min(e, kMostEnergy));
    }
    double of(qint64 fromMs, const Wanted &shot) const
    {
        const qint64 spanMs = shot.spanMs;
        const qint64 toMs = fromMs + spanMs;
        for (const Source::Gap &g : m_source.gaps)
            if (g.fromMs < toMs && g.toMs > fromMs)
                return -100.0;
        double score = 0.0;
        if (const int n = int(m_source.energy.size()); n > 0) {
            // What is raced through to a rep doesn't matter as much as the rep.
            const qint64 seenMs = shot.reps ? fromMs + shot.fastMs : fromMs;
            const int a = std::clamp(int(seenMs / kSliceMs), 0, n - 1);
            const int b = std::clamp(int(toMs / kSliceMs), a, n - 1);
            score = (m_sum[b + 1] - m_sum[a]) / (b + 1 - a);
            if (shot.reps)
                score *= kRepsCount;
        }
        for (qint64 m : m_source.marks)
            if (m >= fromMs && m <= toMs) {
                score += 1.5;
                break;
            }
        for (const Source::Dud &d : m_source.duds)
            if (d.atMs >= fromMs - kDudMs && d.atMs <= toMs + kDudMs &&
                std::abs(std::remainder(d.yawDeg - shot.yawDeg, 360.0)) < 60.0)
                score -= 4.0;
        if (shot.lights == Wanted::Lights::Any) {
            const qint64 dropMs = fromMs + shot.fastMs;
            const double rest = litIn(m_source, dropMs, toMs, std::nullopt);
            const double lit = shot.fastMs > 0
                                   ? (litIn(m_source, fromMs, dropMs, std::nullopt) + rest) / 2.0
                                   : rest;
            score += lit < kLeastLit ? -3.0 : 4.0 * lit;
        } else if (shot.lights == Wanted::Lights::InView) {
            score += 2.0 * litIn(m_source, fromMs, toMs, shot.yawDeg);
        }
        if (shot.face)
            if (const Source::Face *f = faceNear(m_source, fromMs + spanMs / 2, false)) {
                const bool close = std::abs(f->atMs - fromMs - spanMs / 2) < kFaceNearMs;
                score += f->seen ? (close ? 2.0 : 1.0) : (close ? -5.0 : -0.5);
            }
        // Picked by hand, both its ends are as good as the rest.
        if (isPicked(m_source))
            return score;
        // Walking away from the camera and back to it.
        if (shot.reps && m_source.durationMs > 12000 &&
            (fromMs < 2500 || toMs > m_source.durationMs - 2500))
            score -= 1.5;
        // Hands on the camera at either end of a clip: for longer in a longer
        // one, set down and picked up with care. All that motion counts as much
        // as a bend does, and a set may start right away.
        const qint64 handsMs =
            shot.reps ? 3000 : std::clamp<qint64>(m_source.durationMs / 12, 3000, kHandsMs);
        if (m_source.durationMs > 15000 &&
            (fromMs < handsMs || toMs > m_source.durationMs - handsMs))
            score -= shot.reps ? 1.0 : 2.0;
        else if (m_source.durationMs > 6 * kEndsMs &&
                 (fromMs < kEndsMs || toMs > m_source.durationMs - kEndsMs))
            score -= 0.5;
        return score;
    }

private:
    const Source &m_source;
    QList<double> m_sum;
};

// How far chance goes in choosing a moment: as much as a gentle bend is worth
// over a straight, so that each style (Dice) takes other good moments of the
// same clips, and none a poor one. It leans to whole stretches of a clip: by
// chance each moment on its own, the same peaks would win with their neighbours.
constexpr double kStyleTaste = 0.7;
constexpr double kSeedTaste = 0.9; // another version's
constexpr qint64 kTasteMs = 10000;

// Where in `s` each of `shots` starts: the best moment for it, clear of the
// others' as long as there is room. `inOrder`: each from its own stretch of
// the clip, so they play as filmed.
QList<qint64> moments(const Source &s, const QList<Wanted> &shots, bool inOrder, Dice &dice,
                      bool best, double *top = nullptr)
{
    const Scores scores(s);
    const int count = int(shots.size());
    QList<qint64> out(count, -1);
    // How long a scene is: longer where a long clip has few shots to give.
    qint64 used = 0;
    for (const Wanted &w : shots)
        used += w.spanMs;
    const double scene =
        std::clamp(0.7 * double(s.durationMs - used) / std::max(1, count), kSameSceneMs, 25000.0);
    // Those turned to lights choose first: there are only so many.
    QList<int> turns(count);
    std::iota(turns.begin(), turns.end(), 0);
    std::stable_partition(turns.begin(), turns.end(),
                          [&](int k) { return shots[k].lights == Wanted::Lights::Any; });
    for (const int k : turns) {
        const qint64 span = shots[k].spanMs;
        const qint64 room = std::max<qint64>(0, s.durationMs - span);
        const qint64 from = inOrder ? room * k / count : 0;
        const qint64 to = inOrder ? std::max(from, room * (k + 1) / count) : room;
        struct Candidate {
            qint64 at;
            double score;
        };
        QList<double> taste;
        for (qint64 at = 0; at <= to; at += kTasteMs)
            taste.push_back((best ? kStyleTaste : kSeedTaste) * dice.unit());
        QList<Candidate> all;
        for (qint64 at = from; at <= to; at += kSliceMs) {
            double score = scores.of(at, shots[k]) + taste[at / kTasteMs] + 0.05 * dice.unit();
            // The same scene again, moments later, only for want of others.
            if (shots[k].lights != Wanted::Lights::No)
                for (int o = 0; o < count; ++o)
                    if (out[o] >= 0) {
                        const qint64 gap =
                            std::max(out[o] - at - span, at - out[o] - shots[o].spanMs);
                        score -= kSceneAgain * std::clamp(1.0 - double(gap) / scene, 0.0, 1.0);
                    }
            all.push_back({at, score});
        }
        // Apart from the others by a share of the clip, by less if that
        // leaves nothing, at last not at all. Lights are seen for a short while,
        // and look different a moment later; a set is short, too.
        double apart = inOrder ? 0.0
                       : shots[k].lights == Wanted::Lights::Any || shots[k].reps
                           ? double(kSliceMs)
                           : double(s.durationMs) / (2.5 * count);
        int pick = -1;
        while (pick < 0) {
            for (int i = 0; i < all.size(); ++i) {
                if (pick >= 0 && all[i].score <= all[pick].score)
                    continue;
                bool clear = true;
                for (int o = 0; clear && o < count; ++o)
                    clear = apart <= 0.0 || out[o] < 0 ||
                            (all[i].at >= out[o] + shots[o].spanMs + apart ||
                             all[i].at + span + apart <= out[o]);
                if (clear)
                    pick = i;
            }
            apart = apart < kSliceMs ? 0.0 : apart / 2.0;
        }
        if (top && k == 0)
            *top = all[pick].score;
        out[k] = all[pick].at;
    }
    return out;
}

// Which source each of `shots` shots shows.
QList<int> cast(const Style &style, const QList<Source> &sources, const QList<int> &usable,
                int shots, qint64 spanMs, Dice &dice, bool best)
{
    QList<int> out;
    const int n = int(usable.size());
    if (style.order != Style::Order::Mixed) {
        // Fewer shots than sources: the ones with the most in them.
        QList<int> kept = usable;
        if (n > shots) {
            QList<std::pair<double, int>> rank;
            for (int i : usable) {
                double top = 0.0;
                // One take: all of it has to be good, and there.
                const bool take = style.order == Style::Order::OneTake;
                const qint64 span = take ? spanMs : 2000;
                moments(sources[i],
                        {{std::min(span, sources[i].durationMs), sources[i].roadYawDeg,
                          showsFaces(sources[i]), Wanted::Lights::No, style.training}},
                        false, dice, best, &top);
                if (take && sources[i].durationMs < span)
                    top -= 5.0 * (1.0 - double(sources[i].durationMs) / double(span));
                if (isPicked(sources[i]))
                    top += 100.0;
                rank.push_back({top, i});
            }
            std::stable_sort(rank.begin(), rank.end(),
                             [](const auto &a, const auto &b) { return a.first > b.first; });
            kept.clear();
            for (int i = 0; i < shots; ++i)
                kept.push_back(rank[i].second);
            std::sort(kept.begin(), kept.end());
        }
        for (int i = 0; i < shots; ++i)
            out.push_back(kept[int(qint64(i) * kept.size() / shots)]);
        return out;
    }
    QList<int> round;
    while (out.size() < shots) {
        if (round.isEmpty()) {
            round = usable;
            // A part all of which has been shown by now has nothing more to give.
            const double each = double(spanMs) / shots;
            round.removeIf([&](int i) {
                return isPicked(sources[i]) && out.contains(i) &&
                       double(out.count(i) + 1) * each > 1.1 * double(sources[i].durationMs);
            });
            if (round.isEmpty())
                round = usable;
            dice.shuffle(round);
            // Too few shots for all of them: the parts picked by hand first.
            if (out.isEmpty() && n > shots)
                std::stable_partition(round.begin(), round.end(),
                                      [&](int i) { return !isPicked(sources[i]); });
            if (round.size() > 1 && !out.isEmpty() && round.last() == out.last())
                round.swapItemsAt(0, round.size() - 1);
        }
        out.push_back(round.takeLast());
    }
    return out;
}

// Makes room among `placed` for the sources to be shown in one piece
// (isWhole), each on the beats nearest its length: a shot of its own in place
// of those there. Which source each shot then shows; -1: any. One there is no
// room for is left out. `from`: how many shots the opening has, that stay.
QList<int> placeWholes(QList<Placed> &placed, const QList<double> &grid,
                       const QList<Source> &sources, const QList<int> &usable, const Style &style,
                       int from)
{
    const bool inOrder = style.order == Style::Order::InOrder;
    // Shorter than this what is left of a shot goes to the next.
    constexpr double kLeastMs = 700.0;
    QList<int> pinned(placed.size(), -1);
    if (placed.isEmpty())
        return pinned;
    const auto ms = [&](int beat) { return grid[beat]; };
    // The last one stays as well, for the end title.
    const int last = int(placed.size()) - 1;
    from = std::clamp(from, inOrder ? 0 : 1, std::max(1, last));
    const double startMs = from <= last ? ms(placed[from].from) : ms(placed.last().to);
    double roomMs = (inOrder ? ms(placed.last().to) : ms(placed.last().from)) - startMs;
    struct Whole {
        int source;
        double lengthMs;
        double before; // its share of the time that is left, up to it
    };
    QList<Whole> wholes;
    double others = 0.0;
    for (int i : usable) {
        const double length = double(sources[i].durationMs);
        if (isWhole(sources[i]) && length <= roomMs + ms(1) - ms(0)) {
            wholes.push_back({i, length, others});
            roomMs = std::max(0.0, roomMs - length);
            if (!inOrder)
                others += 1.0;
        } else if (inOrder) {
            others += 1.0;
        }
    }
    if (!inOrder)
        others += 1.0;
    double doneMs = 0.0, toCome = 0.0;
    for (const Whole &w : wholes)
        toCome += w.lengthMs;
    for (const Whole &w : wholes) {
        const double at =
            startMs + doneMs +
            (others > 0.0 ? roomMs * (w.before + (inOrder ? 0.0 : 1.0)) / others : 0.0);
        doneMs += w.lengthMs;
        toCome -= w.lengthMs;
        // The shot it takes the place of, after the one before it and with
        // time for it and those to come.
        const double latest = ms(placed.last().to) - (ms(1) - ms(0)) / 2.0 - w.lengthMs - toCome;
        int first = -1;
        for (int i = 0; i < placed.size(); ++i)
            if (pinned[i] < 0 && i >= from &&
                std::none_of(
                    pinned.begin() + i, pinned.end(), [](int p) { return p >= 0; }) &&
                (first < 0 ||
                 (ms(placed[i].from) <= latest + 1.0 &&
                  std::abs(ms(placed[i].from) - at) < std::abs(ms(placed[first].from) - at))))
                first = i;
        if (first < 0)
            break;
        const int fromBeat = placed[first].from;
        int to = fromBeat + 1;
        const double endMs = ms(fromBeat) + w.lengthMs;
        while (to < placed.last().to && std::abs(ms(to + 1) - endMs) <= std::abs(ms(to) - endMs))
            ++to;
        if (std::abs(ms(to) - endMs) > 0.2 * w.lengthMs && ms(to) < endMs)
            continue; // the end of the video is too near
        const Placed was = placed[first];
        Placed own;
        own.from = fromBeat;
        own.to = to;
        own.step.cut = was.step.cut;
        own.step.flash = was.step.flash;
        own.step.view = style.lights                    ? View::Lights
                        : style.training                ? View::Mover
                        : showsFaces(sources[w.source]) ? View::Rider
                                                        : View::Road;
        int next = first;
        for (; next < placed.size() && placed[next].from < to; ++next) {
            own.step.caption = own.step.caption || placed[next].step.caption;
            if (own.step.label.isEmpty())
                own.step.label = placed[next].step.label;
        }
        // What is left of the one it ends in.
        const bool rest = placed[next - 1].to > to;
        Placed left = placed[next - 1];
        left.from = to;
        placed.remove(first, next - first);
        pinned.remove(first, next - first);
        placed.insert(first, own);
        pinned.insert(first, w.source);
        if (rest) {
            if (ms(left.to) - ms(to) < kLeastMs && first + 1 < placed.size()) {
                placed[first + 1].from = to;
            } else if (ms(left.to) - ms(to) < kLeastMs) {
                placed[first].to = left.to;
            } else {
                placed.insert(first + 1, left);
                pinned.insert(first + 1, -1);
            }
        }
    }
    return pinned;
}

// The moment of a swim a shot shows, and where in its source it starts.
struct Swum {
    int source = -1; // none left worth showing
    int swim = -1;   // of its `swims`
    qint64 startMs = 0;
};

// Which moments of a swim (Source::swims) `placed` show: the best of the kind
// each asks for, else another kind's; time below follows on from the plunge
// that led there; and nothing twice while there is anything else. `inOrder`:
// the best of them all, as they were filmed. `spans`: how much of its source
// each shot shows, by source, and how much of that goes by before it drops
// from fast to its own speed. Empty when there is no swim.
QList<Swum> castSwim(const QList<Source> &sources, const QList<int> &usable,
                     const QList<Placed> &placed, bool inOrder,
                     const std::function<std::pair<qint64, qint64>(int shot, int source)> &spans,
                     Dice &dice, bool best)
{
    using Kind = Source::Swim::Kind;
    if (std::none_of(usable.begin(), usable.end(),
                     [&](int i) { return !sources[i].swims.isEmpty(); }))
        return {};
    // They are seen to hit the water this long after the drop.
    constexpr qint64 kBeforeSplashMs = 500;
    struct Taken {
        int source;
        qint64 fromMs, toMs;
    };
    QList<Taken> taken;
    const auto isSplash = [](Kind k) { return k == Kind::Jump || k == Kind::Plunge; };
    // How well a moment of kind `k` does for `want`.
    const auto suits = [&](Moment want, Kind k) {
        if (want == Moment::Splash)
            return k == Kind::Jump     ? 0.0
                   : k == Kind::Plunge ? -0.25
                   : k == Kind::Under  ? -1.0
                                       : -1.1;
        if (want == Moment::Plunge)
            return k == Kind::Plunge  ? 0.0
                   : k == Kind::Jump  ? -0.25
                   : k == Kind::Under ? -0.4
                                      : -1.1;
        if (want == Moment::Under)
            return k == Kind::Under ? 0.0 : k == Kind::Plunge ? -0.6 : -1.0;
        return k == Kind::Stroke ? 0.0 : k == Kind::Under ? -0.6 : -0.9;
    };
    QList<Swum> out;
    for (int i = 0; i < placed.size(); ++i) {
        const Moment want = placed[i].step.moment;
        if (want == Moment::Again && i > 0 && out[i - 1].source >= 0 && !inOrder) {
            const Swum &before = out[i - 1];
            const Source &s = sources[before.source];
            if (isSplash(s.swims[before.swim].kind)) {
                const qint64 span = spans(i, before.source).first;
                Swum again = before;
                again.startMs = std::clamp<qint64>(s.swims[before.swim].atMs - span * 2 / 5, 0,
                                                   std::max<qint64>(0, s.durationMs - span));
                out.push_back(again);
                continue;
            }
        }
        Swum pick;
        double top = 0.0;
        for (int source : usable) {
            const Source &s = sources[source];
            const auto [span, fast] = spans(i, source);
            const qint64 room = std::max<qint64>(0, s.durationMs - span);
            for (int k = 0; k < s.swims.size(); ++k) {
                const Source::Swim &m = s.swims[k];
                const double taste = (best ? 0.15 : 0.6) * dice.unit();
                // A long one has several shots in it, one after the other.
                const int parts =
                    isSplash(m.kind) ? 1 : 1 + int(std::max<qint64>(0, m.spanMs - span) / span);
                for (int part = 0; part < parts; ++part) {
                    qint64 at =
                        isSplash(m.kind)
                            ? m.atMs - (fast > 0 ? fast + kBeforeSplashMs
                                                 : std::min<qint64>(span * 9 / 20, 1500))
                            : m.atMs + part * span + std::min<qint64>(0, (m.spanMs - span) / 2);
                    at = std::clamp<qint64>(at, 0, room);
                    double score = m.strength + suits(want, m.kind) + taste - 0.05 * part;
                    for (const Source::Gap &g : s.gaps)
                        if (g.fromMs < at + span && g.toMs > at)
                            score -= 100.0;
                    double again = 0.0;
                    for (const Taken &t : taken)
                        if (t.source == source)
                            again += double(std::max<qint64>(0, std::min(at + span, t.toMs) -
                                                                    std::max(at, t.fromMs))) /
                                     double(span);
                    score -= 2.5 * std::min(1.0, again);
                    if (!inOrder && i > 0 && out[i - 1].source == source) {
                        const Swum &before = out[i - 1];
                        const qint64 since = m.atMs - s.swims[before.swim].atMs;
                        const bool on = m.kind == Kind::Under && since >= 0 && since < 4000 &&
                                        s.swims[before.swim].kind == Kind::Plunge;
                        score += on ? 0.5 : usable.size() > 1 ? -0.15 : 0.0;
                    }
                    if (pick.source < 0 || score > top) {
                        top = score;
                        pick = {source, k, at};
                    }
                }
            }
        }
        out.push_back(pick);
        const qint64 span = spans(i, pick.source).first;
        taken.push_back({pick.source, pick.startMs, pick.startMs + span});
    }
    if (inOrder)
        std::stable_sort(out.begin(), out.end(), [](const Swum &a, const Swum &b) {
            return std::pair(a.source, a.startMs) < std::pair(b.source, b.startMs);
        });
    return out;
}

// Where they are as a shot of a moment of a swim goes by.
Source::Light swimmerAt(const Source::Swim &swim, double ms)
{
    const auto light = [](double yaw, double pitch) { return Source::Light{yaw, pitch, 0.0, 0.0}; };
    double yaw = 0.0, last = 0.0;
    for (qsizetype i = 0; i < swim.spots.size(); ++i) {
        const Source::Swim::Spot &b = swim.spots[i];
        const double turned = i ? last + std::remainder(b.yawDeg - last, 360.0) : b.yawDeg;
        if (ms <= double(b.atMs)) {
            if (i == 0)
                return light(turned, b.pitchDeg);
            const Source::Swim::Spot &a = swim.spots[i - 1];
            const double f = (ms - double(a.atMs)) / double(std::max<qint64>(1, b.atMs - a.atMs));
            return light(last + (turned - last) * f, a.pitchDeg + (b.pitchDeg - a.pitchDeg) * f);
        }
        yaw = last = turned;
    }
    return light(yaw, swim.spots.isEmpty() ? 0.0 : swim.spots.last().pitchDeg);
}

// ... for a style made for lights: the clips by the scenes with lights in
// them, the best first, each scene of a clip worth less than the one before so
// that a long video goes round all of them; and no two shots of one clip in a
// row if there is another. Empty when hardly any lights were seen.
QList<int> castByLights(const QList<Source> &sources, const QList<int> &usable, int shots,
                        Dice &dice, bool best)
{
    struct Clip {
        int source;
        QList<double> scenes; // what each is worth, the best first
        int shots = 0;
    };
    QList<Clip> lit;
    double top = 0.0;
    for (int i : usable) {
        struct Moment {
            qint64 atMs;
            double worth;
        };
        QList<Moment> all, kept;
        for (const Source::LightLook &look : sources[i].lights)
            if (const Source::Light *l = bestOf(sources[i], look))
                if (const double w = worthOf(sources[i], *l); w >= kLeastLit)
                    all.push_back({look.atMs, w});
        std::stable_sort(all.begin(), all.end(),
                         [](const Moment &a, const Moment &b) { return a.worth > b.worth; });
        for (const Moment &m : all)
            if (std::none_of(kept.begin(), kept.end(), [&](const Moment &k) {
                    return double(std::abs(k.atMs - m.atMs)) < kSameSceneMs;
                }))
                kept.push_back(m);
        Clip c{i, {}};
        for (const Moment &m : kept)
            c.scenes.push_back(m.worth * (1.0 + (best ? 0.15 : 0.5) * dice.unit()));
        std::sort(c.scenes.begin(), c.scenes.end(), std::greater<>());
        if (!c.scenes.isEmpty()) {
            top = std::max(top, c.scenes.first());
            lit.push_back(c);
        }
    }
    if (lit.isEmpty())
        return {};
    // Next to a sky full of lights a street lamp is nothing: the best clips
    // only, two at least, and more of them the more shots there are to fill.
    std::stable_sort(lit.begin(), lit.end(), [](const Clip &a, const Clip &b) {
        return a.scenes.first() > b.scenes.first();
    });
    constexpr double kNearBest = 0.35;
    constexpr int kShotsEach = 4;
    const qsizetype enough = std::max<qsizetype>(2, (shots + kShotsEach - 1) / kShotsEach);
    for (qsizetype i = lit.size() - 1; i >= enough; --i)
        if (lit[i].scenes.first() < kNearBest * top)
            lit.removeAt(i);
    constexpr double kNextScene = 0.8; // what a clip's next is worth to its last
    constexpr double kSeenScene = 0.2; // ... with all of its scenes shown
    for (int given = 0; given < shots; ++given) {
        Clip *pick = nullptr;
        double most = 0.0;
        for (Clip &c : lit) {
            const bool fresh = c.shots < c.scenes.size();
            const double worth = (fresh ? c.scenes[c.shots] : kSeenScene * c.scenes.last()) *
                                 std::pow(kNextScene, c.shots);
            if (!pick || worth > most) {
                pick = &c;
                most = worth;
            }
        }
        ++pick->shots;
    }
    QHash<int, int> left;
    QList<int> from;
    for (const Clip &c : lit) {
        left[c.source] = c.shots;
        from.push_back(c.source);
    }
    QList<int> out;
    while (out.size() < shots) {
        int pick = -1;
        double top = 0.0;
        for (int i : from) {
            if (left[i] <= 0 || (!out.isEmpty() && out.last() == i))
                continue;
            const double v = left[i] + 0.9 * dice.unit();
            if (pick < 0 || v > top) {
                pick = i;
                top = v;
            }
        }
        if (pick < 0)
            pick = out.last(); // only its own are left
        --left[pick];
        out.push_back(pick);
    }
    return out;
}

MoveKey viewKey(double sec, double zoom = 1.0, double yaw = 0.0, Ease ease = Ease::Linear)
{
    MoveKey k;
    k.sec = sec;
    k.zoom = zoom;
    k.yawDeg = yaw;
    k.ease = ease;
    return k;
}

// The least a move can take before it is only a jolt.
double leastSec(const QString &move)
{
    if (move == id("barrel-roll") || move == id("crash-zoom"))
        return 0.8;
    if (move == id("push-in"))
        return 1.0;
    if (move == id("planet-spin"))
        return 3.0;
    return 1.6;
}

// The view over a shot `sec` long: its move, or a slow drift.
QList<MoveKey> bodyKeys(const QString &move, double sec, bool closing)
{
    // The move as the Templates tab has it, squeezed into a few beats, only jolts.
    if (move == id("crash-zoom") && sec >= leastSec(move)) {
        const double in = std::max(0.5, 0.4 * sec);
        return {viewKey(0.0, 1.05, 0.0, Ease::In), viewKey(in / 2.0, 0.84, 0.0, Ease::Out),
                viewKey(in, 0.64), viewKey(sec, 0.58)};
    }
    const templates::Move *m = move.isEmpty() ? nullptr : templates::findMove(move);
    if (!m || sec < leastSec(move))
        return {viewKey(0.0, closing ? 1.0 : 0.9), viewKey(sec, closing ? 0.9 : 1.0)};
    QList<MoveKey> keys = m->keys;
    for (MoveKey &k : keys)
        k.sec *= sec / m->seconds();
    return keys;
}

// The view shaking at a shot's start, dying away. Over its first keys.
void shake(QList<MoveKey> &keys, double side)
{
    constexpr double kStep = 0.045;
    constexpr int kSteps = 8;
    if (keys.size() < 2 || keys[0].shape != MoveKey::Shape::View ||
        keys[1].shape != MoveKey::Shape::View || keys[1].sec < kStep * (kSteps + 1))
        return;
    const MoveKey a = keys[0], b = keys[1];
    QList<MoveKey> out;
    for (int i = 0; i <= kSteps; ++i) {
        const double t = i * kStep, f = t / b.sec;
        const double much = double(kSteps - i) / kSteps * (i % 2 ? -side : side);
        const auto mid = [f](double x, double y) { return x + (y - x) * f; };
        MoveKey k = a;
        k.sec = t;
        k.ease = Ease::Linear;
        k.yawDeg = mid(a.yawDeg, b.yawDeg) + 2.2 * much;
        k.pitchDeg = mid(a.pitchDeg, b.pitchDeg) + (i % 4 < 2 ? 2.6 : -2.6) * std::abs(much);
        k.rollDeg = mid(a.rollDeg, b.rollDeg) + 3.0 * much;
        // It also starts closer, and falls back.
        k.zoom = mid(a.zoom, b.zoom) * (1.0 - 0.07 * std::abs(much));
        out.push_back(k);
    }
    keys = out + keys.mid(1);
}

// `keys` turned after lights: `offset` tells how far from the shot's view
// they are at a second of it.
void follow(QList<MoveKey> &keys, const std::function<Source::Light(double)> &offset)
{
    constexpr double kEvery = 0.5;
    QList<MoveKey> out;
    for (qsizetype i = 0; i < keys.size(); ++i) {
        out.push_back(keys[i]);
        if (i + 1 == keys.size())
            break;
        const MoveKey &a = keys[i], &b = keys[i + 1];
        if (a.ease != Ease::Linear || a.shape != MoveKey::Shape::View ||
            b.shape != MoveKey::Shape::View)
            continue;
        const int parts = std::max(1, int(std::lround((b.sec - a.sec) / kEvery)));
        for (int k = 1; k < parts; ++k) {
            const double f = double(k) / parts;
            const auto mid = [f](double x, double y) { return x + (y - x) * f; };
            MoveKey m = a;
            m.sec = mid(a.sec, b.sec);
            m.yawDeg = mid(a.yawDeg, b.yawDeg);
            m.pitchDeg = mid(a.pitchDeg, b.pitchDeg);
            m.rollDeg = mid(a.rollDeg, b.rollDeg);
            m.zoom = mid(a.zoom, b.zoom);
            out.push_back(m);
        }
    }
    for (MoveKey &k : out)
        if (k.shape == MoveKey::Shape::View) {
            const Source::Light o = offset(k.sec);
            k.yawDeg += o.yawDeg;
            k.pitchDeg += o.pitchDeg;
        }
    keys = out;
}

// The view jumping closer by `much` at each of `atSec` and easing back, on
// top of `keys`. Not inside a swing or a planet.
void pulse(QList<MoveKey> &keys, const QList<double> &atSec, double much)
{
    constexpr double kIn = 0.09, kBack = 0.36;
    QList<MoveKey> out;
    qsizetype beat = 0;
    for (qsizetype i = 0; i < keys.size(); ++i) {
        out.push_back(keys[i]);
        if (i + 1 == keys.size())
            break;
        const MoveKey &a = keys[i], &b = keys[i + 1];
        const bool plain = a.ease == Ease::Linear && a.shape == MoveKey::Shape::View &&
                           b.shape == MoveKey::Shape::View;
        const auto between = [&](double sec, double zoom) {
            const double f = (sec - a.sec) / (b.sec - a.sec);
            const auto mid = [f](double x, double y) { return x + (y - x) * f; };
            MoveKey k = a;
            k.sec = sec;
            k.yawDeg = mid(a.yawDeg, b.yawDeg);
            k.pitchDeg = mid(a.pitchDeg, b.pitchDeg);
            k.rollDeg = mid(a.rollDeg, b.rollDeg);
            k.zoom = mid(a.zoom, b.zoom) * zoom;
            return k;
        };
        for (; beat < atSec.size() && atSec[beat] < b.sec; ++beat) {
            const double at = atSec[beat];
            const double next = beat + 1 < atSec.size() ? atSec[beat + 1] - kIn : b.sec;
            const double back = std::min(at + kBack, next - 0.01);
            if (!plain || at - kIn <= a.sec + 0.01 || back >= b.sec - 0.01 || back <= at)
                continue;
            out.push_back(between(at - kIn, 1.0));
            out.push_back(between(at, 1.0 - much));
            out.push_back(between(back, 1.0));
        }
    }
    keys = out;
}

// `text` broken into lines of about `width` letters.
QString wrapped(const QString &text, int width)
{
    QString out;
    int line = 0;
    for (const QString &w : text.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!out.isEmpty()) {
            const bool more = line + 1 + int(w.size()) <= width;
            out += QLatin1Char(more ? ' ' : '\n');
            line = more ? line + 1 : 0;
        }
        out += w;
        line += int(w.size());
    }
    return out;
}

// The swing into (or out of) a shot at a cut.
void swing(QList<MoveKey> &keys, Cut cut, double side, bool in)
{
    if (cut != Cut::Whip && cut != Cut::Punch)
        return;
    const MoveKey edge = in ? keys.first() : keys.last();
    if (edge.shape != MoveKey::Shape::View)
        return;
    const double length = keys.last().sec;
    const double part = std::min(cut == Cut::Whip ? kWhipSec : kPunchSec, length * 0.35);
    for (MoveKey &k : keys)
        k.sec = (in ? part : 0.0) + k.sec * (length - part) / length;
    MoveKey k = edge;
    k.sec = in ? 0.0 : length;
    if (cut == Cut::Whip)
        k.yawDeg += (in ? -75.0 : 75.0) * side;
    else
        k.zoom *= in ? 1.2 : 0.78;
    if (in) {
        k.ease = Ease::Out;
        keys.prepend(k);
    } else {
        keys.last().ease = Ease::In;
        keys.append(k);
    }
}

} // namespace

std::optional<double> riderYawDeg(const Source &source)
{
    constexpr double kSameWayDeg = 25.0;
    if (!showsFaces(source))
        return std::nullopt;
    const double yaw = faceYaw(source);
    const auto seen = std::count_if(source.faces.begin(), source.faces.end(),
                                    [](const Source::Face &f) { return f.seen; });
    const auto same =
        std::count_if(source.faces.begin(), source.faces.end(), [&](const Source::Face &f) {
            return f.seen && std::abs(std::remainder(f.yawDeg - yaw, 360.0)) < kSameWayDeg;
        });
    return same >= 3 && same * 5 >= seen * 4 ? std::optional(yaw) : std::nullopt;
}

QList<float> energyOf(const MotionTelemetry &motion, qint64 durationMs)
{
    QList<float> out;
    if (motion.isEmpty())
        return out;
    constexpr int kSamples = 5;
    for (qint64 at = 0; at < durationMs; at += kSliceMs) {
        double sum = 0.0, most = 0.0, leanLo = 1e9, leanHi = -1e9;
        int n = 0;
        for (int i = 0; i < kSamples; ++i) {
            const auto v = motion.at(double(at) + double(kSliceMs) * i / kSamples);
            if (!v)
                continue;
            const double g = std::hypot(v->lateralG, v->forwardG);
            sum += std::abs(v->leanDeg) / 15.0 + g / 0.25;
            most = std::max(most, g);
            leanLo = std::min(leanLo, v->leanDeg);
            leanHi = std::max(leanHi, v->leanDeg);
            ++n;
        }
        const bool still = n > 0 && most < 0.015 && leanHi - leanLo < 0.15;
        out.push_back(n == 0 ? 0.0f : still ? -1.0f : float(std::min(3.0, sum / n)));
    }
    return out;
}

QList<float> energyOf(const QList<Source::Move> &moves, qint64 durationMs)
{
    // Between two reps somebody stands still for a moment: that is no rest.
    constexpr qint64 kSetMs = 1000;
    constexpr double kRest = 0.2;
    QList<float> out;
    if (moves.isEmpty())
        return out;
    qsizetype first = 0;
    for (qint64 at = 0; at < durationMs; at += kSliceMs) {
        const qint64 middle = at + kSliceMs / 2;
        while (first < moves.size() && moves[first].atMs < middle - kSetMs)
            ++first;
        double sum = 0.0;
        int n = 0;
        for (qsizetype i = first; i < moves.size() && moves[i].atMs <= middle + kSetMs; ++i, ++n)
            sum += moves[i].strength;
        if (n == 0) // looked at less often: the nearer of the two about it
            sum = (first >= moves.size() || (first > 0 && middle - moves[first - 1].atMs <
                                                              moves[first].atMs - middle)
                       ? moves[first - 1]
                       : moves[first])
                      .strength;
        const double much = sum / std::max(1, n);
        out.push_back(much < kRest ? -0.5f : float(much));
    }
    return out;
}

const QList<Cutout> &cutouts()
{
    using Move = title::Cover::Move;
    static const QList<Cutout> list = {
        {id(kCutoutDesign),
         tr("Video in the letters"),
         tr("Black, with the video showing through the words, one after the other on the beat."),
         id("Anton"),
         Move::None,
         {0x000000}},
        {id("cutout-through"),
         tr("Video in the letters: fly through"),
         tr("The words one after the other, and the view flies through the last one into the "
            "video."),
         id("Anton"),
         Move::Through,
         {0x000000}},
        {id("cutout-split"),
         tr("Video in the letters: split"),
         tr("The title fills the frame, then tears in two and opens on the video."),
         id("Abril Fatface"),
         Move::Split,
         {0x0c0c10}},
        {id("cutout-wall"),
         tr("Video in the letters: wall"),
         tr("Rows of the title over the whole frame, running past each other."),
         id("Anton"),
         Move::Wall,
         {0x000000}},
        {id("cutout-colour"),
         tr("Video in the letters: colour"),
         tr("Each word down the whole frame, cut out of another bright colour."),
         id("Anton"),
         Move::Stack,
         {0xffd400, 0xff3b30, 0x18c8ff, 0xf5f2ea, 0xff3fa4}},
        {id("cutout-paper"),
         tr("Video in the letters: magazine"),
         tr("Each word down the whole frame in a magazine's fat serifs, cut out of cream paper."),
         id("Abril Fatface"),
         Move::Stack,
         {0xf3ecdf}},
    };
    return list;
}

const Cutout *findCutout(const QString &cutoutId)
{
    for (const Cutout &c : cutouts())
        if (c.id == cutoutId)
            return &c;
    return nullptr;
}

const QList<Style> &styles()
{
    static const QList<Style> list = makeStyles();
    return list;
}

const Style *findStyle(const QString &styleId)
{
    for (const Style &s : styles())
        if (s.id == styleId)
            return &s;
    return nullptr;
}

qint64 songStart(const Song &song, const Options &options)
{
    const Style *style = findStyle(options.style);
    if (!style)
        return 0;
    Dice dice(options.seed, style->id); // as plan() sets out
    return gridFor(song, style->beatMs, options, openingOf(*style), dice, options.seed == 0)
        .songInMs;
}

// plan(), each source one clip: a part picked by hand has become one (sliceOf).
static Plan planOver(const QList<Source> &sources, const Song &song, const Options &options)
{
    Plan out;
    const Style *found = findStyle(options.style);
    const Style &style = found ? *found : styles().first();
    QList<int> usable;
    for (int i = 0; i < sources.size(); ++i)
        if (sources[i].durationMs >= kMinSourceMs)
            usable.push_back(i);
    if (usable.isEmpty())
        return out;
    if (style.ridesFirst) {
        // Two rides are enough to do without what was filmed by hand.
        QList<int> rides;
        std::copy_if(usable.begin(), usable.end(), std::back_inserter(rides),
                     [&](int i) { return sources[i].ride && !isPicked(sources[i]); });
        if (rides.size() >= (style.order == Style::Order::OneTake ? 1 : 2))
            usable.removeIf([&](int i) { return !sources[i].ride && !isPicked(sources[i]); });
    }
    Dice dice(options.seed, style.id);
    const bool best = options.seed == 0;

    const bool oneTake = style.order == Style::Order::OneTake;
    const int openingBeats = openingOf(style);
    const Grid grid = gridFor(song, style.beatMs, options, openingBeats, dice, best);
    out.songInMs = grid.songInMs;
    out.lengthMs = std::llround(grid.at.last());
    const auto ms = [&](int beat) { return grid.at[std::clamp<int>(beat, 0, grid.at.size() - 1)]; };
    const bool routine = style.order == Style::Order::Routine;
    QList<Exercise> exercises =
        routine ? exercisesOf(usable, int(options.words.lines.size()), 1000) : QList<Exercise>{};
    QList<Placed> placed = layOut(style, grid, int(usable.size()), dice, best, exercises);
    const bool byShot = style.order == Style::Order::Mixed || style.order == Style::Order::InOrder;
    const QList<int> pinned =
        byShot ? placeWholes(placed, grid.at, sources, usable, style, int(style.opening.size()))
               : QList<int>(placed.size(), -1);
    // The shots left to fill, and what with: in the order they were filmed,
    // between two in one piece what was filmed between those.
    struct Fill {
        QList<int> shots;
        QList<int> from;
    };
    QList<Fill> fills;
    {
        QList<int> rest;
        std::copy_if(usable.begin(), usable.end(), std::back_inserter(rest),
                     [&](int i) { return !pinned.contains(i); });
        if (rest.isEmpty())
            rest = usable;
        int after = -1;
        Fill now;
        const auto close = [&](int before) {
            if (style.order == Style::Order::InOrder) {
                std::copy_if(rest.begin(), rest.end(), std::back_inserter(now.from),
                             [&](int i) { return i > after && i < before; });
                if (now.from.isEmpty())
                    now.from = {after >= 0 ? after : before};
            }
            if (!now.shots.isEmpty())
                fills.push_back(now);
            now = {};
            after = before;
        };
        for (int i = 0; i < placed.size(); ++i) {
            if (pinned[i] < 0)
                now.shots.push_back(i);
            else if (style.order == Style::Order::InOrder)
                close(pinned[i]);
        }
        if (style.order != Style::Order::InOrder)
            now.from = rest;
        close(int(sources.size()));
    }
    QList<int> casting;
    if (routine)
        for (const Placed &p : placed)
            casting.push_back(exercises[p.exercise].source);
    if (style.order == Style::Order::Pairs) {
        // Each turn from after to before goes on to another pair.
        QList<int> turn;
        for (int i = 0, n = 0; i < placed.size(); ++i) {
            n += i > 0 && placed[i - 1].step.after && !placed[i].step.after;
            turn.push_back(n);
        }
        const int pairs = std::max(1, int(usable.size()) / 2);
        for (int i = 0; i < placed.size(); ++i) {
            const int pair = int(qint64(turn[i]) * pairs / (turn.last() + 1));
            casting.push_back(usable[std::min(int(usable.size()) - 1,
                                              2 * pair + (placed[i].step.after ? 1 : 0))]);
        }
    }
    if (casting.isEmpty()) {
        casting = pinned;
        for (const Fill &f : fills) {
            const int shots = int(f.shots.size());
            QList<int> got;
            if (style.lights && style.order == Style::Order::Mixed)
                got = castByLights(sources, f.from, shots, dice, best);
            if (got.isEmpty()) {
                qint64 spanMs = 0;
                for (int i : f.shots)
                    spanMs += std::llround(ms(placed[i].to) - ms(placed[i].from));
                got = cast(style, sources, f.from, shots, spanMs, dice, best);
            }
            for (int k = 0; k < shots; ++k)
                casting[f.shots[k]] = got[k];
        }
    }
    // Whether source `s` is long enough for shot `i`.
    const auto lasts = [&](int s, int i) {
        const double needMs = (ms(placed[i].to) - ms(placed[i].from)) * placed[i].step.speed;
        return double(sources[s].durationMs) >= 0.95 * needMs;
    };
    // The parts picked by hand are all there: one still missing takes the shot
    // that is missed least. The shots it took.
    const auto seeAll = [&] {
        QList<int> took;
        for (const Fill &f : fills)
            for (int s : f.from) {
                if (!isPicked(sources[s]) || casting.contains(s))
                    continue;
                int at = -1;
                double least = 0.0;
                for (int i : f.shots) {
                    const int now = casting[i];
                    const auto shown = casting.count(now);
                    if (isPicked(sources[now]) && shown < 2)
                        continue;
                    const bool beside = (i > 0 && casting[i - 1] == s) ||
                                        (i + 1 < casting.size() && casting[i + 1] == s);
                    const double cost = (isPicked(sources[now]) ? 2.0 : 0.0) +
                                        (lasts(s, i) ? 0.0 : 3.0) + (beside ? 1.0 : 0.0) -
                                        0.1 * double(shown);
                    if (at < 0 || cost < least) {
                        at = i;
                        least = cost;
                    }
                }
                if (at >= 0) {
                    casting[at] = s;
                    took.push_back(at);
                }
            }
        return took;
    };
    if (style.order == Style::Order::Mixed) {
        seeAll();
        // A short part goes where a short shot is.
        for (int i = 0; i < placed.size(); ++i)
            if (pinned[i] < 0 && isPicked(sources[casting[i]]) && !lasts(casting[i], i))
                for (int j = 0; j < placed.size(); ++j)
                    if (j != i && pinned[j] < 0 && lasts(casting[j], i) && lasts(casting[i], j)) {
                        std::swap(casting[i], casting[j]);
                        break;
                    }
    }

    // Shots of a face go to the clips with one, and there take the place of
    // some looks to the side.
    QList<View> views;
    for (const Placed &p : placed)
        views.push_back(isAimed(sources[casting[views.size()]]) ? View::Road : p.step.view);
    const auto wantsFace = [&](int i) {
        return views[i] == View::Rider || placed[i].step.inset || placed[i].step.duo;
    };
    const auto shows = [&](int i) { return showsFaces(sources[casting[i]]); };
    const int count = int(placed.size());
    if (style.order == Style::Order::Mixed && !style.lights && !style.swim)
        for (int i = 0; i < count; ++i) {
            if (!wantsFace(i) || shows(i) || pinned[i] >= 0)
                continue;
            // Neither ends up beside another shot of its clip.
            const auto alone = [&](int at, int source, int other) {
                for (int n : {at - 1, at + 1})
                    if (n >= 0 && n < count && n != other && casting[n] == source)
                        return false;
                return true;
            };
            int with = -1;
            for (int j = 0; j < count; ++j)
                if (!wantsFace(j) && shows(j) && pinned[j] < 0 && alone(i, casting[j], j) &&
                    alone(j, casting[i], i) && (with < 0 || std::abs(j - i) < std::abs(with - i)))
                    with = j;
            if (with >= 0)
                std::swap(casting[i], casting[with]);
        }
    for (int i = 0; i < count; ++i)
        if (!style.lights && views[i] == View::Side && shows(i) && placed[i].step.move.isEmpty() &&
            placed[i].step.speed <= 2.0 && (i == 0 || views[i - 1] != View::Rider) &&
            (i + 1 == count || views[i + 1] != View::Rider))
            views[i] = View::Rider;
    for (int i = 0; i < count; ++i)
        if (views[i] == View::Lights && !showsLights(sources[casting[i]]))
            views[i] = View::Road;

    // The speed each runs at: slow motion only where the clip has the frames
    // for it, and nothing longer than the clip.
    struct Run {
        double first = 1.0, second = 1.0; // a ramp's two speeds
        int middle = 0;                   // the beat it drops on
        qint64 spanMs = 0;
    };
    const auto runOf = [&](int i, int source) {
        const Placed &p = placed[i];
        const Source &src = sources[source];
        Run r;
        r.first = r.second =
            p.step.speed < 1.0 && src.fps * p.step.speed < kMinSlowFps ? 1.0 : p.step.speed;
        r.middle = p.to;
        if (pinned[i] >= 0) {
            // All of it, to the beat: a touch faster or slower than it was.
            r.first = r.second = double(src.durationMs) / (ms(p.to) - ms(p.from));
            r.spanMs = src.durationMs;
            return r;
        }
        if (p.step.ramp && p.to - p.from >= 2) {
            r.middle = (p.from + p.to) / 2;
            r.first = 4.0;
            // Not much happens before a jump, and a lot after it.
            if (style.swim) {
                r.middle = p.from + std::max(1, (p.to - p.from) / 3);
                r.first = 2.0;
            }
        }
        if (p.step.freeze && p.to - p.from >= 2) {
            r.middle = (p.from + p.to) / 2;
            r.second = ClipItem::kMinSpeed;
        }
        const double need =
            (ms(r.middle) - ms(p.from)) * r.first + (ms(p.to) - ms(r.middle)) * r.second;
        const double fit = std::min(1.0, double(src.durationMs) / need);
        r.first *= fit;
        r.second = std::max(ClipItem::kMinSpeed, r.second * fit);
        r.spanMs = std::llround(need * fit);
        return r;
    };
    const auto fastOf = [&](int i, const Run &r) {
        return std::llround((ms(r.middle) - ms(placed[i].from)) * r.first *
                            (r.middle < placed[i].to ? 1.0 : 0.0));
    };
    QList<Swum> swum(placed.size()); // without a source: not by a swim's moment
    if (style.swim) {
        const bool inOrder = style.order == Style::Order::InOrder;
        for (const Fill &f : fills) {
            QList<Placed> own;
            for (int i : f.shots)
                own.push_back(placed[i]);
            const QList<Swum> got = castSwim(
                sources, f.from, own, inOrder,
                [&](int k, int source) {
                    const Run r = runOf(f.shots[k], source);
                    return std::pair<qint64, qint64>(r.spanMs, fastOf(f.shots[k], r));
                },
                dice, best);
            for (int k = 0; k < got.size(); ++k) {
                swum[f.shots[k]] = got[k];
                casting[f.shots[k]] = got[k].source;
            }
        }
        // The best moment of a part picked by hand, if it has any.
        const auto bestIn = [&](int i) {
            const Source &s = sources[casting[i]];
            swum[i] = {};
            const auto top =
                std::max_element(s.swims.begin(), s.swims.end(), [](const auto &a, const auto &b) {
                    return a.strength < b.strength;
                });
            if (top == s.swims.end())
                return;
            const bool splash =
                top->kind == Source::Swim::Kind::Jump || top->kind == Source::Swim::Kind::Plunge;
            const qint64 span = runOf(i, casting[i]).spanMs;
            swum[i] = {casting[i], int(top - s.swims.begin()),
                       std::clamp<qint64>(top->atMs - (splash ? span * 9 / 20 : 0), 0,
                                          std::max<qint64>(0, s.durationMs - span))};
        };
        for (int i : seeAll())
            bestIn(i);
        for (int i = 0; i < pinned.size(); ++i)
            if (pinned[i] >= 0)
                bestIn(i);
        if (inOrder)
            for (const Fill &f : fills) {
                QList<std::pair<int, Swum>> all;
                for (int i : f.shots)
                    all.push_back({casting[i], swum[i]});
                std::stable_sort(all.begin(), all.end(), [](const auto &a, const auto &b) {
                    return std::pair(a.first, a.second.startMs) <
                           std::pair(b.first, b.second.startMs);
                });
                for (int k = 0; k < all.size(); ++k)
                    std::tie(casting[f.shots[k]], swum[f.shots[k]]) = all[k];
            }
    }
    QList<Run> runs;
    for (int i = 0; i < placed.size(); ++i)
        runs.push_back(runOf(i, casting[i]));

    // What each looks at, a Side shot to one side and the next to the other.
    double side = best || dice.unit() < 0.5 ? 1.0 : -1.0;
    QList<double> yaws;
    for (int i = 0; i < placed.size(); ++i) {
        double yaw = sources[casting[i]].roadYawDeg;
        if (views[i] == View::Rider) {
            yaw = shows(i) ? faceYaw(sources[casting[i]]) : yaw + 180.0;
        } else if (views[i] == View::Side) {
            yaw += 75.0 * side;
            side = -side;
        }
        yaws.push_back(yaw);
    }

    // Each source's moments for its shots: a routine's best ones, but a clip
    // with several exercises in it as they come.
    const auto inOrder = [&](int source) {
        if (!routine)
            return style.order != Style::Order::Mixed;
        return std::count_if(exercises.begin(), exercises.end(),
                             [&](const Exercise &e) { return e.source == source; }) > 1;
    };
    QList<qint64> starts(placed.size(), 0);
    for (int source : usable) {
        QList<int> shots;
        QList<Wanted> wanted;
        for (int i = 0; i < placed.size(); ++i)
            if (casting[i] == source) {
                shots.push_back(i);
                wanted.push_back({runs[i].spanMs, yaws[i], (oneTake || wantsFace(i)) && shows(i),
                                  views[i] == View::Lights ? Wanted::Lights::Any
                                  : style.lights           ? Wanted::Lights::InView
                                                           : Wanted::Lights::No,
                                  style.training, fastOf(i, runs[i])});
            }
        const QList<qint64> at = moments(sources[source], wanted, inOrder(source), dice, best);
        for (int k = 0; k < shots.size(); ++k)
            starts[shots[k]] = at[k];
    }
    for (int i = 0; i < swum.size(); ++i)
        if (swum[i].source >= 0)
            starts[i] =
                std::min(swum[i].startMs,
                         std::max<qint64>(0, sources[casting[i]].durationMs - runs[i].spanMs));

    const bool zoomsFlat = style.training || style.zoomsFlat;
    // How each cut is made: a swing needs a 360 clip on both sides of it with
    // the time for one.
    const auto cutInto = [&](int i) {
        if (i <= 0 || i >= placed.size())
            return Cut::Hard;
        const Cut c = placed[i].step.cut;
        if (c == Cut::Whip || c == Cut::Punch)
            for (int k : {i - 1, i})
                if ((sources[casting[k]].flat && !(zoomsFlat && c == Cut::Punch)) ||
                    ms(placed[k].to) - ms(placed[k].from) < kMinSwungSec * 1000.0)
                    return Cut::Hard;
        return c;
    };
    const auto swingSide = [](int cut) { return cut % 2 ? 1.0 : -1.0; };
    int lastSource = -1;
    for (int i = 0; i < placed.size(); ++i) {
        const Placed &p = placed[i];
        const Run &r = runs[i];
        const Source &src = sources[casting[i]];
        const bool moving = !src.flat || zoomsFlat; // the view, or a zoom
        Shot shot;
        shot.source = casting[i];
        shot.inMs = starts[i];
        shot.speed = r.first;
        shot.yawDeg = yaws[i];
        shot.backYawDeg = yaws[i] + 180.0;
        const double faceAt = oneTake ? kTakeFaceAt : 0.5;
        const Source::Face *face =
            shows(i) && swum[i].source < 0
                ? faceNear(src, starts[i] + std::llround(faceAt * double(r.spanMs)), true)
                : nullptr;
        if (face) {
            if (oneTake || wantsFace(i))
                shot.faceAt = faceAt;
            shot.face = views[i] == View::Rider;
            shot.backYawDeg = face->yawDeg;
            shot.backPitchDeg = face->pitchDeg - kFaceAboveDeg;
            if (shot.face)
                shot.yawDeg = face->yawDeg;
        }
        // Turned to the lights, and after them as they go by.
        const LitPath lights = views[i] == View::Lights
                                   ? LitPath(src, starts[i], starts[i] + r.spanMs)
                                   : LitPath({}, 0, 0);
        const double litMs = double(starts[i]) + double(r.spanMs) / 2.0;
        const Source::Light middle = lights.seen() ? lights.at(litMs) : Source::Light{};
        if (lights.seen()) {
            shot.lit = true;
            shot.yawDeg = std::remainder(middle.yawDeg, 360.0);
            shot.backYawDeg = shot.yawDeg + 180.0;
        }
        // Turned to whoever moves.
        const std::optional<Source::Move> mover =
            views[i] == View::Mover ? moverIn(src, starts[i], starts[i] + r.spanMs) : std::nullopt;
        if (mover && src.flat) {
            shot.focusX = mover->x;
            shot.focusY = mover->y;
        } else if (mover) {
            shot.yawDeg = mover->yawDeg;
            shot.backYawDeg = shot.yawDeg + 180.0;
        }
        // ... or to who swims, and after them.
        const Source::Swim *swim = swum[i].source < 0 ? nullptr : &src.swims[swum[i].swim];
        const bool dives = swim && (swim->kind == Source::Swim::Kind::Jump ||
                                    swim->kind == Source::Swim::Kind::Plunge);
        const double swimMs = dives ? double(swim->atMs) : litMs;
        const Source::Light swimmer = swim ? swimmerAt(*swim, swimMs) : Source::Light{};
        if (swim) {
            shot.swim = true;
            shot.yawDeg = std::remainder(swimmer.yawDeg, 360.0);
            shot.backYawDeg = shot.yawDeg + 180.0;
            if (src.flat && !swim->spots.isEmpty()) {
                const auto &spot = swim->spots[swim->spots.size() / 2];
                shot.focusX = spot.x;
                shot.focusY = spot.y;
            }
        }
        // ... or to where whoever picked the part looked.
        Source::Swim picked;
        if (isAimed(src))
            for (const Source::Part::Look &l : src.parts.first().looks)
                picked.spots.push_back({l.atMs, l.x, l.y, l.yawDeg, l.pitchDeg});
        const bool aimed = !picked.spots.isEmpty();
        const Source::Light there = swimmerAt(picked, litMs);
        if (aimed) {
            shot.yawDeg = std::remainder(there.yawDeg, 360.0);
            shot.backYawDeg = shot.yawDeg + 180.0;
        }
        // `fromMs`: where in the source the keys start, played `speed` times
        // as fast. The face near the middle and large enough to see, whatever
        // the move.
        const auto aim = [&](QList<MoveKey> &keys, double fromMs, double speed) {
            if (aimed) {
                follow(keys, [&](double sec) {
                    const Source::Light l = swimmerAt(picked, fromMs + sec * 1000.0 * speed);
                    return Source::Light{l.yawDeg - there.yawDeg, l.pitchDeg, 0.0, 0.0};
                });
                return;
            }
            if (shot.lit) {
                follow(keys, [&](double sec) {
                    const double ms = fromMs + sec * 1000.0 * speed;
                    const Source::Light l = lights.at(ms);
                    const double most =
                        kFollowDegPerSec * std::abs(ms - litMs) / 1000.0 / std::max(speed, 0.1);
                    const auto pitch = [](double deg) { return std::clamp(0.9 * deg, 2.0, 48.0); };
                    return Source::Light{
                        std::clamp(l.yawDeg - middle.yawDeg, -most, most),
                        pitch(middle.pitchDeg) +
                            std::clamp(pitch(l.pitchDeg) - pitch(middle.pitchDeg), -most, most),
                        0.0, 0.0};
                });
                return;
            }
            if (swim) {
                if (src.flat)
                    return;
                follow(keys, [&](double sec) {
                    const double ms = fromMs + sec * 1000.0 * speed;
                    const Source::Light l = swimmerAt(*swim, ms);
                    const double most =
                        kSwimDegPerSec * std::abs(ms - swimMs) / 1000.0 / std::max(speed, 0.1);
                    // Not all the way down to them: the water and the sky
                    // make the picture. Who jumps comes from above.
                    const double part = swim->kind == Source::Swim::Kind::Jump ? 0.3 : 0.75;
                    const double pitch = std::clamp(part * swimmer.pitchDeg, -38.0, 30.0);
                    return Source::Light{
                        std::clamp(l.yawDeg - swimmer.yawDeg, -most, most),
                        pitch + std::clamp(part * (l.pitchDeg - swimmer.pitchDeg), -most, most),
                        0.0, 0.0};
                });
                // Far off in the pool they need a closer look.
                if (swim->sizeDeg > 0.0)
                    for (MoveKey &k : keys)
                        if (k.shape == MoveKey::Shape::View)
                            k.zoom *= std::clamp(swim->sizeDeg / 22.0, 0.6, 1.05);
                return;
            }
            if (mover && !src.flat)
                for (MoveKey &k : keys)
                    if (k.shape == MoveKey::Shape::View)
                        k.pitchDeg += std::clamp(mover->pitchDeg, -40.0, 40.0);
            if (!shot.face)
                return;
            // Long enough for them to move about: after them.
            if (pinned[i] >= 0) {
                Source::Swim seen;
                for (const Source::Face &f : src.faces)
                    if (f.seen)
                        seen.spots.push_back({f.atMs, 0.5, 0.5, f.yawDeg, f.pitchDeg});
                std::sort(seen.spots.begin(), seen.spots.end(),
                          [](const auto &a, const auto &b) { return a.atMs < b.atMs; });
                const Source::Light there = swimmerAt(seen, double(face->atMs));
                follow(keys, [&](double sec) {
                    const double ms = fromMs + sec * 1000.0 * speed;
                    const Source::Light l = swimmerAt(seen, ms);
                    const double most = kSwimDegPerSec * std::abs(ms - double(face->atMs)) /
                                        1000.0 / std::max(speed, 0.1);
                    return Source::Light{std::clamp(l.yawDeg - there.yawDeg, -most, most),
                                         std::clamp(l.pitchDeg - there.pitchDeg, -most, most), 0.0,
                                         0.0};
                });
            }
            for (MoveKey &k : keys)
                if (k.shape == MoveKey::Shape::View) {
                    k.pitchDeg += face->pitchDeg - kFaceAboveDeg;
                    k.zoom *= std::clamp(face->sizeDeg / 20.0, 0.6, 1.2);
                }
        };
        shot.look = p.step.look;
        shot.inset = p.step.inset && !src.flat;
        shot.duo = p.step.duo && !src.flat;
        const Cut in = cutInto(i), after = cutInto(i + 1);
        const double fromMs = ms(p.from), toMs = ms(p.to), midMs = ms(r.middle);
        if (in == Cut::Fade || in == Cut::Dip) {
            const double before = fromMs - ms(placed[i - 1].from);
            shot.transition =
                in == Cut::Fade ? Transition::Type::Crossfade : Transition::Type::DipToBlack;
            shot.transitionMs =
                std::llround(std::min(700.0, 0.4 * std::min(before, toMs - fromMs)));
        }
        if (r.middle < p.to) {
            // Fast and widening, then real time and closing in.
            Shot second = shot;
            shot.endMs = std::llround(midMs);
            second.endMs = std::llround(toMs);
            second.speed = r.second;
            second.follows = true;
            second.transition.reset();
            if (p.step.freeze)
                second.look = p.step.look.isEmpty() ? id(color::look::kBlackWhite) : p.step.look;
            if (p.step.freeze && moving) {
                shot.keys = {viewKey(0.0, 1.1), viewKey((midMs - fromMs) / 1000.0, 1.0)};
                // (Someone training is near the camera as it is.)
                const double close = style.training ? 0.2 : 0.0;
                second.keys = {viewKey(0.0, 0.8 + close),
                               viewKey((toMs - midMs) / 1000.0, 0.68 + close)};
                swing(shot.keys, in, swingSide(i), true);
                swing(second.keys, after, swingSide(i + 1), false);
            } else if (moving) {
                shot.keys = {viewKey(0.0, 0.95), viewKey((midMs - fromMs) / 1000.0, 1.2)};
                second.keys = {viewKey(0.0, 1.2), viewKey((toMs - midMs) / 1000.0, 0.85)};
                if (p.step.shake)
                    shake(second.keys, swingSide(i));
                swing(shot.keys, in, swingSide(i), true);
                swing(second.keys, after, swingSide(i + 1), false);
            }
            aim(shot.keys, double(starts[i]), r.first);
            aim(second.keys, double(starts[i]) + (midMs - fromMs) * r.first, r.second);
            out.shots.push_back(shot);
            out.shots.push_back(second);
        } else {
            shot.endMs = std::llround(toMs);
            if (moving) {
                // (A flat picture has nothing to turn to.)
                const bool closes = p.step.move == id("crash-zoom") || p.step.move == id("push-in");
                shot.keys = bodyKeys(src.flat && !closes ? QString() : p.step.move,
                                     (toMs - fromMs) / 1000.0, i % 2 == 0);
                if (!p.step.path.isEmpty()) {
                    shot.keys = p.step.path;
                    // One take goes round to the face and back.
                    if (oneTake && face) {
                        const double to = std::remainder(face->yawDeg - shot.yawDeg, 360.0);
                        const double up = face->pitchDeg - kFaceAboveDeg;
                        shot.keys = {pathKey(0.0, 0.9),          pathKey(0.4, 1.0),
                                     pathKey(0.52, 0.9, to, up), pathKey(0.72, 0.8, to, up),
                                     pathKey(0.84, 1.0),         pathKey(1.0, 0.95)};
                        shot.keys[1].ease = shot.keys[3].ease = Ease::In;
                    }
                    for (MoveKey &k : shot.keys)
                        k.sec *= (toMs - fromMs) / 1000.0;
                }
                if (p.step.shake && in == Cut::Hard)
                    shake(shot.keys, swingSide(i));
                swing(shot.keys, in, swingSide(i), true);
                swing(shot.keys, after, swingSide(i + 1), false);
                aim(shot.keys, double(starts[i]), r.first);
            }
            out.shots.push_back(shot);
        }
        // The date over a clip's first shot, after the title.
        if (!style.dateText.isEmpty() && casting[i] != lastSource && toMs - fromMs >= 1200.0 &&
            (i > 0 || options.title.trimmed().isEmpty()))
            out.titles.push_back({qint64(std::llround(fromMs)), qint64(std::llround(toMs - fromMs)),
                                  id("caption"), style.dateText});
        lastSource = casting[i];
    }

    const int allBeats = int(grid.at.size()) - 1;
    if (style.pulse > 0.0) {
        qint64 fromMs = 0;
        for (Shot &s : out.shots) {
            QList<double> beats;
            for (int b = 0; b < allBeats; b += std::max(1, style.pulseEvery))
                if (ms(b) > double(fromMs) && ms(b) < double(s.endMs))
                    beats.push_back((ms(b) - double(fromMs)) / 1000.0);
            // (A stopped picture stays put.)
            if (s.speed > ClipItem::kMinSpeed && !s.keys.isEmpty())
                pulse(s.keys, beats, style.pulse);
            fromMs = s.endMs;
        }
    }

    // What covers the frame or comes on the beat besides.
    // Where the opening gives way: the end of its last shot, or for one take
    // the beat its style names, sooner in a short video.
    int drop = oneTake ? std::min(style.openingBeats, allBeats * 2 / 5) : 0;
    if (!oneTake)
        for (int i = 0; i < std::min(placed.size(), style.opening.size()); ++i)
            drop = placed[i].to;
    const auto cover = [&](double fromMs, double toMs, title::Cover::Kind kind) -> Title & {
        Title t;
        t.startMs = std::llround(fromMs);
        t.spanMs = std::max<qint64>(100, std::llround(toMs) - t.startMs);
        t.cover.kind = kind;
        t.preset = style.titlePreset;
        out.titles.push_back(t);
        return out.titles.last();
    };
    // The design titles are drawn in: the one asked for, or the style's.
    const QString design = options.design.isEmpty() ? style.design : options.design;
    const Cutout *cutout = findCutout(design);
    const bool cutWords = cutout != nullptr;
    // The words the video shows through, the `n`-th on its ground.
    using Move = title::Cover::Move;
    const auto letters = [&](double fromMs, double toMs, const QString &text, int n = 0,
                             Move move = Move::None) -> Title & {
        Title &t = cover(fromMs, toMs, title::Cover::Kind::Letters);
        t.text = text;
        t.cover.move =
            move == Move::None && cutWords && cutout->move == Move::Stack ? Move::Stack : move;
        t.cover.centerY = kCutoutY;
        const QList<uint32_t> &grounds =
            !style.grounds.isEmpty() && !style.openingWords.isEmpty() && options.design.isEmpty()
                ? style.grounds
            : cutout ? cutout->grounds
                     : style.grounds;
        if (!grounds.isEmpty())
            t.cover.rgb = grounds[n % grounds.size()];
        return t;
    };
    const bool designed = !cutWords && design != id(kPlainDesign) && !design.isEmpty();
    const QString titlePreset = designed ? id("design-") + design : style.titlePreset;
    // One in the design, `y` down the frame.
    const auto dress = [&](Title &t, float y) {
        t.large = style.largeTitles;
        t.designed = designed;
        if (designed)
            t.y = y;
    };
    // On an upright frame the middle is where the faces are.
    const float titleY = options.aspect < 1.0 ? 0.66f : 0.6f;
    const auto flashAt = [&](double atMs) {
        const double end = std::min(atMs + kFlashMs, ms(allBeats));
        if (end - atMs < 100.0)
            return;
        Title &t = cover(atMs, end, title::Cover::Kind::Plain);
        t.cover.rgb = 0xffffff;
        t.opacity = 0.85f;
        t.fadeOutMs = t.spanMs;
    };
    QList<double> flashes;
    for (int i = 0; i < placed.size(); ++i)
        if (placed[i].step.flash)
            flashes.push_back(ms(runs[i].middle < placed[i].to ? runs[i].middle : placed[i].from));
    if (style.flashEvery > 0)
        for (int b = drop + style.flashEvery; b < allBeats - 1; b += style.flashEvery)
            flashes.push_back(ms(b));
    if (style.followsSong)
        // Where the song picks up.
        for (int b = drop + 4; b < std::min(allBeats - 2, int(grid.loud.size())); ++b)
            if (grid.loud[b] > 0.9 && grid.loud[b] > 1.35 * meanOf(grid.loud, b - 4, b)) {
                flashes.push_back(ms(b));
                b += 3;
            }

    const QString title = [&] {
        QString t = title::escapeBraces(options.title.trimmed());
        if (!t.isEmpty() || !style.yearTitle)
            return t;
        int first = 0, last = 0;
        for (int i : casting)
            if (const int y = sources[i].year; y > 0) {
                first = first ? std::min(first, y) : y;
                last = std::max(last, y);
            }
        if (last > 0)
            t = first == last ? QString::number(last)
                              : QStringLiteral("%1–%2").arg(first).arg(last);
        return t;
    }();
    if (style.cutout && drop >= 4) {
        using Kind = title::Cover::Kind;
        const double endMs = ms(drop);
        const double beat = endMs / drop;
        const bool counts = !style.openingWords.isEmpty();
        const QStringList words =
            counts ? style.openingWords : title.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        // The words over the first half, on beats; a countdown over it all.
        int at = 0;
        if (!words.isEmpty()) {
            const int over = counts ? drop : drop / 2;
            const int shown = std::min<int>(int(words.size()), std::max(1, over));
            const int each = std::max(1, over / shown);
            for (int i = 0; i < shown; ++i, at += each) {
                // (More words than beats: the last shows the rest.)
                const bool last = i + 1 == shown;
                letters(ms(at), ms(at + each),
                        last ? words.mid(i).join(QLatin1Char(' ')) : words[i], i,
                        last && style.throughLast            ? Move::Through
                        : counts && !style.grounds.isEmpty() ? Move::Stack
                                                             : Move::None);
            }
        }
        flashes.push_back(endMs);
        if (counts) {
            if (!title.isEmpty()) {
                const double to = ms(std::min(drop + 4, allBeats));
                out.titles.push_back({qint64(std::llround(endMs)), qint64(std::llround(to - endMs)),
                                      titlePreset, title});
                dress(out.titles.last(), titleY);
                out.titles.last().large = true;
            }
        } else {
            // Then a slit, that opens to a band and on to the whole frame. Black
            // for the last of it, before the flash.
            const double fromMs = ms(at), blackMs = endMs - 0.6 * beat;
            const double all = blackMs - fromMs;
            const title::Cover::Size slit{0.07f, 0.13f}, band{1.0f, 0.42f}, full{1.0f, 1.0f};
            const auto window = [&](double a, double b, title::Cover::Size from,
                                    title::Cover::Size to) {
                Title &t = cover(fromMs + a * all, fromMs + b * all, Kind::Window);
                t.cover.centerY = kCutoutY;
                t.cover.from = from;
                t.cover.to = to;
            };
            window(0.0, 0.15, slit, slit);
            window(0.15, 0.4, slit, band);
            window(0.4, 0.6, band, band);
            window(0.6, 0.95, band, full);
            Title &black = cover(blackMs, endMs, Kind::Plain);
            black.fadeInMs = black.spanMs * 2 / 3;
        }
    }
    if (style.bars) {
        Title &t = cover(0.0, ms(allBeats), title::Cover::Kind::Window);
        t.cover.from = t.cover.to = {1.0f, 0.76f};
    }
    // On an upright frame short lines, so that the letters are large.
    const int lineLetters = options.aspect < 1.0 ? 8 : 18;
    // A line of the text on each stop or card, the title on the last card or
    // the first stop; a card without one is a shot like any other.
    if (style.words == Style::Words::Lines) {
        QStringList lines;
        for (const QString &l : options.words.lines)
            lines << (design == id("label") ? title::escapeBraces(l)
                                            : title::escapeBraces(l).toUpper());
        QList<int> at;
        for (int i = 0; i < placed.size(); ++i)
            if (placed[i].step.card || placed[i].step.freeze || placed[i].step.caption)
                at.push_back(i);
        // With captions the title is the first of the lines, and they are spread
        // over all the places there are; with numbers each comes after its own.
        const auto any = [&](bool Step::*what) {
            return std::any_of(placed.begin(), placed.end(),
                               [&](const Placed &p) { return p.step.*what; });
        };
        const bool captions = any(&Step::caption), numbers = any(&Step::number);
        if (numbers) {
            const int most = lines.isEmpty() ? 3 : int(lines.size());
            int n = 0;
            QList<int> after = title.isEmpty() ? QList<int>{} : at.mid(0, 1);
            for (int i = 0; i < placed.size() && n < most; ++i) {
                if (!placed[i].step.number)
                    continue;
                // (None without the place for its line.)
                const auto own = std::find_if(at.begin(), at.end(), [&](int a) { return a > i; });
                if (own == at.end())
                    break;
                letters(ms(placed[i].from), ms(placed[i].to), QString::number(n + 1), n,
                        ms(placed[i].to) - ms(placed[i].from) >= 450.0 ? Move::Stack : Move::None);
                after.push_back(*own);
                ++n;
            }
            at = after;
        } else if (captions) {
            const int texts = int(lines.size()) + (title.isEmpty() ? 0 : 1);
            if (texts > 0 && texts < at.size()) {
                QList<int> spread;
                for (int k = 0; k < texts; ++k)
                    spread.push_back(at[qsizetype(k) * at.size() / texts]);
                at = spread;
            }
        }
        // A routine's: each exercise's own over its first shot.
        for (const Placed &p : placed) {
            if (!p.step.names || exercises[p.exercise].line < 0)
                continue;
            const QString line = lines[exercises[p.exercise].line];
            if (cutWords) {
                letters(ms(p.from), ms(p.to), wrapped(line, lineLetters),
                        exercises[p.exercise].line);
                continue;
            }
            Title t;
            t.startMs = std::llround(ms(p.from));
            t.spanMs = std::llround(ms(p.to)) - t.startMs;
            t.preset = titlePreset;
            t.text = line;
            dress(t, titleY);
            out.titles.push_back(t);
        }
        const bool cards = !captions && !at.isEmpty() && placed[at.first()].step.card;
        if (cards && !title.isEmpty())
            lines = lines.mid(0, at.size() - 1);
        if (!title.isEmpty())
            lines.insert(cards ? lines.size() : 0, title);
        for (int k = 0; k < at.size() && !lines.isEmpty(); ++k) {
            const Placed &p = placed[at[k]];
            // The last card is the last line's.
            const bool last = cards && k + 1 == at.size();
            if (last ? false : cards && lines.size() == 1 && !title.isEmpty())
                continue;
            const QString line = last ? lines.takeLast() : lines.takeFirst();
            const QString text = wrapped(line, lineLetters);
            if (cards || p.step.card) {
                Title &t = letters(ms(p.from), ms(p.to), text, k);
                t.fadeInMs = std::min<qint64>(250, t.spanMs / 4);
                continue;
            }
            const double fromMs = ms(p.step.freeze ? runs[at[k]].middle : p.from);
            const double toMs = pinned[at[k]] >= 0 ? ms(std::min(p.to, p.from + 6)) : ms(p.to);
            if (cutWords) {
                // The stopped picture inside the words. One too short for
                // them to move is only cut out.
                letters(fromMs, toMs, text, k, toMs - fromMs >= 450.0 ? cutout->move : Move::None);
                continue;
            }
            Title t;
            t.startMs = std::llround(fromMs);
            t.spanMs = std::llround(toMs) - t.startMs;
            if (designed) {
                t.preset = titlePreset;
                t.text = line;
                dress(t, 0.7f);
                out.titles.push_back(t);
                continue;
            }
            t.preset = style.titlePreset;
            t.text = text;
            t.sung = t.coloured = true;
            t.rgb = style.accent;
            t.y = 0.7f;
            t.size = 0.16f;
            t.motion.in = {inset::Motion::Kind::Slide,
                           k % 2 ? inset::Motion::Side::Right : inset::Motion::Side::Left, 350};
            t.motion.out = {inset::Motion::Kind::Slide,
                            k % 2 ? inset::Motion::Side::Left : inset::Motion::Side::Right, 200};
            out.titles.push_back(t);
        }
    }
    // A step's own words, out of the way of the lines.
    for (const Placed &p : placed) {
        if (p.step.label.isEmpty() || ms(p.to) - ms(p.from) < 600.0)
            continue;
        Title t;
        t.startMs = std::llround(ms(p.from));
        t.spanMs = std::llround(ms(p.to)) - t.startMs;
        t.preset = designed ? titlePreset : id("caption");
        t.text = p.step.label;
        dress(t, 0.2f);
        t.scale = 0.6f;
        t.large = false;
        out.titles.push_back(t);
    }
    if (style.words == Style::Words::Rush) {
        QStringList words = title.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const lyrics::Word &w : options.words.words)
            words << title::escapeBraces(w.text).toUpper();
        int n = 0;
        for (const Placed &p : placed)
            if (p.step.card && !words.isEmpty()) {
                letters(ms(p.from), ms(p.to), words[n % words.size()], n);
                ++n;
            }
    }
    std::sort(flashes.begin(), flashes.end());
    double lastFlash = -1e9;
    for (double at : flashes)
        if (at - lastFlash >= kFlashMs) {
            flashAt(at);
            lastFlash = at;
        }

    // The month over the first shot of a new one.
    if (style.months) {
        int shown = 0;
        for (int i = int(std::min(placed.size(), style.opening.size())); i < placed.size(); ++i) {
            const Source &s = sources[casting[i]];
            const int now = s.year * 12 + s.month;
            if (s.month < 1 || now == shown)
                continue;
            shown = now;
            Title t;
            t.startMs = std::llround(ms(placed[i].from));
            t.spanMs = std::llround(ms(std::min(placed[i].from + 3, allBeats))) - t.startMs;
            t.preset = designed ? titlePreset : id("heading-pop");
            t.text = QLocale().standaloneMonthName(s.month).toUpper();
            dress(t, titleY);
            t.large = true;
            // Not over the one before, where a month is a shot or two.
            for (Title &o : out.titles)
                if ((o.large || o.designed) && o.startMs + o.spanMs > t.startMs)
                    o.spanMs = t.startMs - o.startMs;
            out.titles.push_back(t);
        }
    }

    // The beat a title over the opening goes on: clear of the first cut after
    // it.
    const int titleEnd = [&] {
        if (title.isEmpty() || oneTake)
            return drop;
        int to = 0;
        while (to + 1 < placed.size() && placed[to].to < std::max(4, openingBeats))
            ++to;
        // Nor is it up all through a part in one piece.
        if (pinned[to] >= 0)
            return std::min(placed[to].to, std::max(placed[to].from + 4, openingBeats));
        // The song's words don't wait for a long first shot.
        const int most = options.words.words.isEmpty() ? allBeats : std::max(4, openingBeats);
        return std::min(placed[to].to, most);
    }();

    // The song's words, from where the opening gives way to the end title.
    const bool onCards =
        (style.words == Style::Words::Lines && !routine) || style.words == Style::Words::Rush;
    if (!onCards && !routine && !options.words.words.isEmpty()) {
        // After the opening, and its title where one is still up.
        const int begin = !style.cutout                  ? std::max(drop, titleEnd)
                          : style.openingWords.isEmpty() ? drop
                                                         : drop + 4;
        const double from = ms(begin), to = ms(std::max(begin, allBeats - 1));
        struct Sung {
            double a, b;
            QString text;
            int line;
        };
        QList<Sung> sung;
        const bool small = options.wordsLook == Options::WordsLook::Small ||
                           (options.wordsLook == Options::WordsLook::Auto && !style.wordsLead);
        const auto word = [&](double a, double b, const QString &text, int line) {
            if (small) {
                sung.push_back({a, b, title::escapeBraces(text), line});
                return;
            }
            a = std::max(a, from);
            b = std::min(b, to);
            if (b - a < 100.0)
                return;
            if (style.words != Style::Words::Single) {
                sung.push_back({a, b, title::escapeBraces(text).toUpper(), line});
                return;
            }
            Title t;
            t.startMs = std::llround(a);
            t.spanMs = std::llround(b) - t.startMs;
            t.preset = style.titlePreset;
            t.text = title::escapeBraces(text).toUpper();
            t.sung = true;
            out.titles.push_back(t);
        };
        const QList<lyrics::Word> &words = options.words.words;
        if (options.words.timed) {
            for (const lyrics::Word &w : words)
                word(w.fromMs - double(grid.songInMs), w.toMs - double(grid.songInMs), w.text,
                     w.line);
        } else {
            // One a beat; two when they wouldn't fit otherwise.
            const int beats = std::max(0, allBeats - 1 - begin);
            const bool twice = words.size() > beats;
            for (int i = 0; i < words.size() && i < beats * (twice ? 2 : 1); ++i) {
                const int b = begin + (twice ? i / 2 : i);
                const double a = ms(b), e = ms(b + 1), half = (a + e) / 2.0;
                word(twice && i % 2 ? half : a, twice && !(i % 2) ? half : e, words[i].text,
                     words[i].line);
            }
        }
        if (small) {
            // Each line as it is written, up to two rows of it at a time.
            const int letters = options.aspect < 1.0 ? 26 : 44;
            for (qsizetype i = 0; i < sung.size();) {
                // A line too long for that in even parts: no last word alone.
                QString left;
                for (qsizetype k = i; k < sung.size() && sung[k].line == sung[i].line; ++k)
                    left += (k > i ? QStringLiteral(" ") : QString()) + sung[k].text;
                const auto parts = (wrapped(left, letters).count(QLatin1Char('\n')) + 2) / 2;
                const auto enough = parts > 1 ? left.size() / parts : left.size() + 1;
                QString text = sung[i].text;
                qsizetype n = 1;
                for (; i + n < sung.size() && sung[i + n].line == sung[i].line &&
                       text.size() < enough;
                     ++n) {
                    const QString more = text + QLatin1Char(' ') + sung[i + n].text;
                    if (wrapped(more, letters).count(QLatin1Char('\n')) > 1)
                        break;
                    text = more;
                }
                const double a = std::max(sung[i].a, from), b = std::min(sung[i + n - 1].b, to);
                i += n;
                if (b - a < 300.0)
                    continue;
                Title t;
                t.startMs = std::llround(a);
                t.spanMs = std::llround(b) - t.startMs;
                t.preset = style.titlePreset;
                t.text = wrapped(text, letters);
                t.sung = t.quiet = true;
                // On an upright frame clear of what the apps lay over its foot.
                t.y = options.aspect < 1.0 ? 0.77f : 0.88f;
                t.size = options.aspect < 1.0 ? 0.033f : 0.045f;
                t.fadeInMs = t.fadeOutMs = std::min<qint64>(120, t.spanMs / 4);
                out.titles.push_back(t);
            }
            sung.clear();
        }
        // A few words at a time, one under the other: up to three, less where
        // the singer stops.
        const bool karaoke = style.words == Style::Words::Karaoke;
        for (qsizetype i = 0; i < sung.size();) {
            qsizetype n = 1;
            const auto ends = [&](const Sung &s) {
                return s.text.endsWith(QLatin1Char('.')) || s.text.endsWith(QLatin1Char(',')) ||
                       s.text.endsWith(QLatin1Char('!')) || s.text.endsWith(QLatin1Char('?'));
            };
            while (n < 3 && i + n < sung.size() && sung[i + n].a - sung[i + n - 1].b < 500.0 &&
                   !ends(sung[i + n - 1]))
                ++n;
            // One left over goes with these.
            if (i + n + 1 == sung.size() && sung[i + n].a - sung[i + n - 1].b < 500.0)
                ++n;
            const double end = sung[i + n - 1].b;
            qsizetype big = i;
            for (qsizetype k = i; k < i + n; ++k)
                if (sung[k].text.size() > sung[big].text.size())
                    big = k;
            // The size that fits across, as the builder has it.
            const auto sizeOf = [&](qsizetype k) {
                const double most = karaoke ? 0.085 : k == big ? 0.15 : 0.07;
                return std::min(most, 1.05 * options.aspect /
                                          double(std::max<qsizetype>(1, sung[k].text.size())));
            };
            double height = 0.0;
            for (qsizetype k = i; k < i + n; ++k)
                height += sizeOf(k) * 1.12;
            double y = 0.36 - height / 2.0;
            for (qsizetype k = i; k < i + n; ++k) {
                const double size = sizeOf(k);
                Title t;
                t.preset = style.titlePreset;
                t.text = sung[k].text;
                t.sung = true;
                t.y = float(y + size * 0.56);
                t.size = float(size);
                y += size * 1.12;
                const auto put = [&](double a, double b, bool lit, float opacity) {
                    if (b - a < 100.0)
                        return;
                    t.startMs = std::llround(a);
                    t.spanMs = std::llround(b) - t.startMs;
                    t.coloured = lit;
                    t.rgb = lit ? style.accent : 0xffffff;
                    t.opacity = opacity;
                    out.titles.push_back(t);
                };
                if (karaoke) {
                    put(sung[i].a, sung[k].a, false, 0.5f);
                    put(sung[k].a, sung[k].b, true, 1.0f);
                    put(sung[k].b, end, false, 1.0f);
                } else {
                    t.motion.in = {inset::Motion::Kind::Pop, inset::Motion::Side::Left, 160};
                    put(sung[k].a, end, k == big && n > 1, 1.0f);
                }
            }
            i += n;
        }
    }

    // The title over the opening, clear of the first cut after it.
    if (!title.isEmpty() && !style.cutout && !onCards) {
        const int end = titleEnd;
        const QStringList words = title.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        int at = 0;
        if (cutWords && (cutout->move == Move::Split || cutout->move == Move::Wall)) {
            // All of it at once.
            at = std::min(end, 4);
            letters(0.0, ms(at), wrapped(title, lineLetters), 0, cutout->move);
            if (cutout->move == Move::Wall)
                flashAt(ms(at));
        } else if (cutWords) {
            // The video inside its words, one after the other, on the beat; a
            // last one to fly through takes two.
            const bool through = cutout->move == Move::Through && end >= 2;
            const int over = through ? end - 1 : end;
            const int shown = std::min<int>(int(words.size()), std::max(1, over));
            const int each = std::clamp(over / shown, 1, 2);
            for (int i = 0; i < shown; ++i) {
                const bool last = i + 1 == shown;
                const int beats = last && through ? std::max(2, each) : each;
                letters(ms(at), ms(at + beats),
                        last ? words.mid(i).join(QLatin1Char('\n')) : words[i], i,
                        last ? cutout->move : Move::None);
                at += beats;
            }
            if (!through)
                flashAt(ms(at));
        }
        if (cutWords)
            // Nothing flashes over the words.
            out.titles.removeIf([&](const Title &t) {
                return t.cover.kind == title::Cover::Kind::Plain && t.cover.rgb == 0xffffff &&
                       double(t.startMs) < ms(at) - 1.0;
            });
        if (!cutWords && style.wordByWord && words.size() >= 2 && words.size() <= 4 &&
            end > words.size() + 1)
            for (const QString &w : words) {
                out.titles.push_back({qint64(std::llround(ms(at))),
                                      qint64(std::llround(ms(at + 1) - ms(at))), titlePreset, w});
                dress(out.titles.last(), titleY);
                ++at;
            }
        if (!cutWords) {
            out.titles.push_back({qint64(std::llround(ms(at))),
                                  qint64(std::llround(ms(end) - ms(at))), titlePreset, title});
            dress(out.titles.last(), titleY);
        }
    }
    if (const QString endTitle = title::escapeBraces(options.endTitle.trimmed());
        !endTitle.isEmpty()) {
        const Placed &last = placed.last();
        const double from = oneTake || last.step.duo ? ms(std::max(last.from, allBeats - 4))
                                                     : (ms(last.from) + ms(last.to)) / 2.0;
        // The song's words make way for it.
        for (Title &t : out.titles)
            if (t.sung)
                t.spanMs = std::min(t.spanMs, qint64(std::llround(from)) - t.startMs);
        out.titles.removeIf([](const Title &t) { return t.sung && t.spanMs < 100; });
        if (cutWords) {
            const Move move = cutout->move == Move::Wall || cutout->move == Move::Stack
                                  ? cutout->move
                                  : Move::Close;
            Title &t = letters(from, ms(last.to), wrapped(endTitle, lineLetters), 0, move);
            if (move != Move::Close)
                t.fadeInMs = std::min<qint64>(250, t.spanMs / 4);
        } else {
            out.titles.push_back({qint64(std::llround(from)),
                                  qint64(std::llround(ms(last.to) - from)), titlePreset, endTitle});
            // Clear of the face it ends on.
            dress(out.titles.last(), out.shots.last().face ? titleY + 0.08f : 0.5f);
        }
    }
    for (Title &t : out.titles)
        if (t.large && !t.designed) // (a design breaks its own lines)
            t.text = wrapped(t.text, lineLetters);
    if (style.glitch) {
        // Two copies in cyan and red, jumping out from under it as it comes.
        const QList<Title> plain = out.titles;
        for (const Title &t : plain) {
            if (t.cover.on() || t.designed || t.quiet || t.text.isEmpty())
                continue;
            constexpr float kJumps[] = {0.022f, -0.014f, 0.008f};
            for (int j = 0; j < 3 && (j + 1) * 100 <= t.spanMs; ++j)
                for (int side : {-1, 1}) {
                    Title g = t;
                    g.ghost = true;
                    g.startMs = t.startMs + j * 100;
                    g.spanMs = 100;
                    g.dx = kJumps[j] * float(side);
                    g.rgb = side < 0 ? 0x00f0ff : 0xff1040;
                    out.titles.push_back(g);
                }
        }
    }
    // (The video in the end title\'s letters would go out with it.)
    if (style.fadeToBlack && !(cutWords && !options.endTitle.trimmed().isEmpty())) {
        const double from = ms(std::max(0, allBeats - 2));
        Title &t = cover(from, ms(allBeats), title::Cover::Kind::Plain);
        t.fadeInMs = t.spanMs * 3 / 4;
    }
    // The first title's end, and where the last shot starts.
    double firstEnd = ms(std::max(drop, std::min(4, allBeats)));
    for (const Title &t : out.titles)
        if (!t.cover.on() && !t.sung && double(t.startMs) < firstEnd + 1.0)
            firstEnd = std::max(firstEnd, double(t.startMs + t.spanMs));
    const double lastFrom = std::max(firstEnd, ms(placed.last().from));
    for (const Style::Scenery &s : style.scenery) {
        const auto show = [&](double from, double to) {
            if (to - from < 500.0)
                return;
            Title &t = cover(from, to, s.kind);
            // What it is called on the timeline.
            t.text = s.kind == title::Cover::Kind::Snow       ? tr("Snow")
                     : s.kind == title::Cover::Kind::Garland  ? tr("String of lights")
                     : s.kind == title::Cover::Kind::Confetti ? tr("Confetti")
                     : s.kind == title::Cover::Kind::Film     ? tr("Old film")
                     : s.kind == title::Cover::Kind::Bubbles  ? tr("Bubbles")
                                                              : tr("Soft lights");
            t.cover.beatMs = float(ms(allBeats) / allBeats);
            if (!s.throughout)
                t.fadeInMs = t.fadeOutMs = 350;
        };
        if (s.throughout) {
            show(0.0, ms(allBeats));
        } else {
            show(0.0, firstEnd);
            show(lastFrom, ms(allBeats));
        }
    }
    return out;
}

Source sliceOf(const Source &source, const Source::Part &part)
{
    const qint64 from = std::clamp<qint64>(part.fromMs, 0, source.durationMs);
    const qint64 to = std::clamp<qint64>(part.toMs, from, source.durationMs);
    Source out = source;
    out.durationMs = to - from;
    out.parts = {{0, to - from, part.whole, part.looks}};
    for (Source::Part::Look &l : out.parts.first().looks)
        l.atMs -= from;
    out.energy = source.energy.mid((from + kSliceMs / 2) / kSliceMs,
                                   std::max<qint64>(1, (to - from) / kSliceMs));
    out.marks.clear();
    for (qint64 m : source.marks)
        if (m >= from && m <= to)
            out.marks.push_back(m - from);
    for (Source::Gap &g : out.gaps) {
        g.fromMs -= from;
        g.toMs -= from;
    }
    // What was seen in it, by its own time.
    const auto cut = [&](auto &all) {
        all.removeIf([&](const auto &one) { return one.atMs < from || one.atMs > to; });
        for (auto &one : all)
            one.atMs -= from;
    };
    cut(out.duds);
    cut(out.faces);
    cut(out.lights);
    cut(out.moves);
    out.swims.clear();
    for (Source::Swim s : source.swims) {
        // One that lasts is as good for the part of it in here.
        constexpr qint64 kLeastMs = 800;
        const bool lasts =
            s.kind == Source::Swim::Kind::Under || s.kind == Source::Swim::Kind::Stroke;
        const qint64 a = std::max(s.atMs, from), b = std::min(s.atMs + s.spanMs, to);
        if (lasts ? b - a < kLeastMs : s.atMs < from || s.atMs > to)
            continue;
        s.atMs = a - from;
        s.spanMs = std::max<qint64>(0, b - a);
        for (Source::Swim::Spot &spot : s.spots)
            spot.atMs -= from;
        out.swims.push_back(s);
    }
    if (isAimed(out)) {
        // There is nothing else to turn to.
        out.roadYawDeg = out.parts.first().looks[out.parts.first().looks.size() / 2].yawDeg;
        out.faces.clear();
        out.lights.clear();
        out.moves.clear();
    }
    return out;
}

Plan plan(const QList<Source> &sources, const Song &song, const Options &options)
{
    if (std::none_of(sources.begin(), sources.end(), isPicked))
        return planOver(sources, song, options);
    struct Origin {
        int source;
        qint64 fromMs;
    };
    QList<Source> cut;
    QList<Origin> origins;
    Options o = options;
    const Style *style = findStyle(options.style);
    const bool oneTake = (style ? *style : styles().first()).order == Style::Order::OneTake;
    qint64 longest = 0;
    for (int i = 0; i < sources.size(); ++i) {
        const Source &s = sources[i];
        if (!isPicked(s)) {
            // One take is of a part picked by hand, if there is one.
            if (!oneTake) {
                cut.push_back(s);
                origins.push_back({i, 0});
            }
            continue;
        }
        for (const Source::Part &p : s.parts) {
            const Source part = sliceOf(s, p);
            if (part.durationMs < kMinSourceMs)
                continue;
            longest = std::max(longest, part.durationMs);
            cut.push_back(part);
            origins.push_back({i, std::clamp<qint64>(p.fromMs, 0, s.durationMs)});
        }
    }
    // ... and no longer than that.
    if (oneTake && longest > 0)
        o.lengthMs = std::min(o.lengthMs, longest);
    Plan out = planOver(cut, song, o);
    for (Shot &s : out.shots) {
        const Origin &from = origins[s.source];
        s.source = from.source;
        s.inMs += from.fromMs;
    }
    return out;
}

} // namespace montage
