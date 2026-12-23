#pragma once

// The Templates tab's library: camera moves, and whole templates built from
// one (a move with a split, a look, a speed, a title). Applying one makes
// ordinary keyframes and clip settings: nothing about the template is kept,
// so what it made is edited, saved and exported like anything done by hand.
//
// A move is a list of views over time, each either the clip's own view turned
// and zoomed, or a shape of its own (a tiny planet, a tunnel) facing the same
// way. Times are the viewer's: a clip's speed stretches them into source time.

#include "KeyTrack.h"
#include "ReframeTrack.h"

#include <QList>
#include <QString>

#include <optional>

namespace templates {

// Where in the clip a move goes.
enum class Anchor {
    Playhead,  // starts at the playhead
    ClipStart, // opens the clip
    ClipEnd    // closes it
};

struct MoveKey {
    // What the view is made from: the clip's view at that moment, or a tiny
    // planet / a tunnel facing where that view faces.
    enum class Shape {
        View,
        Planet,
        Tunnel
    };
    double sec = 0.0;
    Shape shape = Shape::View;
    double yawDeg = 0.0; // turned by this much
    double pitchDeg = 0.0;
    double rollDeg = 0.0;
    double zoom = 1.0; // on the field of view; below 1 is closer (Shape::View)
    keytrack::Ease ease = keytrack::Ease::Linear;
};

struct Move {
    QString id; // stays the same across versions
    QString name;
    QString toolTip;
    Anchor anchor = Anchor::Playhead;
    QList<MoveKey> keys;   // by time, the first at 0
    double posterAt = 0.5; // the part of the move its still tile shows

    double seconds() const { return keys.isEmpty() ? 0.0 : keys.last().sec; }
};

struct Template {
    QString id; // never a move's
    QString name;
    QString toolTip;
    QString move;               // a move's id; empty: the view stays as it is
    double lengthFactor = 1.0;  // on the move's length
    bool insetOpposite = false; // a small pane looking the other way
    QString look;               // a built-in colour look's id (LookPresets.h)
    double speed = 0.0;         // the clip's speed; 0: as it is
    bool muteCamera = false;    // the clip's own sound off
    double steady = 0.0;        // Lean follow at this strength on a clip with
                                // stabilization off; 0: left off
    QString titlePreset;        // a title preset's id (TitlePresets.h); empty: none
    QString titleText;
    Anchor titleAt = Anchor::ClipStart;
};

const QList<Move> &moves();
const QList<Template> &all();
const Move *findMove(const QString &id);
const Template *find(const QString &id);

// The view `k` shows over `base`.
ReframePose poseOf(const MoveKey &k, const ReframePose &base);

// The shortest a move may get to fit its clip, on the timeline.
inline constexpr qint64 kMinMoveMs = 400;

struct Span {
    qint64 fromMs = 0; // the clip's source time
    qint64 toMs = 0;
};
// Where `move` goes on a clip that plays [trimInMs, trimOutMs] at `speed`,
// its length times `lengthFactor`: shortened to what the clip has room for.
// None if that is under kMinMoveMs.
std::optional<Span> place(const Move &move, qint64 trimInMs, qint64 trimOutMs, qint64 playheadMs,
                          double speed, double lengthFactor = 1.0);

// The keys of `move` over `span` of a clip whose path is `track`, `view`
// showing at `playheadMs`. The move goes on top of the path -- a tracked
// subject stays in the middle of a barrel roll -- unless the path is empty or
// the view was turned away from it: then on `view`.
QList<ReframeKey> keysFor(const Move &move, const Span &span, const ReframeTrack &track,
                          const ReframePose &view, qint64 playheadMs);

// The keyframe group keys over `span` belong in, as ReframeTrack::replaceSpan
// takes it: the one they'd break in two, their poses then `keys` under its
// offset; else 0.
int joinGroup(const ReframeTrack &track, const Span &span, QList<ReframeKey> &keys);

} // namespace templates
