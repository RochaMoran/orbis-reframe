// The Templates tab's library (Templates.h): every move and template is
// whole, moves go where they should on a clip and fit it, and the views they
// make start and end where the clip's own view is.

#include "support/ModelTest.h"

#include "LookPresets.h"
#include "Templates.h"

#include <QSet>

using namespace templates;

namespace {

constexpr double kDeg = std::numbers::pi / 180.0;

double angleBetween(double a, double b)
{
    return std::abs(std::remainder(a - b, 2.0 * std::numbers::pi));
}

bool near(const ReframePose &a, const ReframePose &b)
{
    return angleBetween(a.yaw, b.yaw) < 1e-3 && angleBetween(a.pitch, b.pitch) < 1e-3 &&
           angleBetween(a.roll, b.roll) < 1e-3 && std::abs(a.fov - b.fov) < 1e-3;
}

void testLibrary()
{
    QSet<QString> ids;
    for (const Move &m : moves()) {
        CHECK(!m.id.isEmpty() && !ids.contains(m.id) && !m.name.isEmpty() && !m.toolTip.isEmpty());
        ids.insert(m.id);
        CHECK(findMove(m.id) == &m && !find(m.id));
        CHECK(m.keys.size() >= 2 && m.keys.first().sec == 0.0 && m.seconds() > 1.0);
        for (int i = 1; i < m.keys.size(); ++i) {
            CHECK(m.keys[i].sec > m.keys[i - 1].sec);
            // A longer turn between two keys would go the other way round.
            CHECK(std::abs(m.keys[i].yawDeg - m.keys[i - 1].yawDeg) < 180.0 &&
                  std::abs(m.keys[i].rollDeg - m.keys[i - 1].rollDeg) < 180.0);
        }
    }
    for (const Template &t : all()) {
        CHECK(!t.id.isEmpty() && !ids.contains(t.id) && !t.name.isEmpty() && !t.toolTip.isEmpty());
        ids.insert(t.id);
        CHECK(find(t.id) == &t);
        CHECK(t.move.isEmpty() || findMove(t.move));
        CHECK(!t.move.isEmpty() || t.insetOpposite);
        CHECK(t.look.isEmpty() || color::look::isPreset(t.look.toStdString()));
    }
}

void testPlace()
{
    const Move &open = *findMove(QStringLiteral("planet-open"));
    const Move &close = *findMove(QStringLiteral("planet-close"));
    const Move &spin = *findMove(QStringLiteral("spin"));
    const auto ms = [](const Move &m) { return qint64(std::llround(m.seconds() * 1000)); };
    auto s = place(open, 5000, 65000, 30000, 1.0);
    CHECK(s && s->fromMs == 5000 && s->toMs == 5000 + ms(open));
    s = place(close, 5000, 65000, 30000, 1.0);
    CHECK(s && s->toMs == 65000 && s->fromMs == 65000 - ms(close));
    s = place(spin, 5000, 65000, 30000, 1.0, 2.0);
    CHECK(s && s->fromMs == 30000 && s->toMs == 30000 + 2 * ms(spin));
    // At 8x it takes as long to watch, so 8 times the source.
    s = place(close, 0, 600000, 0, 8.0);
    CHECK(s && s->toMs - s->fromMs == 8 * ms(close));
    // Less room: shorter; too little: not at all.
    s = place(spin, 0, 31000, 30000, 1.0);
    CHECK(s && s->fromMs == 30000 && s->toMs == 31000);
    CHECK(!place(spin, 0, 30100, 30000, 1.0));
    CHECK(!place(spin, 0, 32000, 30000, 8.0));
}

void testViews()
{
    ReframePose view;
    view.yaw = 0.7f;
    view.pitch = -0.1f;
    // Without a path: on the view on screen.
    for (const Move &m : moves()) {
        const auto span = place(m, 0, 60000, 20000, 1.0);
        CHECK(span.has_value());
        ReframeTrack track;
        track.replaceSpan(span->fromMs, span->toMs, keysFor(m, *span, ReframeTrack{}, view, 20000));
        CHECK(track.count() == m.keys.size());
        if (m.anchor != Anchor::ClipStart)
            CHECK(near(track.sample(span->fromMs), view));
        if (m.anchor != Anchor::ClipEnd && m.id != QLatin1String("push-in"))
            CHECK(near(track.sample(span->toMs), view));
    }
    // A spin really goes all the way round, at an even pace.
    const Move &spin = *findMove(QStringLiteral("spin"));
    const auto span = place(spin, 0, 60000, 0, 1.0);
    ReframeTrack track;
    track.replaceSpan(span->fromMs, span->toMs, keysFor(spin, *span, ReframeTrack{}, view, 0));
    double turned = 0.0, slowest = 1e9, fastest = 0.0;
    for (qint64 t = 0; t < span->toMs; t += 20) {
        const double step = std::remainder(double(track.sample(t + 20).yaw) - track.sample(t).yaw,
                                           2.0 * std::numbers::pi);
        CHECK(step >= -1e-6);
        turned += step;
        if (t > 500 && t < span->toMs - 500) {
            slowest = std::min(slowest, step);
            fastest = std::max(fastest, step);
        }
    }
    CHECK(std::abs(turned - 360.0 * kDeg) < 0.01);
    CHECK(fastest < slowest * 1.03);
}

// On a path -- a tracked subject -- the move follows it; a view turned away
// from the path is taken as it is.
void testOnPath()
{
    ReframeTrack path;
    ReframePose a, b;
    b.yaw = 1.0f;
    path.upsert(0, a, 0);
    path.upsert(10000, b, 0);
    const Move &roll = *findMove(QStringLiteral("barrel-roll"));
    const auto span = place(roll, 0, 10000, 4000, 1.0);
    CHECK(span.has_value());
    const auto keys = keysFor(roll, *span, path, path.sample(4000), 4000);
    for (const ReframeKey &k : keys)
        CHECK(angleBetween(k.pose.yaw, path.sample(k.timeMs).yaw) < 1e-4);
    ReframePose away = path.sample(4000);
    away.yaw += 0.5f;
    for (const ReframeKey &k : keysFor(roll, *span, path, away, 4000))
        CHECK(angleBetween(k.pose.yaw, away.yaw) < 1e-4);
}

// Inside a keyframe group the keys join it, under its offset, so the group
// stays one run and the views are the ones asked for.
void testInGroup()
{
    ReframeTrack path;
    QList<ReframeKey> tracked;
    for (int i = 0; i <= 10; ++i) {
        ReframeKey k;
        k.timeMs = i * 1000;
        k.pose.yaw = 0.05f * float(i);
        tracked.push_back(k);
    }
    const int group = path.replaceSpan(0, 10000, tracked, ReframeTrack::kNewGroup);
    GroupOffset offset;
    offset.yaw = 0.3f;
    path.setGroupOffset(group, 0, offset, 0);
    const Move &roll = *findMove(QStringLiteral("barrel-roll"));
    const auto span = place(roll, 0, 10000, 4000, 1.0);
    QList<ReframeKey> keys = keysFor(roll, *span, path, path.sample(4000), 4000);
    const QList<ReframeKey> wanted = keys;
    CHECK(joinGroup(path, *span, keys) == group);
    path.replaceSpan(span->fromMs, span->toMs, keys, group);
    for (const ReframeKey &k : path.keys())
        CHECK(k.group == group);
    for (const ReframeKey &k : wanted)
        CHECK(near(path.sample(k.timeMs), k.pose));
    // Past the group's last key there's nothing to join.
    QList<ReframeKey> end = wanted;
    CHECK(joinGroup(path, {9000, 11000}, end) == 0);
}

} // namespace

int main()
{
    testLibrary();
    testPlace();
    testViews();
    testOnPath();
    testInGroup();
    return modeltest::finish("templates_test");
}
