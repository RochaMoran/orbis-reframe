#pragma once

// Create video's planner: from several clips, a song's beats and a style, a
// short video cut to the music -- which moment of which clip plays when, how
// fast, how the view moves over it and how it goes over to the next. Only a
// plan: the caller (MontageProject) puts it on a timeline as ordinary clips,
// keyframes, transitions and titles, so all of it is edited by hand after.
//
// The same input gives the same plan; Options::seed asks for another one.
// Each style has a taste of its own among the good moments, so two styles
// made from the same clips don't show the same ones throughout.

#include "Lyrics.h"
#include "OutputSettings.h"
#include "Templates.h" // templates::MoveKey
#include "Title.h"
#include "Transition.h"

#include <QList>
#include <QString>

#include <optional>

class MotionTelemetry;

namespace montage {

// Slices of a source's `energy`.
inline constexpr qint64 kSliceMs = 500;
// Clips shorter than this are left out.
inline constexpr qint64 kMinSourceMs = 1500;

struct Source {
    qint64 durationMs = 0;
    double fps = 30.0;
    bool flat = false;
    // The way ahead (the road) as a view's yaw, degrees.
    double roadYawDeg = 0.0;
    // How much happens in each kSliceMs of it: 0 riding straight on, 1 and
    // up in corners and under braking; below 0 standing still. Empty: not
    // known (a flat video), every moment as good as another.
    QList<float> energy;
    QList<qint64> marks; // highlight marks, source ms
    struct Gap {
        qint64 fromMs = 0;
        qint64 toMs = 0;
    };
    QList<Gap> gaps; // no footage there
    // Views found to show nothing worth seeing (a hand over the lens, the dark):
    // the moment, and the yaw looked at. Shots keep away from them.
    struct Dud {
        qint64 atMs = 0;
        double yawDeg = 0.0;
    };
    QList<Dud> duds;
    // Moments looked at for a face, and where the largest one was (a view's
    // yaw and pitch, degrees; its height as an angle). Empty: not looked at.
    struct Face {
        qint64 atMs = 0;
        bool seen = false;
        double yawDeg = 0.0;
        double pitchDeg = 0.0;
        double sizeDeg = 0.0;
    };
    QList<Face> faces;
    // Moments looked at for lights in the dark (lightspots::find), by time, and
    // the groups of them seen, the best first: a view's yaw and pitch, how good
    // a picture they make (0..1) and how far they spread from there, degrees.
    // Empty: not looked at.
    struct Light {
        double yawDeg = 0.0;
        double pitchDeg = 0.0;
        double strength = 0.0;
        double spreadDeg = 0.0;
    };
    struct LightLook {
        qint64 atMs = 0;
        QList<Light> seen;
    };
    QList<LightLook> lights;
    // Moments looked at for somebody moving in front of a camera that stands
    // still (bodymotion), by time: how much, 0 at rest and about 1 in the
    // middle of a set, and where -- the point of a flat video's picture (0..1),
    // or a view's yaw and pitch in a 360 clip, degrees. Empty: not looked at.
    struct Move {
        qint64 atMs = 0;
        double strength = 0.0;
        double x = 0.5;
        double y = 0.5;
        double yawDeg = 0.0;
        double pitchDeg = 0.0;
    };
    QList<Move> moves;
    // The moments of a swim (swimspots::find), by time: `atMs` is where they
    // hit the water or the camera goes under, or where the rest starts, which
    // lasts `spanMs`; how good each is to see (0..1), and where they are as it
    // goes by -- the point of a flat video's picture (0..1), or a view's yaw
    // and pitch, degrees. Empty: not looked at, or no swim.
    struct Swim {
        enum class Kind {
            Jump,   // somebody jumps in, seen from the edge
            Plunge, // the camera goes in with them
            Under,  // below the surface
            Stroke  // swimming at it
        };
        struct Spot {
            qint64 atMs = 0;
            double x = 0.5;
            double y = 0.5;
            double yawDeg = 0.0;
            double pitchDeg = 0.0;
        };
        Kind kind = Kind::Stroke;
        qint64 atMs = 0;
        qint64 spanMs = 0;
        double strength = 0.0;
        double sizeDeg = 0.0; // how large they look; 0: not known
        QList<Spot> spots;    // by time
    };
    QList<Swim> swims;
    int year = 0;     // when it was filmed; 0: not known
    int month = 0;    // 1..12
    bool ride = true; // filmed on something moving, not by hand
    // The parts of it to use, picked by hand: nothing else of it is shown, and
    // each of them is as long as there is room. Empty: any of it.
    struct Part {
        qint64 fromMs = 0;
        qint64 toMs = 0;
        // In one piece from start to end, at its own speed; one longer than the
        // video has room for is cut into shots like the others.
        bool whole = false;
        // Where to look in a 360 clip, by time: the point of the recorded
        // sphere (equirectangular, 0..1), and that as a view's yaw and pitch,
        // degrees, once it is known how the clip is steadied. Empty: wherever
        // the style looks.
        struct Look {
            qint64 atMs = 0;
            double x = 0.5;
            double y = 0.5;
            double yawDeg = 0.0;
            double pitchDeg = 0.0;
            bool operator==(const Look &) const = default;
        };
        QList<Look> looks;
        bool operator==(const Part &) const = default;
    };
    QList<Part> parts;
};
// `source` between two moments of it, as a clip of its own.
Source sliceOf(const Source &source, const Source::Part &part);
// The way the rider faces the camera, as a view's yaw: when nearly
// all the faces seen are in one and the same direction, as with a camera
// fixed in front of them. The road is then the other way.
std::optional<double> riderYawDeg(const Source &source);
// `energy` from a clip's lean and G-forces.
QList<float> energyOf(const MotionTelemetry &motion, qint64 durationMs);
// ... and from what moves in front of it (Source::moves).
QList<float> energyOf(const QList<Source::Move> &moves, qint64 durationMs);

// The song's beats, ms. None: cut at the style's own pace.
struct Song {
    qint64 durationMs = 0; // 0: no song
    QList<double> beatsMs;
    QList<float> loudness; // each beat's
    int downbeat = 0;      // the first beat of a bar
};

// Options::design besides the graphic ones (title::designId): the text as an
// ordinary heading, and the video showing through its words.
inline constexpr const char *kPlainDesign = "plain";
inline constexpr const char *kCutoutDesign = "cutout";
// The ways to have the video show through the words, kCutoutDesign first.
struct Cutout {
    QString id; // an Options::design
    QString name;
    QString toolTip;
    QString font; // a bundled family (titledesign::)
    title::Cover::Move move = title::Cover::Move::None;
    QList<uint32_t> grounds; // what the words are cut out of, by turns
};
const QList<Cutout> &cutouts();
const Cutout *findCutout(const QString &id); // null for another design

// What a shot looks at.
enum class View {
    Road,   // the way ahead
    Rider,  // the face of whoever is there; none seen: the way back
    Side,   // to one side, the other the next time; every so often the face too
            // (not in a style made for lights)
    Lights, // the best of the lights in the dark, followed as they go by; none
            // seen: the way ahead
    Mover,  // whoever is moving (Source::moves); not looked for: the way ahead
};
// How the picture goes over to a shot from the one before.
enum class Cut {
    Hard,
    Whip,  // the view swings out of one and on into the next
    Punch, // ... closes in, and opens out into the next
    Fade,  // a crossfade
    Dip,   // to black and back
};

// What of a swim a shot shows, in a style made for that (Style::swim).
enum class Moment {
    Splash, // into the water, best seen from the edge: a ramp drops as they hit it
    Plunge, // ... best with the camera going in too
    Again,  // the shot before's splash once more, from its start
    Under,
    Stroke
};

struct Step {
    int beats = 4;
    View view = View::Road;
    QString move; // a camera move's id (templates::); empty: a slow drift
    double speed = 1.0;
    Cut cut = Cut::Hard;
    // Its first half fast, dropping to real time on the beat.
    bool ramp = false;
    bool inset = false;  // the other way in a small pane
    bool flash = false;  // a flash of white on its first beat (a ramp's: where it drops)
    bool shake = false;  // the view shakes as it starts
    bool freeze = false; // stops half way, in black and white, with a line of text
    bool card = false;   // black, the video inside a line of text
    QString look;        // a colour look instead of the style's
    bool duo = false;    // the way ahead and the way back, half the frame each
    bool names = false;  // Order::Routine's: the exercise's line of the text over it
    // Words::Lines: a line of the text over it, the video going on under it.
    bool caption = false;
    // Black, the video inside a number: one more for each of these, as many as
    // there are lines, the line itself being the next caption's.
    bool number = false;
    bool after = false; // Order::Pairs: the second clip of the pair, else the first
    QString label;      // a few words of its own, small, near the top
    Moment moment = Moment::Stroke;
    // Instead of `move`: the view over the shot, `sec` being 0..1 of it.
    QList<templates::MoveKey> path;
};

// What a style is for, as the list of them is narrowed down by.
enum class Group {
    Action,   // fast, on the beat
    Business, // selling and announcing
    Memories, // trips, days, people
    Parties,  // lights, birthdays, Christmas
    Words,    // made around text or a song's words
    Training,
    Water, // swimming
};

struct Style {
    QString id; // stays the same across versions
    Group group = Group::Action;
    QString name;
    QString toolTip;
    double beatMs = 500.0; // without a song
    QList<Step> opening;   // then `pattern` again and again, then `ending`
    QList<Step> pattern;
    QList<Step> ending;
    enum class Order {
        Mixed,   // the clips by turns
        InOrder, // as recorded
        OneEach, // ... one moment of each
        OneTake, // one clip without a cut: `pattern`'s first step is all of it
        Pairs,   // two and two, the first of each before and the second after (Step::after)
        Routine  // an exercise after the other, as the clips are given: a line of
                 // Options::words and a clip each, sharing out the video; `pattern`
                 // starts anew with each of them
    };
    Order order = Order::Mixed;
    QString look;                   // a built-in colour look's id (LookPresets.h)
    std::optional<double> cameraDb; // the clips' own sound under a song; none: off
    double songDb = 0.0;            // the song's, under clips meant to be heard
    QString titlePreset;            // TitlePresets.h
    QString design;                 // Options::design, when none is asked for
    bool wordByWord = false;        // the title's words one a beat, then all of it
    QString dateText;               // over each clip's first shot; empty: none
    // Opens black: the title's words cut out of it one by one, the video
    // behind them, then a window opening to the whole frame. `openingBeats`
    // long, ending on a flash where the music gets going.
    bool cutout = false;
    int openingBeats = 0; // OneTake's; the others' is `opening`'s length
    int flashEvery = 0;   // beats between flashes after the opening; 0: none
    // How Options::words are written over the picture after the opening.
    enum class Words {
        Single,  // one at a time, in the upper part
        Stacked, // a few build up line by line, one of them big and in `accent`
        Karaoke, // a few at once, the one being sung in `accent`
        Lines,   // not sung: a line of the text on each freeze, card or exercise
        Rush     // not sung: the title and the text over and over, a word a card
    };
    Words words = Words::Single;
    bool wordsLead = false; // made for the song's words: they show large
    uint32_t accent = 0xffd400;
    double pulse = 0.0;       // the view jumps closer by this much on the beat
    int pulseEvery = 1;       // ... on every so many
    bool followsSong = false; // longer shots where it is quiet, shorter where it is loud,
                              // a flash where it picks up
    bool ridesFirst = false;  // clips filmed by hand only when there is little else
    QStringList openingWords; // `cutout`'s words, one a beat and no window; the title after
    QList<uint32_t> grounds;  // what `openingWords` are cut out of, by turns; none: black
    bool throughLast = false; // the view flies through the last of them
    bool bars = false;        // a film's black bars above and below
    bool months = false;      // the month's name where a new one starts
    bool yearTitle = false;   // without a title: the year the clips are from
    bool glitch = false;      // titles jump apart in cyan and red as they come
    bool largeTitles = false; // as large as fits, in a heavy font
    bool fadeToBlack = false; // over the last beats, under the end title
    // Made for the dark: shots with lamps or signs in it are fine, and the
    // clips and moments with the most lights to see (Source::lights) win.
    bool lights = false;
    // Made for training in front of a camera that stands still: the moments with
    // the most movement win (Source::moves), and flat clips zoom and shake too.
    bool training = false;
    // Made for a swim: each shot shows one of its moments (Source::swims,
    // Step::moment) for as long as there are any.
    bool swim = false;
    bool zoomsFlat = false; // flat clips zoom and shake as in one for training
    // Examples of a title and of the text for it, where the usual ones say little.
    QString titleHint;
    QString wordsHint;
    // What is in front of the picture (title::Cover::scenery).
    struct Scenery {
        title::Cover::Kind kind = title::Cover::Kind::Snow;
        bool throughout = true; // else while the titles at the start and the end are up
    };
    QList<Scenery> scenery;
};
const QList<Style> &styles();
const Style *findStyle(const QString &id);

struct Options {
    QString style;
    qint64 lengthMs = 30000;
    // Where in the song the video starts, to the nearest beat, or as late as
    // leaves the length; -1: where the music picks up.
    qint64 songFromMs = -1;
    unsigned seed = 0; // 0: the best moments; others trade some for variety
    QString title;     // empty: none
    QString endTitle;
    QString design; // how the titles are drawn; empty: the style's way
    // The words for a style that sings. Without times: one a beat.
    lyrics::Lyrics words;
    // How the song's words look: a line at a time, small, near the foot, or
    // large the style's way. Auto: large in a style made for them (wordsLead).
    enum class WordsLook {
        Auto,
        Small,
        Large
    };
    WordsLook wordsLook = WordsLook::Auto;
    double aspect = 9.0 / 16.0; // the frame's, for how large words can be
};

struct Shot {
    int source = 0;
    qint64 inMs = 0;  // source time
    qint64 endMs = 0; // where it ends on the timeline, from the start of the video
    double speed = 1.0;
    // Carries on from where the shot before ends in the same source.
    bool follows = false;
    // The view over the shot, seconds of the video, turned from `yawDeg`.
    QList<templates::MoveKey> keys;
    double yawDeg = 0.0;
    bool face = false; // turned to a face (Source::faces)
    // How far through the shot, 0..1, a face should be there to see, in the
    // whole frame or a pane; below 0: none is meant to.
    double faceAt = -1.0;
    bool lit = false;  // turned to lights (Source::lights), and follows them
    bool swim = false; // shows a moment of a swim (Source::swims)
    // In a flat clip `keys` are a zoom (their `zoom`, and a shake's yaw and
    // pitch) on this point of its picture, 0..1; none: shown as it is.
    double focusX = 0.5;
    double focusY = 0.5;
    // What the other pane of `inset` and `duo` looks at.
    double backYawDeg = 180.0;
    double backPitchDeg = 0.0;
    bool inset = false;
    bool duo = false;
    QString look; // instead of the style's
    // The transition into it.
    std::optional<Transition::Type> transition;
    qint64 transitionMs = 0;
};
struct Title {
    qint64 startMs = 0;
    qint64 spanMs = 0;
    QString preset;
    QString text;
    title::Cover cover; // over the whole frame, `preset` unused but for its font
    bool sung = false;  // comes and goes at once, in the upper part of the frame
    bool quiet = false; // ... one of a small line of them, in a plain font
    bool large = false; // as large as fits
    float scale = 1.0f; // `designed`: of the size that suits it
    // In a graphic design (`preset` is its), as large as suits it, `y` down
    // the frame; it breaks its own lines.
    bool designed = false;
    qint64 fadeInMs = 0;
    qint64 fadeOutMs = 0;
    float opacity = 1.0f;
    // A sung word's place and size, fractions of the frame's height; 0: the usual.
    float y = 0.0f;
    float size = 0.0f;
    inset::Motion motion;
    bool coloured = false; // in `rgb`
    // A copy under another title, moved across by `dx` (of the width), in
    // `rgb` (a glitch's cyan and red).
    bool ghost = false;
    float dx = 0.0f;
    uint32_t rgb = 0xffffff;
};
struct Plan {
    QList<Shot> shots; // empty: no source was long enough
    QList<Title> titles;
    qint64 songInMs = 0; // where in the song the video starts
    qint64 lengthMs = 0;
};
Plan plan(const QList<Source> &sources, const Song &song, const Options &options);
// Where in the song a video made with `options` starts (Plan::songInMs).
qint64 songStart(const Song &song, const Options &options);

} // namespace montage
