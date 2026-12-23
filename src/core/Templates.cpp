#include "Templates.h"

#include "LookPresets.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace templates {
namespace {

constexpr double kDegToRad = std::numbers::pi / 180.0;

using Ease = keytrack::Ease;
using Shape = MoveKey::Shape;

QString tr(const char *text) { return QCoreApplication::translate("Templates", text); }

// Whole quarter turns, `turn` degrees in all of yaw or roll, from `startSec`
// on: a view turns the shorter way between two keys, so a full turn needs
// keys on the way. A segment that starts or ends at rest ramps over
// kSoftRamp of it and so covers less at the same pace: it gets the time that
// evens the pace out.
void addTurn(QList<MoveKey> &keys, double startSec, double lengthSec, MoveKey from, double yaw,
             double roll)
{
    const int quarters = std::max(2, int(std::lround((std::abs(yaw) + std::abs(roll)) / 90.0)));
    const double soft = 1.0 / (1.0 - keytrack::kSoftRamp / 2.0);
    const double total = quarters - 2 + 2 * soft;
    double at = 0.0;
    for (int i = 0; i <= quarters; ++i) {
        MoveKey k = from;
        k.sec = startSec + lengthSec * at / total;
        k.yawDeg += yaw * i / quarters;
        k.rollDeg += roll * i / quarters;
        keys.push_back(k);
        at += i == 0 || i == quarters - 1 ? soft : 1.0;
    }
}

MoveKey viewKey(double sec, double yaw = 0.0, double pitch = 0.0, double zoom = 1.0,
                Ease ease = Ease::Linear)
{
    return {sec, Shape::View, yaw, pitch, 0.0, zoom, ease};
}

MoveKey shapeKey(double sec, Shape shape, double yaw = 0.0, Ease ease = Ease::Linear)
{
    return {sec, shape, yaw, 0.0, 0.0, 1.0, ease};
}

QList<Move> makeMoves()
{
    QList<Move> list;
    const QString atPlayhead = QLatin1Char(' ') + tr("Starts at the playhead.");

    list.push_back(
        {QStringLiteral("planet-open"),
         tr("Planet opening"),
         tr("Opens the clip on a turning tiny planet and drops down into your view."),
         Anchor::ClipStart,
         {shapeKey(0.0, Shape::Planet, 140.0), shapeKey(1.4, Shape::Planet, 60.0), viewKey(3.2)},
         0.0});
    list.push_back(
        {QStringLiteral("planet-close"),
         tr("Planet ending"),
         tr("Ends the clip rising out of your view to a turning tiny planet."),
         Anchor::ClipEnd,
         {viewKey(0.0), shapeKey(1.8, Shape::Planet, 60.0), shapeKey(3.6, Shape::Planet, 160.0)},
         0.6});

    Move planetSpin{QStringLiteral("planet-spin"),
                    tr("Planet spin"),
                    tr("Up to a tiny planet, once round, and back down.") + atPlayhead,
                    Anchor::Playhead,
                    {viewKey(0.0)},
                    0.35};
    addTurn(planetSpin.keys, 1.2, 4.0, shapeKey(0.0, Shape::Planet), 360.0, 0.0);
    planetSpin.keys.push_back(viewKey(6.4, 360.0)); // on round, not back
    list.push_back(planetSpin);

    Move spin{QStringLiteral("spin"),
              tr("Spin 360°"),
              tr("Once all the way round at an even pace.") + atPlayhead,
              Anchor::Playhead,
              {},
              0.3};
    addTurn(spin.keys, 0.0, 4.0, viewKey(0.0), 360.0, 0.0);
    list.push_back(spin);

    Move roll{QStringLiteral("barrel-roll"),
              tr("Barrel roll"),
              tr("The picture rolls over once, like a plane.") + atPlayhead,
              Anchor::Playhead,
              {},
              0.15};
    addTurn(roll.keys, 0.0, 1.6, viewKey(0.0), 0.0, 360.0);
    list.push_back(roll);

    // Half round in two quarters, the second carrying on where the first got
    // up to speed.
    list.push_back(
        {QStringLiteral("look-back"),
         tr("Look back"),
         tr("Whips round to what is behind the view, holds, and whips back.") + atPlayhead,
         Anchor::Playhead,
         {viewKey(0.0, 0.0, 0.0, 1.0, Ease::In), viewKey(0.35, 90.0, 0.0, 1.0, Ease::Out),
          viewKey(0.7, 180.0), viewKey(2.4, 180.0, 0.0, 1.0, Ease::In),
          viewKey(2.75, 90.0, 0.0, 1.0, Ease::Out), viewKey(3.1)},
         0.5});
    list.push_back(
        {QStringLiteral("pull-back"),
         tr("Drone pull-back"),
         tr("Rises and widens like a drone flying off, and comes back.") + atPlayhead,
         Anchor::Playhead,
         {viewKey(0.0), viewKey(2.6, 0.0, -38.0, 1.8), viewKey(3.8, 0.0, -38.0, 1.8), viewKey(5.6)},
         0.55});
    list.push_back({QStringLiteral("crash-zoom"),
                    tr("Crash zoom"),
                    tr("Punches in on the middle of the view, holds, and lets go.") + atPlayhead,
                    Anchor::Playhead,
                    {viewKey(0.0, 0.0, 0.0, 1.0, Ease::In), viewKey(0.35, 0.0, 0.0, 0.42),
                     viewKey(1.5, 0.0, 0.0, 0.42), viewKey(2.0)},
                    0.4});
    list.push_back({QStringLiteral("sweep"),
                    tr("Sweep"),
                    tr("Looks slowly to one side, then to the other, and settles.") + atPlayhead,
                    Anchor::Playhead,
                    {viewKey(0.0), viewKey(2.0, 60.0), viewKey(5.0, -60.0), viewKey(7.0)},
                    0.3});
    list.push_back({QStringLiteral("push-in"),
                    tr("Slow push-in"),
                    tr("Closes in slowly and stays there.") + atPlayhead,
                    Anchor::Playhead,
                    {viewKey(0.0), viewKey(6.0, 0.0, 0.0, 0.62)},
                    1.0});
    list.push_back({QStringLiteral("tunnel"),
                    tr("Tunnel"),
                    tr("Looks up until the world closes into a ring round the sky, and falls "
                       "back out.") +
                        atPlayhead,
                    Anchor::Playhead,
                    {viewKey(0.0), shapeKey(1.6, Shape::Tunnel), shapeKey(3.0, Shape::Tunnel, 70.0),
                     viewKey(4.6)},
                    0.5});
    return list;
}

QList<Template> makeTemplates()
{
    QList<Template> list;
    {
        Template t;
        t.id = QStringLiteral("planet-intro");
        t.name = tr("Planet Intro");
        t.toolTip = tr("Opens on a tiny planet, drops down to the road, with a title popping up "
                       "over it.");
        t.move = QStringLiteral("planet-open");
        t.steady = 0.6;
        t.titlePreset = QStringLiteral("heading-pop");
        t.titleText = tr("MY RIDE");
        list.push_back(t);
    }
    {
        Template t;
        t.id = QStringLiteral("rider-reveal");
        t.name = tr("Rider Reveal");
        t.toolTip = tr("From the road, a whip round to the rider and back, with a teal and "
                       "orange look. Point the view at the road and put the playhead where the "
                       "reveal starts.");
        t.move = QStringLiteral("look-back");
        t.look = QString::fromLatin1(color::look::kTealOrange);
        t.steady = 0.6;
        list.push_back(t);
    }
    {
        Template t;
        t.id = QStringLiteral("reaction-ride");
        t.name = tr("Reaction Ride");
        t.toolTip = tr("Your view full-frame, and what is behind it in a small pane in the "
                       "corner: the road and your face. Click the small pane to aim it.");
        t.insetOpposite = true;
        t.steady = 0.6;
        list.push_back(t);
    }
    {
        Template t;
        t.id = QStringLiteral("orbit");
        t.name = tr("Orbit");
        t.toolTip = tr("Once slowly all the way round, under a deeper sky. Starts at the "
                       "playhead.");
        t.move = QStringLiteral("spin");
        t.lengthFactor = 2.0;
        t.look = QString::fromLatin1(color::look::kDeepSky);
        t.steady = 0.6;
        list.push_back(t);
    }
    {
        Template t;
        t.id = QStringLiteral("hyper-ride");
        t.name = tr("Hyper Ride");
        t.toolTip = tr("The clip at 8× with strong stabilization, its own sound off, ending on a "
                       "tiny planet. For long rides: 4 minutes play in 30 seconds.");
        t.move = QStringLiteral("planet-close");
        t.speed = 8.0;
        t.muteCamera = true;
        t.steady = 0.9;
        list.push_back(t);
    }
    {
        Template t;
        t.id = QStringLiteral("outro-planet");
        t.name = tr("Outro Planet");
        t.toolTip = tr("Ends the clip rising to a tiny planet, with a closing title over it.");
        t.move = QStringLiteral("planet-close");
        t.lengthFactor = 1.25;
        t.steady = 0.6;
        t.titlePreset = QStringLiteral("heading-pop");
        t.titleText = tr("THE END");
        t.titleAt = Anchor::ClipEnd;
        list.push_back(t);
    }
    return list;
}

// Whether two views look the same but for rounding.
bool sameView(const ReframePose &a, const ReframePose &b)
{
    const auto angle = [](float x, float y) {
        return std::abs(std::remainder(x - y, 2.0f * std::numbers::pi_v<float>)) < 1e-3f;
    };
    return angle(a.yaw, b.yaw) && angle(a.pitch, b.pitch) && angle(a.roll, b.roll) &&
           std::abs(a.fov - b.fov) < 1e-3 &&
           std::abs(view::distortionOf(a) - view::distortionOf(b)) < 1e-3 &&
           std::abs(a.panini - b.panini) < 1e-3f && std::abs(a.fisheye - b.fisheye) < 1e-3f;
}

} // namespace

