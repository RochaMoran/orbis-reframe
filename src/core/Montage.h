#pragma once

// Create video's planner: from several clips, a song's beats and a style, a
// short video cut to the music -- which moment of which clip plays when, how
// fast, how the view moves over it and how it goes over to the next. Only a
// plan: the caller (MontageProject) puts it on a timeline as ordinary clips,
// keyframes, transitions and titles, so all of it is edited by hand after.
//
// The same input gives the same plan; Options::seed asks for another one.

#include "OutputSettings.h"
#include "Templates.h" // templates::MoveKey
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
    // Views found to show nothing worth seeing (a covered lens, the dark):
    // the moment, and the yaw looked at. Shots keep away from them.
    struct Dud {
        qint64 atMs = 0;
        double yawDeg = 0.0;
    };
    QList<Dud> duds;
};
// `energy` from a clip's lean and G-forces.
QList<float> energyOf(const MotionTelemetry &motion, qint64 durationMs);

// The song's beats, ms. None: cut at the style's own pace.
struct Song {
    qint64 durationMs = 0; // 0: no song
    QList<double> beatsMs;
    QList<float> loudness; // each beat's
    int downbeat = 0;      // the first beat of a bar
};

// What a shot looks at.
enum class View {
    Road,  // the way ahead
    Rider, // the way back
    Side,  // to one side, the other the next time
};
// How the picture goes over to a shot from the one before.
enum class Cut {
    Hard,
    Whip,  // the view swings out of one and on into the next
    Punch, // ... closes in, and opens out into the next
    Fade,  // a crossfade
    Dip,   // to black and back
};

struct Step {
    int beats = 4;
    View view = View::Road;
    QString move; // a camera move's id (templates::); empty: a slow drift
    double speed = 1.0;
    Cut cut = Cut::Hard;
    // Its first half fast, dropping to real time on the beat.
    bool ramp = false;
    bool inset = false; // the other way in a small pane
};

struct Style {
    QString id; // stays the same across versions
    QString name;
    QString toolTip;
    double beatMs = 500.0; // without a song
    QList<Step> opening;   // then `pattern` again and again, then `ending`
    QList<Step> pattern;
    QList<Step> ending;
    enum class Order {
        Mixed,   // the clips by turns
        InOrder, // as recorded
        OneEach  // ... one moment of each
    };
    Order order = Order::Mixed;
    QString look;                   // a built-in colour look's id (LookPresets.h)
    std::optional<double> cameraDb; // the clips' own sound under a song; none: off
    QString titlePreset;            // TitlePresets.h
    bool wordByWord = false;        // the title's words one a beat, then all of it
    QString dateText;               // over each clip's first shot; empty: none
};
const QList<Style> &styles();
const Style *findStyle(const QString &id);

struct Options {
    QString style;
    qint64 lengthMs = 30000;
    unsigned seed = 0; // 0: the best moments; others trade some for variety
    QString title;     // empty: none
    QString endTitle;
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
    bool inset = false;
    // The transition into it.
    std::optional<Transition::Type> transition;
    qint64 transitionMs = 0;
};
struct Title {
    qint64 startMs = 0;
    qint64 spanMs = 0;
    QString preset;
    QString text;
};
struct Plan {
    QList<Shot> shots; // empty: no source was long enough
    QList<Title> titles;
    qint64 songInMs = 0; // where in the song the video starts
    qint64 lengthMs = 0;
};
Plan plan(const QList<Source> &sources, const Song &song, const Options &options);

} // namespace montage
