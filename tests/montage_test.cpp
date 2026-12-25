// Create video's planner (montage::plan): every style over one, two and many
// clips, with and without a song -- the shots fill the video on its beats,
// stay inside their clips, take the busy moments and skip gaps; the same seed
// gives the same video and another a different one.

#include "support/ModelTest.h"

#include "Montage.h"
#include "MotionTelemetry.h"
#include "Templates.h"

#include <QMap>
#include <QSet>

using namespace montage;

namespace {

Song steadySong(double beatMs, int beats)
{
    Song s;
    for (int i = 0; i < beats; ++i) {
        s.beatsMs.push_back(300.0 + i * beatMs);
        s.loudness.push_back(i < 40 ? 0.1f : 0.5f); // it gets going at beat 40
    }
    s.durationMs = qint64(300.0 + beats * beatMs);
    return s;
}

QList<Source> clips(int n, qint64 ms = 60000)
{
    QList<Source> out;
    for (int i = 0; i < n; ++i) {
        Source s;
        s.durationMs = ms;
        s.fps = 59.94;
        s.roadYawDeg = 10.0 * i;
        out.push_back(s);
    }
    return out;
}

void checkPlan(const Plan &p, const QList<Source> &sources, const Song &song, const char *what)
{
    bool ok = !p.shots.isEmpty() && p.shots.last().endMs == p.lengthMs;
    qint64 at = 0;
    for (int i = 0; i < p.shots.size(); ++i) {
        const Shot &s = p.shots[i];
        const Source &src = sources[s.source];
        ok = ok && s.endMs > at && s.inMs >= 0;
        const double needMs = double(s.endMs - at) * s.speed;
        ok = ok && double(s.inMs) + needMs <= double(src.durationMs) + 2.0;
        ok = ok && s.speed >= ClipItem::kMinSpeed && s.speed <= ClipItem::kMaxSpeed;
        ok = ok && (!s.follows || (i > 0 && p.shots[i - 1].source == s.source));
        if (src.flat && s.keys.isEmpty()) {
            ok = ok && !s.inset;
        } else {
            ok = ok && s.keys.size() >= 2 && s.keys.first().sec == 0.0 &&
                 std::abs(s.keys.last().sec * 1000.0 - double(s.endMs - at)) < 2.0;
            for (int k = 1; k < s.keys.size(); ++k)
                ok = ok && s.keys[k].sec > s.keys[k - 1].sec;
        }
        if (!song.beatsMs.isEmpty()) { // each cut on a beat (or half way to the next)
            double off = 1e9;
            const double beat = song.beatsMs[1] - song.beatsMs[0];
            for (double b : song.beatsMs)
                for (double half : {0.0, beat / 2.0})
                    off = std::min(off, std::abs(b + half - double(p.songInMs + s.endMs)));
            ok = ok && off < 3.0;
        }
        at = s.endMs;
    }
    for (const Title &t : p.titles)
        ok = ok && t.startMs >= 0 && t.spanMs > 0 && t.startMs + t.spanMs <= p.lengthMs + 1;
    if (!ok)
        std::printf("      %s\n", what);
    CHECK(ok);
}

void testEveryStyle()
{
    CHECK(styles().size() == 51 && styles().first().id == QStringLiteral("lyric-ride"));
    for (const Style &style : styles()) {
        CHECK(style.order != Style::Order::OneTake || style.pattern.size() == 1);
        for (const Step &s : style.opening + style.pattern + style.ending)
            CHECK(s.move.isEmpty() || templates::findMove(s.move));
        for (int n : {1, 2, 7, 40})
            for (qint64 length : {15000, 30000, 60000})
                for (int kind = 0; kind < 4; ++kind) {
                    // None, a middling song, a fast and a slow one.
                    const Song song = kind == 0   ? Song{}
                                      : kind == 1 ? steadySong(468.75, 400)
                                      : kind == 2 ? steadySong(300.0, 600)
                                                  : steadySong(900.0, 300);
                    QList<Source> sources = clips(n);
                    if (n == 7)
                        sources[3].flat = true;
                    Options o;
                    o.style = style.id;
                    o.lengthMs = length;
                    o.title = QStringLiteral("SUNDAY RIDE");
                    o.endTitle = QStringLiteral("THE END");
                    const Plan p = plan(sources, song, o);
                    const QByteArray what = QStringLiteral("%1, %2 clips, %3 s, song %4")
                                                .arg(style.id)
                                                .arg(n)
                                                .arg(length / 1000)
                                                .arg(kind)
                                                .toUtf8();
                    checkPlan(p, sources, song, what.constData());
                    CHECK(p.shots.isEmpty() || songStart(song, o) == p.songInMs);
                    CHECK(std::abs(p.lengthMs - length) < 2000);
                }
    }
}

// The words of a song, on its beats or its times, and what an opening and the
// months put on the frame.
void testWordsAndCovers()
{
    using Kind = title::Cover::Kind;
    Options o;
    o.style = QStringLiteral("lyric-ride");
    o.title = QStringLiteral("YOU SHOULD KNOW");
    o.endTitle = QStringLiteral("BYE");
    o.words = lyrics::parse(QStringLiteral("one two three four five six seven eight"));
    const Song song = steadySong(500.0, 400);
    const Plan p = plan(clips(3), song, o);
    CHECK(p.shots.size() == 1); // no cut
    int letters = 0, windows = 0, flashes = 0;
    qint64 opened = 0;
    QStringList sung;
    for (const Title &t : p.titles) {
        letters += t.cover.kind == Kind::Letters;
        if (t.cover.kind == Kind::Window) {
            ++windows;
            opened = std::max(opened, t.startMs + t.spanMs);
            CHECK(t.startMs >= 0);
        }
        flashes += t.cover.kind == Kind::Plain && t.cover.rgb == 0xffffff;
        if (t.sung) {
            sung << t.text;
            CHECK(t.startMs >= opened && t.spanMs >= 100 && !t.cover.on());
        }
    }
    CHECK(letters == 3 && windows == 4 && flashes >= 3);
    CHECK(sung.size() == 8 && sung.first() == QStringLiteral("ONE"));

    // With times: at them, less where in the song the video starts.
    o.words.timed = true;
    o.words.words = {
        {double(p.songInMs) + 12000.0, double(p.songInMs) + 12400.0, QStringLiteral("now")}};
    int found = 0;
    for (const Title &t : plan(clips(3), song, o).titles)
        if (t.sung) {
            ++found;
            CHECK(t.startMs == 12000 && t.spanMs == 400);
        }
    CHECK(found == 1);

    // Every style, words and lines of text with and without times: nothing
    // past the end, and words of a few at a time never on each other.
    for (const Style &style : styles())
        for (bool timed : {false, true})
            for (qint64 length : {15000, 30000}) {
                Options w;
                w.style = style.id;
                w.lengthMs = length;
                w.title = QStringLiteral("SUNDAY RIDE");
                w.endTitle = QStringLiteral("BYE");
                w.wordsLook =
                    length == 15000 ? Options::WordsLook::Auto : Options::WordsLook::Large;
                w.words = lyrics::parse(
                    timed ? QStringLiteral("[00:01]one two three\n[00:14]four five, six seven\n"
                                           "[00:22]eight nine ten eleven")
                          : QStringLiteral("this road is mine\nnever slow down\nlet it go"));
                const QList<Source> from = clips(3);
                const Plan made = plan(from, song, w);
                checkPlan(made, from, song, qPrintable(style.id));
                int text = 0;
                qint64 sungFrom = made.lengthMs;
                for (const Title &a : made.titles)
                    if (a.sung && !a.ghost && style.words != Style::Words::Lines)
                        sungFrom = std::min(sungFrom, a.startMs);
                for (int i = 0; i < made.titles.size(); ++i) {
                    const Title &a = made.titles[i];
                    // The opening's title is gone when the words come.
                    if (!a.sung && !a.ghost && !a.cover.on() && a.text.contains(u"SUNDAY"))
                        CHECK(a.startMs + a.spanMs <= sungFrom + 1);
                    text += a.sung || a.cover.kind == Kind::Letters ||
                            (a.designed && !a.text.contains(u"SUNDAY") && !a.text.contains(u"BYE"));
                    for (int k = i + 1; k < made.titles.size(); ++k) {
                        const Title &b = made.titles[k];
                        CHECK(!a.sung || !b.sung || a.ghost || b.ghost || a.y != b.y ||
                              a.startMs + a.spanMs <= b.startMs ||
                              b.startMs + b.spanMs <= a.startMs);
                    }
                }
                CHECK(text > 0 || (timed && style.words == Style::Words::Lines));
            }

    // Small: a line as it is written while it is sung, on as many as two rows.
    {
        Options w;
        w.style = QStringLiteral("full-throttle");
        w.songFromMs = 20000;
        const qint64 in = plan(clips(3), song, w).songInMs;
        const auto at = [&](double ms) { return lyrics::Line{double(in) + ms, {}}; };
        QList<lyrics::Line> lines{at(0), at(12000), at(15000), at(18000)};
        lines[1].text = QStringLiteral("Down by the river, we ride");
        lines[2].text = QStringLiteral(
            "and a line that goes on for so long that no two rows of it are ever enough");
        w.words = lyrics::parse(lyrics::withTimes(lines));
        QList<Title> shown;
        for (const Title &t : plan(clips(3), song, w).titles)
            if (t.sung)
                shown << t;
        CHECK(shown.size() >= 3);
        CHECK(!shown.isEmpty() && std::abs(shown[0].startMs - 12000) <= 10 &&
              std::abs(shown[0].spanMs - 3000) <= 20 &&
              shown[0].text == QStringLiteral("Down by the river, we ride"));
        for (const Title &t : shown)
            CHECK(t.text.size() > 20 && t.spanMs >= 900); // none a last word alone
        for (const Title &t : shown)
            CHECK(t.quiet && t.size < 0.05f && t.y > 0.7f && t.text.count(u'\n') <= 1);
        w.wordsLook = Options::WordsLook::Large;
        for (const Title &t : plan(clips(3), song, w).titles)
            CHECK(!t.quiet);
    }

    // Lines, their times and back; headings are no words.
    {
        const QString pasted = QStringLiteral("[Verse 1: Someone]\nfirst line\n\nsecond line\n");
        CHECK(lyrics::parse(pasted).words.size() == 4 && lyrics::parse(pasted).lines.size() == 2);
        QList<lyrics::Line> lines = lyrics::linesOf(pasted);
        CHECK(lines.size() == 2 && lines[0].ms < 0.0 && lines[0].text == u"first line");
        lines[1].ms = 72340.0;
        const QString lrc = lyrics::withTimes(lines);
        CHECK(lrc == QStringLiteral("first line\n[01:12.34]second line\n"));
        const lyrics::Lyrics timed = lyrics::parse(lrc);
        CHECK(timed.timed && timed.words.size() == 2 &&
              std::abs(timed.words[0].fromMs - 72340.0) < 1.0);
        lines =
            lyrics::linesOf(QStringLiteral("[ar:X]\n[00:30][00:10.5]again\n[00:20]<00:20>once"));
        CHECK(lines.size() == 3 && std::abs(lines[0].ms - 10500.0) < 1.0 &&
              lines[1].text == u"once" && std::abs(lines[2].ms - 30000.0) < 1.0);
    }

    // A countdown is a number a beat, right after each other.
    {
        Options w;
        w.style = QStringLiteral("countdown");
        const Plan made = plan(clips(4), steadySong(500.0, 80), w);
        QStringList counted;
        for (const Title &t : made.titles)
            if (t.cover.kind == Kind::Letters) {
                CHECK(std::abs(t.startMs - 500 * counted.size()) <= 20);
                CHECK(std::abs(t.spanMs - 500) <= 20);
                counted << t.text;
            }
        CHECK(counted.size() == 4 && counted.first() == QLatin1String("3"));
    }

    // Another flies through its last number, each cut out of its own colour.
    {
        Options w;
        w.style = QStringLiteral("blast-off");
        QList<Title> counted;
        for (const Title &t : plan(clips(4), steadySong(500.0, 80), w).titles)
            if (t.cover.kind == Kind::Letters)
                counted << t;
        CHECK(counted.size() == 5 && counted.last().text == QLatin1String("1"));
        for (int i = 0; i + 1 < counted.size(); ++i)
            CHECK(counted[i].cover.move == title::Cover::Move::Stack &&
                  counted[i].cover.rgb != counted[i + 1].cover.rgb);
        CHECK(counted.last().cover.move == title::Cover::Move::Through);
    }

    // The words between the shots: the title's and the text's by turns, a
    // beat each.
    {
        Options w;
        w.style = QStringLiteral("word-rush");
        w.title = QStringLiteral("SUNDAY RIDE");
        w.words = lyrics::parse(QStringLiteral("never slow down"));
        QStringList cards;
        for (const Title &t : plan(clips(4), steadySong(500.0, 80), w).titles)
            if (t.cover.kind == Kind::Letters)
                cards << t.text;
        CHECK(cards.size() >= 7 &&
              cards.mid(0, 7) ==
                  QStringList({"SUNDAY", "RIDE", "NEVER", "SLOW", "DOWN", "SUNDAY", "RIDE"}));
    }

    // Where the song picks up there is a flash, and what was filmed by hand
    // stays out while there are rides.
    {
        Song rising = steadySong(500.0, 80);
        for (int i = 0; i < 80; ++i)
            rising.loudness[i] = i < 40 ? 0.2f : 0.6f;
        QList<Source> mixed = clips(4);
        mixed[1].ride = false;
        Options w;
        w.style = QStringLiteral("velocity");
        for (const Shot &s : plan(mixed, rising, w).shots)
            CHECK(s.source != 1);
        mixed[0].ride = mixed[2].ride = mixed[3].ride = false;
        QSet<int> used;
        for (const Shot &s : plan(mixed, rising, w).shots)
            used.insert(s.source);
        CHECK(used.size() == 4);
    }

    // A year: its own title, and each month's name once, in order.
    QList<Source> year = clips(6);
    for (int i = 0; i < 6; ++i) {
        year[i].year = 2026;
        year[i].month = 1 + i / 2;
    }
    Options r;
    r.style = QStringLiteral("year-recap");
    r.lengthMs = 60000;
    QStringList months, cut;
    for (const Title &t : plan(year, song, r).titles) {
        if (t.large)
            months << t.text;
        if (t.cover.kind == Kind::Letters)
            cut << t.text;
    }
    CHECK(cut == QStringList{QStringLiteral("2026")});
    CHECK(months.size() == 3 && months.removeDuplicates() == 0);
}

void testMoments()
{
    // Two busy stretches, one marked; a gap where it would else look.
    QList<Source> one = clips(1, 300000);
    one[0].energy = QList<float>(600, 0.1f);
    for (int i = 200; i < 260; ++i)
        one[0].energy[i] = 2.0f;
    one[0].marks = {200000};
    Options o;
    o.style = QStringLiteral("moto-hype");
    o.lengthMs = 15000;
    const Plan p = plan(one, steadySong(468.75, 400), o);
    int busy = 0, marked = 0;
    for (const Shot &s : p.shots) {
        busy += s.inMs >= 97000 && s.inMs <= 131000;
        marked += s.inMs <= 200000 && s.inMs >= 188000;
    }
    CHECK(busy >= 3 && marked >= 1);
    one[0].gaps = {{90000, 140000}};
    const Plan around = plan(one, steadySong(468.75, 400), o);
    for (const Shot &s : around.shots)
        CHECK(s.inMs >= 140000 || s.inMs < 90000);
    // A view found dark isn't shown again near there.
    QList<Source> dull = clips(1);
    const Plan before = plan(dull, {}, o);
    for (const Shot &s : before.shots)
        dull[0].duds.push_back({s.inMs, s.yawDeg});
    const Plan after = plan(dull, {}, o);
    int again = 0;
    for (int i = 0; i < before.shots.size() && i < after.shots.size(); ++i)
        again += before.shots[i].inMs == after.shots[i].inMs;
    CHECK(again <= 2);
    // Hands on the camera at both ends move it the most; that isn't riding.
    QList<Source> handled = clips(1, 120000);
    handled[0].energy = QList<float>(240, 0.1f);
    for (int i = 0; i < 16; ++i)
        handled[0].energy[i] = handled[0].energy[239 - i] = 2.0f;
    for (unsigned seed : {0u, 1u, 2u, 3u}) {
        Options h = o;
        h.seed = seed;
        for (const Shot &s : plan(handled, steadySong(468.75, 400), h).shots)
            CHECK(s.inMs >= 8000 && s.inMs < 112000);
    }
    // The music gets going at beat 40: the video starts just before it.
    CHECK(p.songInMs > 300 + 28 * 468 && p.songInMs <= 300 + 40 * 469);
    // Asked for a place in the song: its nearest beat, whatever the version;
    // too near the end, as late as the video still fits.
    const Song song = steadySong(468.75, 400);
    for (unsigned seed : {0u, 5u}) {
        o.seed = seed;
        for (qint64 from : {0, 61000}) {
            o.songFromMs = from;
            const Plan asked = plan(one, song, o);
            CHECK(std::abs(asked.songInMs - from) <= 301);
            checkPlan(asked, one, song, "song start");
        }
        o.songFromMs = 10000000;
        const Plan late = plan(one, song, o);
        CHECK(late.lengthMs > 13000 && late.songInMs > 150000);
        CHECK(late.songInMs + late.lengthMs <= song.durationMs);
    }
    // Without a beat too.
    Song flat;
    flat.durationMs = 60000;
    o.songFromMs = 20000;
    CHECK(plan(one, flat, o).songInMs == 20000);
    o.songFromMs = 59000;
    const Plan end = plan(one, flat, o);
    CHECK(end.songInMs > 40000 && end.songInMs + end.lengthMs <= 60000);
}

// Shots of the rider turn to the face seen, in the clips and at the moments
// with one, and framed on it.
void testFaces()
{
    QList<Source> some = clips(4);
    const auto look = [](Source &s, double yaw, const QList<bool> &seen) {
        for (int i = 0; i < seen.size(); ++i)
            s.faces.push_back(
                {s.durationMs * (2 * i + 1) / (2 * seen.size()), seen[i], yaw, 20.0, 16.0});
    };
    look(some[0], 150.0, {true, true, false, true});
    look(some[1], -170.0, {true, true, true, true});
    look(some[2], 0.0, {false, false, false, false}); // the camera behind the rider
    look(some[3], 0.0, {false, false, false, false});
    const Song song = steadySong(468.75, 400);
    for (const Style &style : styles()) {
        Options o;
        o.style = style.id;
        const Plan p = plan(some, song, o);
        checkPlan(p, some, song, qPrintable(style.id));
        int faces = 0;
        for (int i = 0; i < p.shots.size(); ++i) {
            const Shot &s = p.shots[i];
            faces += s.face || ((s.inset || s.duo) && s.source < 2);
            if (!s.face)
                continue;
            CHECK(s.source < 2 && s.yawDeg == some[s.source].faces[0].yawDeg);
            const qint64 from = i ? p.shots[i - 1].endMs : 0;
            const qint64 middle = s.inMs + qint64(double(s.endMs - from) * s.speed / 2.0);
            CHECK(s.source != 0 || std::abs(middle - 37500) > 7000);
            for (const templates::MoveKey &k : s.keys)
                CHECK(k.shape != templates::MoveKey::Shape::View || k.pitchDeg > 8.0);
        }
        if (style.order == Style::Order::Mixed)
            CHECK(style.lights || style.training || faces >= 3);
        for (const Shot &s : p.shots)
            if ((s.inset || s.duo) && s.source < 2)
                CHECK(s.backYawDeg == some[s.source].faces[0].yawDeg && s.backPitchDeg > 10.0);
    }
    // A face always in one direction is a rider's; now here, now there isn't.
    CHECK(riderYawDeg(some[1]) &&
          std::abs(std::remainder(*riderYawDeg(some[1]) + 170.0, 360.0)) < 0.01);
    CHECK(!riderYawDeg(some[2]) && !riderYawDeg(clips(1)[0]));
    Source beach = clips(1)[0];
    for (int i = 0; i < 6; ++i)
        beach.faces.push_back({i * 1000, true, i * 60.0, 0.0, 12.0});
    CHECK(!riderYawDeg(beach));
    // No faces anywhere: as before, back along the road.
    Options o;
    o.style = QStringLiteral("moto-hype");
    int back = 0;
    for (const Shot &s : plan(clips(3), song, o).shots) {
        CHECK(!s.face);
        back += std::abs(std::remainder(s.yawDeg - 10.0 * s.source - 180.0, 360.0)) < 0.01;
    }
    CHECK(back >= 2);
}

void testVersions()
{
    const QList<Source> sources = clips(5);
    const Song song = steadySong(468.75, 400);
    Options o;
    o.style = QStringLiteral("moto-hype");
    const auto starts = [&](unsigned seed) {
        o.seed = seed;
        QList<qint64> out;
        for (const Shot &s : plan(sources, song, o).shots)
            out << s.source * 1000000 + s.inMs;
        return out;
    };
    CHECK(starts(0) == starts(0) && starts(3) == starts(3));
    CHECK(starts(0) != starts(1) && starts(1) != starts(2));
    // All the clips are in it.
    QSet<int> seen;
    o.seed = 0;
    for (const Shot &s : plan(sources, song, o).shots)
        seen.insert(s.source);
    CHECK(seen.size() == 5);
}

void testOrder()
{
    Options o;
    o.style = QStringLiteral("day-recap");
    const Plan recap = plan(clips(6), steadySong(500.0, 400), o);
    int last = -1;
    for (const Shot &s : recap.shots) {
        CHECK(s.source == last || s.source == last + 1);
        last = s.source;
    }
    CHECK(last == 5);
    o.style = QStringLiteral("road-trip");
    last = 0;
    for (const Shot &s : plan(clips(4), steadySong(500.0, 400), o).shots) {
        CHECK(s.source >= last);
        last = s.source;
    }
    // Clips too short to use are left out; none left, no video.
    CHECK(plan(clips(3, 900), {}, o).shots.isEmpty());
    CHECK(plan({}, {}, o).shots.isEmpty());
}

// The titles in a design, whichever the style or the caller asks for, and the
// words of one cut out of black.
void testDesigns()
{
    for (const Style &style : styles()) {
        CHECK(title::designFromId(style.design) != title::Design::None || findCutout(style.design));
        for (const char *design : {"", "neon", kCutoutDesign, "cutout-through", "cutout-split",
                                   "cutout-wall", "cutout-colour", "cutout-paper", kPlainDesign}) {
            Options o;
            o.style = style.id;
            o.title = QStringLiteral("SUNDAY RIDE");
            o.endTitle = QStringLiteral("THE END");
            o.design = QString::fromLatin1(design);
            const Song song = steadySong(468.75, 400);
            const Plan p = plan(clips(4), song, o);
            checkPlan(p, clips(4), song, qPrintable(style.id + o.design));
            const QString wanted = o.design.isEmpty() ? style.design : o.design;
            bool end = false, word = false;
            for (const Title &t : p.titles) {
                const bool cut = t.cover.kind == title::Cover::Kind::Letters;
                CHECK(!t.designed || t.preset == QStringLiteral("design-") + wanted);
                end |= t.text.contains(QStringLiteral("END")) &&
                       (findCutout(wanted)                      ? cut
                        : wanted == QLatin1String(kPlainDesign) ? !t.designed && !cut
                                                                : t.designed);
                word |= cut && t.text == QStringLiteral("SUNDAY");
            }
            CHECK(end);
            if (wanted == QLatin1String(kCutoutDesign) && style.words != Style::Words::Lines &&
                style.openingWords.isEmpty())
                CHECK(word);
            // A moving one is up long enough to be read.
            for (const Title &t : p.titles)
                CHECK(t.cover.move == title::Cover::Move::None ||
                      t.cover.move == title::Cover::Move::Stack || t.spanMs >= 450);
        }
    }
}

// Lines over shots that go on, a number before each, a clip before and one
// after, and flat clips that zoom.
void testBusiness()
{
    const Song song = steadySong(500.0, 400);
    const auto from = [](const Plan &p, const Title &t) {
        for (const Shot &s : p.shots)
            if (s.endMs > t.startMs + 5)
                return s;
        return Shot{};
    };
    QList<Source> flat = clips(6);
    for (Source &s : flat)
        s.flat = true;
    for (const Style &style : styles()) {
        const auto has = [&](bool Step::*what) {
            const QList<Step> all = style.opening + style.pattern + style.ending;
            return std::any_of(all.begin(), all.end(), [&](const Step &s) { return s.*what; });
        };
        if (!has(&Step::caption))
            continue;
        Options o;
        o.style = style.id;
        o.lengthMs = 45000;
        o.title = QStringLiteral("THE TITLE");
        o.words = lyrics::parse(QStringLiteral("line one\nline two\nline three"));
        for (const QList<Source> &some : {clips(6), flat}) {
            const Plan p = plan(some, song, o);
            checkPlan(p, some, song, qPrintable(style.id));
            // Each once, in order, the title the first; none on another.
            QStringList seen;
            qint64 end = -1;
            for (const Title &t : p.titles) {
                if (t.cover.on() || t.text == QStringLiteral("BEFORE") ||
                    t.text == QStringLiteral("AFTER"))
                    continue;
                CHECK(t.startMs >= end && t.spanMs >= 900 && t.designed);
                end = t.startMs + t.spanMs;
                seen << t.text.toUpper();
            }
            CHECK(seen == QStringList({"THE TITLE", "LINE ONE", "LINE TWO", "LINE THREE"}));
            CHECK(end * 2 > p.lengthMs || has(&Step::number)); // spread, not all at the start
            if (some[0].flat && style.zoomsFlat)
                for (const Shot &s : p.shots)
                    CHECK(s.keys.size() >= 2);
        }
        if (has(&Step::number)) {
            QStringList counted;
            for (const Title &t : plan(clips(6), song, o).titles)
                if (t.cover.kind == title::Cover::Kind::Letters)
                    counted << t.text;
            CHECK(counted == QStringList({"1", "2", "3"}));
        }
        if (style.order == Style::Order::Pairs) {
            const Plan p = plan(clips(6), song, o);
            int before = 0, after = 0;
            for (const Title &t : p.titles) {
                const int source = from(p, t).source;
                if (t.text == QStringLiteral("BEFORE"))
                    CHECK((++before, source % 2 == 0));
                if (t.text == QStringLiteral("AFTER"))
                    CHECK((++after, source % 2 == 1));
            }
            CHECK(before >= 3 && after >= 3);
            QSet<int> used;
            for (const Shot &s : p.shots)
                used.insert(s.source);
            CHECK(used.size() == 6);
        }
    }
}

// The lines on a style's stops are in the design asked for, also in one the
// video shows through.
void testDesignOnStops()
{
    for (const char *styleId : {"gym-hype", "freeze-frame"})
        for (const char *design : {"", "neon", kCutoutDesign, "cutout-through", "cutout-split",
                                   "cutout-wall", "cutout-colour", "cutout-paper"}) {
            Options o;
            o.style = QString::fromLatin1(styleId);
            o.design = QString::fromLatin1(design);
            o.words = lyrics::parse(QStringLiteral("PUSH\nAGAIN"));
            const Song song = steadySong(468.75, 400);
            const Plan p = plan(clips(4), song, o);
            checkPlan(p, clips(4), song, qPrintable(o.style + o.design));
            int lines = 0;
            for (const Title &t : p.titles) {
                if (t.text != QStringLiteral("PUSH") && t.text != QStringLiteral("AGAIN"))
                    continue;
                ++lines;
                CHECK(findCutout(o.design) ? t.cover.kind == title::Cover::Kind::Letters
                                           : t.designed);
            }
            CHECK(lines == 2);
        }
}

// Two styles made from the same clips: much of what they show differs, and
// what each shows is still the busy part of the clips.
void testTaste()
{
    QList<Source> some = clips(5, 300000);
    unsigned n = 7;
    double all = 0.0;
    for (Source &s : some) {
        double level = 0.4;
        for (int i = 0; i < int(s.durationMs / kSliceMs); ++i) {
            n = n * 1103515245u + 12345u;
            level = 0.9 * level + 0.1 * (double((n >> 16) & 0x7fff) / 32767.0 * 1.6 - 0.2);
            s.energy.push_back(float(level));
            all += level;
        }
    }
    all /= 5.0 * 600.0;
    const Song song = steadySong(468.75, 400);
    QList<QSet<int>> shown; // the slices of each style's video
    double picked = 0.0;
    int slices = 0;
    for (const Style &style : styles()) {
        Options o;
        o.style = style.id;
        const Plan p = plan(some, song, o);
        QSet<int> have;
        qint64 from = 0;
        for (const Shot &s : p.shots) {
            const qint64 to = s.inMs + qint64(double(s.endMs - from) * s.speed);
            for (qint64 at = s.inMs / kSliceMs; at <= to / kSliceMs; ++at)
                if (at < some[s.source].energy.size()) {
                    have.insert(s.source * 100000 + int(at));
                    picked += some[s.source].energy[at];
                    ++slices;
                }
            from = s.endMs;
        }
        shown.push_back(have);
    }
    double shared = 0.0;
    int pairs = 0;
    for (int i = 0; i < shown.size(); ++i)
        for (int j = i + 1; j < shown.size(); ++j, ++pairs)
            shared += double((shown[i] & shown[j]).size()) /
                      double(std::min(shown[i].size(), shown[j].size()));
    shared /= pairs;
    std::printf("two styles share %.0f%% of what they show; activity %.2f of the clips' %.2f\n",
                100.0 * shared, picked / slices, all);
    CHECK(shared < 0.25);
    CHECK(picked / slices > all);
}

void testEnergy()
{
    orbiscore::MotionTrack t;
    t.travelFit = 0.6;
    t.travelYawDeg = 30.0;
    for (int i = 0; i < 1500; ++i) { // standing, straight on, a corner
        t.leanDeg.push_back(i < 500 ? 0.0f : i < 1000 ? float(std::sin(i * 0.1)) : 25.0f);
        t.lateralG.push_back(i < 500 ? 0.0f : i < 1000 ? 0.03f : 0.4f);
        t.forwardG.push_back(0.0f);
    }
    const MotionTelemetry m(t);
    CHECK(m.travelYawDeg() == 30.0);
    const QList<float> e = energyOf(m, 15000);
    CHECK(e.size() == 30 && e[2] < 0.0f && e[14] >= 0.0f && e[14] < 0.5f && e[25] > 1.5f);
    CHECK(energyOf(MotionTelemetry(), 15000).isEmpty());
}

// A style made for lights: turned to them in the clips and at the moments with
// the best, after them as they go by, and only now and then to the rider.
void testLights()
{
    QList<Source> some = clips(6);
    for (Source &s : some) // faces to turn to everywhere
        for (int i = 0; i < 6; ++i)
            s.faces.push_back({s.durationMs * (2 * i + 1) / 12, true, 180.0, 10.0, 16.0});
    // Lamps all the time in the first; none in the fourth; in the
    // others a string of lights for a while, going by from ahead to the left.
    const auto look = [](Source &s, const auto &seen) {
        for (qint64 at = 1000; at < s.durationMs; at += 1000)
            s.lights.push_back({at, seen(at)});
    };
    using Seen = QList<Source::Light>;
    look(some[0], [](qint64) { return Seen{{100.0, 5.0, 0.2, 10.0}}; });
    for (int i : {1, 2, 4, 5})
        look(some[i], [&](qint64 at) {
            return at < 15000 || at > 45000
                       ? Seen{}
                       : Seen{{40.0 + double(at - 15000) / 1000.0 * 3.0, 30.0, 0.9, 15.0},
                              {-150.0, 5.0, 1.0, 15.0}}; // behind the rider
        });
    look(some[3], [](qint64) { return Seen{}; });
    const Song song = steadySong(468.75, 400);
    for (const char *id : {"light-show", "christmas", "night-lights"}) {
        Options o;
        o.style = QString::fromLatin1(id);
        const Plan p = plan(some, song, o);
        checkPlan(p, some, song, id);
        qint64 at = 0, lit = 0, best = 0, faces = 0;
        for (const Shot &s : p.shots) {
            const qint64 span = s.endMs - at;
            at = s.endMs;
            CHECK(s.source != 3);
            faces += s.face ? span : 0;
            if (!s.lit)
                continue;
            lit += span;
            CHECK(!s.face);
            if (s.source == 0) {
                CHECK(std::abs(s.yawDeg - 100.0) < 0.01);
                continue;
            }
            best += span;
            const double from = double(s.inMs), to = from + double(span) * s.speed;
            CHECK(from > 12000.0 && to < 48000.0);
            // The end's view is where the lights are by then, or on its way.
            double lo = 1e9, hi = -1e9;
            for (const templates::MoveKey &k : s.keys)
                if (k.shape == templates::MoveKey::Shape::View) {
                    lo = std::min(lo, s.yawDeg + k.yawDeg);
                    hi = std::max(hi, s.yawDeg + k.yawDeg);
                    CHECK(k.pitchDeg > 15.0);
                }
            CHECK(hi - lo < 200.0);
        }
        CHECK(lit * 5 > p.lengthMs * 2 && best * 2 > lit && faces * 4 < p.lengthMs);
    }
    // A long one goes round all the clips, dimmer ones too, and hardly shows
    // the same scene of one twice.
    QList<Source> many = clips(8);
    for (int i = 0; i < many.size(); ++i) {
        many[i].durationMs = 180000;
        many[i].energy = many[i].energy + many[i].energy + many[i].energy;
        look(many[i], [&](qint64) { return Seen{{100.0, 5.0, i == 0 ? 1.0 : 0.3, 10.0}}; });
    }
    for (const char *id : {"light-show", "christmas", "night-lights"}) {
        Options o;
        o.style = QString::fromLatin1(id);
        o.lengthMs = 60000;
        const Plan p = plan(many, song, o);
        checkPlan(p, many, song, id);
        QMap<int, QList<qint64>> from;
        for (const Shot &s : p.shots)
            if (!s.follows) // (braking and going on is one shot to the eye)
                from[s.source].push_back(s.inMs);
        int again = 0;
        qsizetype most = 0;
        for (QList<qint64> &in : from) {
            std::sort(in.begin(), in.end());
            most = std::max(most, in.size());
            for (qsizetype i = 1; i < in.size(); ++i)
                again += in[i] - in[i - 1] < 6000;
        }
        std::printf("      %s, a minute: %d shots, %d clips, %d from one, %d again\n", id,
                    int(p.shots.size()), int(from.size()), int(most), again);
        CHECK(from.size() == many.size());
        CHECK(most * 10 <= p.shots.size() * 4);
        CHECK(again * 10 <= p.shots.size());
    }
    // No lights seen, or not looked for: the road, and nothing breaks.
    Options o;
    o.style = QStringLiteral("light-show");
    for (const Shot &s : plan(clips(3), song, o).shots)
        CHECK(!s.lit);
}

// Styles for training: the reps, not the rests; the zoom on whoever moves, a
// 360 view turned to them; a routine's lines over the clips they go with.
// A style made for a swim shows its moments: into the water just after the
// drop to real time, no moment twice while there are others, and in the order
// filmed where the style says so. Without any it is a style like the others.
void testSwim()
{
    using Swim = Source::Swim;
    using Kind = Swim::Kind;
    QList<Source> some = clips(4);
    const auto moment = [](Kind kind, qint64 at, qint64 span, double yaw) {
        Swim m;
        m.kind = kind;
        m.atMs = at;
        m.spanMs = span;
        m.strength = 0.8;
        for (qint64 ms = 0; ms <= std::max<qint64>(span, 1000); ms += 500)
            m.spots.push_back({at + ms, 0.5, 0.5, yaw, -20.0});
        return m;
    };
    for (int i = 0; i < 3; ++i)
        some[i].swims = {moment(Kind::Jump, 9000, 0, 90.0), moment(Kind::Plunge, 20000, 0, 90.0),
                         moment(Kind::Under, 20500, 4000, 90.0),
                         moment(Kind::Stroke, 34000, 3000, 90.0),
                         moment(Kind::Stroke, 46000, 3000, 90.0)};
    const Song song = steadySong(468.75, 400);
    const char *ids[] = {"big-splash", "pool-session", "deep-blue", "swim-diary"};
    for (const char *id : ids) {
        Options o;
        o.style = QString::fromLatin1(id);
        o.words = lyrics::parse(QStringLiteral("Jumping in\nBreaststroke"));
        const Plan p = plan(some, song, o);
        checkPlan(p, some, song, id);
        qint64 at = 0;
        int splashes = 0;
        std::pair<int, qint64> last{-1, -1};
        qint64 to = 0;
        for (const Shot &s : p.shots) {
            // (The second part of a ramp goes on from the first.)
            const qint64 from = s.follows ? to : s.inMs;
            to = from + std::llround(double(s.endMs - at) * s.speed);
            CHECK(s.endMs - at >= (s.follows || s.speed > 1.9 ? 900 : 1800));
            at = s.endMs;
            CHECK(s.swim && s.source != 3 && !s.face);
            CHECK(std::abs(std::remainder(s.yawDeg - 90.0, 360.0)) < 0.01);
            // (Its first part is what leads up to it.)
            CHECK(s.speed > 1.9 || std::any_of(some[s.source].swims.begin(),
                                               some[s.source].swims.end(), [&](const Swim &m) {
                                                   return from <= m.atMs + m.spanMs && to >= m.atMs;
                                               }));
            // What follows the drop: they go in within its first second.
            if (s.follows && o.style == QLatin1String("big-splash"))
                for (const Swim &m : some[s.source].swims)
                    if (m.kind == Kind::Jump || m.kind == Kind::Plunge)
                        splashes += m.atMs >= from && m.atMs - from < 1000;
            if (o.style == QLatin1String("swim-diary")) {
                CHECK(last <= std::pair(s.source, s.inMs));
                last = {s.source, s.inMs};
            }
        }
        CHECK(o.style != QLatin1String("big-splash") || splashes >= 2);
    }
    for (Source &s : some)
        s.swims.clear();
    for (const char *id : ids) {
        Options o;
        o.style = QString::fromLatin1(id);
        const Plan p = plan(some, song, o);
        checkPlan(p, some, song, id);
        CHECK(std::none_of(p.shots.begin(), p.shots.end(), [](const Shot &s) { return s.swim; }));
    }
}

void testTraining()
{
    // Sets at 10-25 s and 40-50 s, on the left of a flat picture.
    const auto trained = [](int n, bool flat) {
        QList<Source> out = clips(n);
        for (Source &s : out) {
            s.flat = flat;
            for (qint64 at = 200; at < s.durationMs; at += 200) {
                const bool set = (at > 10000 && at < 25000) || (at > 40000 && at < 50000);
                s.moves.push_back({at, set ? 1.0 : 0.02, 0.3, 0.6, -120.0, -10.0});
            }
            s.energy = energyOf(s.moves, s.durationMs);
        }
        return out;
    };
    const QList<float> energy = trained(1, true).first().energy;
    CHECK(energy.size() == 120 && energy[10] < 0.0f && energy[35] > 0.9f && energy[70] < 0.0f);
    CHECK(energyOf(QList<Source::Move>{}, 1000).isEmpty());

    const Song song = steadySong(468.75, 400);
    for (const char *id : {"gym-hype", "workout"})
        for (bool flat : {true, false})
            for (int n : {1, 4}) {
                const QList<Source> some = trained(n, flat);
                Options o;
                o.style = QString::fromLatin1(id);
                o.title = QStringLiteral("LEG DAY");
                o.words = lyrics::parse(QStringLiteral("Squat 4x12\nLeg press 4x10\nLunges 3x12"));
                const Plan p = plan(some, song, o);
                checkPlan(p, some, song, id);
                qint64 at = 0, inSet = 0;
                for (const Shot &s : p.shots) {
                    const qint64 span = s.endMs - at;
                    at = s.endMs;
                    const double middle = double(s.inMs) + double(span) * s.speed / 2.0;
                    if ((middle > 9000 && middle < 26000) || (middle > 39000 && middle < 51000))
                        inSet += span;
                    CHECK(s.keys.size() >= 2);
                    if (flat)
                        CHECK(std::abs(s.focusX - 0.3) < 0.01 && std::abs(s.focusY - 0.6) < 0.01);
                    else
                        CHECK(std::abs(std::remainder(s.yawDeg + 120.0, 360.0)) < 0.01);
                }
                // (A lone clip hasn't enough of them for all of it.)
                std::printf("      %s, %d clips: %d%% in a set\n", id, n,
                            int(inSet * 100 / p.lengthMs));
                CHECK(inSet * 100 > p.lengthMs * (n == 1 ? 40 : 70));
            }

    // Four clips and three lines: each line over its own clip, the last bare.
    Options o;
    o.style = QStringLiteral("workout");
    o.words = lyrics::parse(QStringLiteral("Squat 4x12\nLeg press 4x10\nLunges 3x12"));
    const auto shown = [&](const Plan &p) {
        QList<std::pair<QString, int>> out;
        for (const Title &t : p.titles)
            if (t.text.contains(QLatin1Char('X')))
                for (const Shot &s : p.shots)
                    if (s.endMs > t.startMs + 50) {
                        out.push_back({t.text, s.source});
                        CHECK(s.look == QStringLiteral("bw"));
                        break;
                    }
        return out;
    };
    const QList<Source> four = trained(4, true);
    const Plan p = plan(four, song, o);
    const auto lines = shown(p);
    CHECK(lines.size() == 3);
    for (int i = 0; i < lines.size(); ++i)
        CHECK(lines[i].second == i);
    CHECK(lines.size() == 3 && lines[1].first == QStringLiteral("LEG PRESS 4X10"));
    // The clips one after the other.
    for (int i = 1; i < p.shots.size(); ++i)
        CHECK(p.shots[i].source >= p.shots[i - 1].source);
    // One clip with all three in it: they come as they were filmed.
    const Plan one = plan(trained(1, true), song, o);
    CHECK(shown(one).size() == 3);
    // More than there is time for: the first ones, and nothing breaks.
    const QList<Source> many = trained(30, true);
    const Plan full = plan(many, song, o);
    checkPlan(full, many, song, "many");
    CHECK(shown(full).size() == 3);
    // Nobody seen moving, no text: still a video.
    const QList<Source> bare = clips(3);
    o.words = {};
    checkPlan(plan(bare, song, o), bare, song, "bare");
}

// The scenery in front of a style's video: the snow all through it, the lights
// while the titles at both ends are up.
void testScenery()
{
    using Kind = title::Cover::Kind;
    Options o;
    o.style = QStringLiteral("christmas");
    o.title = QStringLiteral("FELIZ NAVIDAD");
    o.endTitle = QStringLiteral("2026");
    const Plan p = plan(clips(3), steadySong(500.0, 200), o);
    int snow = 0, lights = 0;
    qint64 lit = 0;
    for (const Title &t : p.titles) {
        if (t.cover.kind == Kind::Snow) {
            ++snow;
            CHECK(t.startMs == 0 && t.spanMs == p.lengthMs && !t.text.isEmpty());
        }
        if (t.cover.kind == Kind::Garland) {
            ++lights;
            lit += t.spanMs;
            CHECK(std::abs(t.cover.beatMs - 500.0f) < 5.0f);
        }
    }
    CHECK(snow == 1 && lights == 2 && lit < p.lengthMs * 3 / 4);
}

// Parts picked by hand: nothing else of their clip is shown, each is there, and
// one to be left whole is one shot from its start to its end.
void testParts()
{
    const Song song = steadySong(500.0, 400);
    const auto within = [](const Plan &p, const QList<Source> &sources) {
        qint64 at = 0;
        for (const Shot &s : p.shots) {
            const auto &parts = sources[s.source].parts;
            const double end = double(s.inMs) + double(s.endMs - at) * s.speed;
            if (!parts.isEmpty() &&
                std::none_of(parts.begin(), parts.end(), [&](const Source::Part &part) {
                    return s.inMs >= part.fromMs && end <= double(part.toMs) + 3.0;
                }))
                return false;
            at = s.endMs;
        }
        return true;
    };
    const auto shows = [](const Plan &p, int source, const Source::Part &part) {
        return std::any_of(p.shots.begin(), p.shots.end(), [&](const Shot &s) {
            return s.source == source && s.inMs >= part.fromMs && s.inMs < part.toMs;
        });
    };
    for (const Style &style : styles())
        for (int seed = 0; seed < 3; ++seed)
            for (bool others : {true, false}) {
                QList<Source> some = clips(others ? 4 : 1, 1200000);
                some[0].parts = {{100000, 108000}, {400000, 403000}, {900000, 912000}};
                Options o;
                o.style = style.id;
                o.lengthMs = 30000;
                o.seed = seed;
                o.title = QStringLiteral("MINE");
                o.endTitle = QStringLiteral("END");
                Plan p = plan(some, song, o);
                checkPlan(p, some, song, qPrintable(style.id));
                const bool fine = within(p, some);
                bool every = true;
                if (style.order == Style::Order::Mixed || style.order == Style::Order::InOrder)
                    for (const auto &part : some[0].parts)
                        every = every && shows(p, 0, part);
                // The same with one of them in one piece.
                some[0].parts[2].whole = true;
                p = plan(some, song, o);
                checkPlan(p, some, song, qPrintable(style.id));
                bool whole =
                    style.order != Style::Order::Mixed && style.order != Style::Order::InOrder;
                qint64 at = 0, before = -1;
                bool inOrder = true;
                for (const Shot &s : p.shots) {
                    whole = whole || (s.source == 0 && s.inMs == 900000 &&
                                      std::abs(double(s.endMs - at) * s.speed - 12000.0) < 3.0 &&
                                      std::abs(s.speed - 1.0) < 0.05);
                    // (An opening may show anything.)
                    if (style.opening.isEmpty() && style.order == Style::Order::InOrder) {
                        const qint64 now = s.source * qint64(10000000) + s.inMs;
                        inOrder = inOrder && now >= before - 12000;
                        before = now;
                    }
                    at = s.endMs;
                }
                if (!fine || !every || !whole || !inOrder || !within(p, some))
                    std::fprintf(stderr, "%s seed %d others %d: within %d every %d whole %d %d\n",
                                 qPrintable(style.id), seed, others, fine, every, whole, inOrder);
                CHECK(fine && every && whole && inOrder && within(p, some));
            }

    Options o;
    o.style = QStringLiteral("road-trip");
    // One longer than the video is shown as far as there is time.
    QList<Source> one = clips(1, 1200000);
    one[0].parts = {{60000, 180000, true}};
    o.lengthMs = 15000;
    const Plan cut = plan(one, song, o);
    checkPlan(cut, one, song, "a long part");
    CHECK(within(cut, one));
    // Too short to be anything.
    one[0].parts = {{60000, 60900}};
    CHECK(plan(one, song, o).shots.isEmpty());

    // Turned to where whoever picked it looked, from one end to the other, in
    // every style; and a clip filmed by hand is still there beside it.
    for (const Style &style : styles()) {
        QList<Source> two = clips(2, 200000);
        two[0].ride = two[1].ride = false;
        for (int k = 0; k < 6; ++k)
            two[0].faces.push_back({k * 30000 + 15000, true, 0.0, 0.0, 20.0});
        two[0].parts = {{50000, 60000, true}, {90000, 100000}, {150000, 158000}};
        for (Source::Part &part : two[0].parts)
            part.looks = {{part.fromMs, 0.0, 0.5, 170.0, 10.0},
                          {part.toMs, 0.0, 0.5, -170.0, 20.0}};
        Options a;
        a.style = style.id;
        const Plan p = plan(two, song, a);
        checkPlan(p, two, song, qPrintable(style.id));
        bool fine = true, other = style.order == Style::Order::OneTake;
        for (const Shot &shot : p.shots) {
            other = other || shot.source == 1;
            if (shot.source == 0)
                fine = fine && !shot.face && !shot.lit &&
                       std::abs(std::remainder(shot.yawDeg - 180.0, 360.0)) <= 10.5;
            // (A cut that swings ends elsewhere.)
            if (shot.source == 0 && shot.inMs == 50000 && style.id == QLatin1String("cinematic"))
                fine = fine && shot.keys.last().yawDeg > shot.keys.first().yawDeg + 5.0;
        }
        if (!fine || !other)
            std::fprintf(stderr, "%s: turned %d, the other clip %d\n", qPrintable(style.id), fine,
                         other);
        CHECK(fine && other);
    }

    // What is known of a clip, by a part's own time.
    Source s = clips(1)[0];
    s.energy.fill(0.0f, 120);
    s.energy[22] = 1.0f;
    s.marks = {5000, 12000};
    s.faces = {{9000, true, 5.0}, {11500, true, 6.0}};
    Source::Swim under;
    under.kind = Source::Swim::Kind::Under;
    under.atMs = 8000;
    under.spanMs = 6000;
    under.spots = {{12000, 0.5, 0.5, 30.0}};
    s.swims = {under};
    const Source part = sliceOf(s, {10000, 13000, true});
    CHECK(part.durationMs == 3000 && part.energy.size() == 6 && part.energy[2] == 1.0f);
    CHECK((part.marks == QList<qint64>{2000}));
    CHECK(part.faces.size() == 1 && part.faces[0].atMs == 1500);
    CHECK(part.swims.size() == 1 && part.swims[0].atMs == 0 && part.swims[0].spanMs == 3000 &&
          part.swims[0].spots[0].atMs == 2000);
}

} // namespace

int main()
{
    testEveryStyle();
    testWordsAndCovers();
    testMoments();
    testFaces();
    testVersions();
    testOrder();
    testEnergy();
    testDesigns();
    testDesignOnStops();
    testBusiness();
    testTaste();
    testScenery();
    testLights();
    testTraining();
    testSwim();
    testParts();
    return modeltest::finish("montage_test");
}