ReframePose poseOf(const MoveKey &k, const ReframePose &base)
{
    ReframePose p = base;
    p.yaw += float(k.yawDeg * kDegToRad);
    if (k.shape == Shape::View) {
        p.pitch += float(k.pitchDeg * kDegToRad);
        p.roll += float(k.rollDeg * kDegToRad);
        if (k.zoom != 1.0)
            p.fov = std::clamp(p.fov * k.zoom, view::kMinFov, view::maxFov(p));
        return p;
    }
    // The Reframe section's Tiny planet and Tunnel.
    p.pitch = float((k.shape == Shape::Planet ? -89.0 : 89.0) * kDegToRad);
    p.roll = float(k.rollDeg * kDegToRad);
    p.fov = 300.0 * kDegToRad;
    p.distortion = 1.0f;
    p.panini = 0.0f;
    p.fisheye = 0.0f;
    return p;
}

const QList<Move> &moves()
{
    static const QList<Move> list = makeMoves();
    return list;
}

const QList<Template> &all()
{
    static const QList<Template> list = makeTemplates();
    return list;
}

const Move *findMove(const QString &id)
{
    for (const Move &m : moves())
        if (m.id == id)
            return &m;
    return nullptr;
}

const Template *find(const QString &id)
{
    for (const Template &t : all())
        if (t.id == id)
            return &t;
    return nullptr;
}

std::optional<Span> place(const Move &move, qint64 trimInMs, qint64 trimOutMs, qint64 playheadMs,
                          double speed, double lengthFactor)
{
    if (!(speed > 0.0))
        speed = 1.0;
    const qint64 at = std::clamp(playheadMs, trimInMs, trimOutMs);
    const qint64 room = trimOutMs - (move.anchor == Anchor::Playhead ? at : trimInMs);
    const qint64 length =
        std::min(room, qint64(std::llround(move.seconds() * lengthFactor * speed * 1000.0)));
    if (double(length) < double(kMinMoveMs) * speed)
        return std::nullopt;
    switch (move.anchor) {
    case Anchor::ClipStart:
        return Span{trimInMs, trimInMs + length};
    case Anchor::ClipEnd:
        return Span{trimOutMs - length, trimOutMs};
    case Anchor::Playhead:
        break;
    }
    return Span{at, at + length};
}

QList<ReframeKey> keysFor(const Move &move, const Span &span, const ReframeTrack &track,
                          const ReframePose &view, qint64 playheadMs)
{
    const bool onPath = !track.isEmpty() && sameView(track.sample(playheadMs), view);
    QList<ReframeKey> keys;
    for (const MoveKey &k : move.keys) {
        ReframeKey key;
        key.timeMs =
            span.fromMs + std::llround(double(span.toMs - span.fromMs) * k.sec / move.seconds());
        key.pose = poseOf(k, onPath ? track.sample(key.timeMs) : view);
        key.ease = k.ease;
        keys.push_back(key);
    }
    return keys;
}

int joinGroup(const ReframeTrack &track, const Span &span, QList<ReframeKey> &keys)
{
    const int group = track.groupAt(span.fromMs);
    if (group <= 0)
        return 0;
    bool before = false, after = false;
    for (const ReframeKey &k : track.keys()) {
        before = before || (k.group == group && k.timeMs < span.fromMs);
        after = after || (k.group == group && k.timeMs > span.toMs);
    }
    if (!before || !after)
        return 0;
    for (ReframeKey &k : keys)
        k.pose = withoutGroupOffset(k.pose, track.groupOffsetAt(group, k.timeMs));
    return group;
}

} // namespace templates
