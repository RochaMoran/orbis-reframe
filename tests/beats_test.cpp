// A song's beats (orbiscore::FindBeats): click tracks at known tempos, with
// noise and off-beat hats, where the bar starts, a sound without a beat, and
// a file read whole.

#include "support/TestMedia.h"

#include <orbis-core/audio/Beats.h>

#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>

using namespace orbiscore;

static int g_failures = 0;
#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::printf("FAIL  %s:%d  %s\n", __FILE__, __LINE__, #cond);                           \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

namespace {

constexpr int kRate = 22050;

// A kick on each beat (the first of four deeper and louder), a hat between
// them, noise under it all; the first beat at `firstSec`.
std::vector<float> song(double bpm, double seconds, double firstSec)
{
    std::vector<float> s(static_cast<size_t>(seconds * kRate));
    std::mt19937 random(1);
    const double beat = 60.0 / bpm;
    for (size_t i = 0; i < s.size(); ++i) {
        const double t = double(i) / kRate - firstSec;
        double v = 0.01 * (double(random()) / 4294967296.0 - 0.5);
        if (t >= 0.0) {
            const int b = int(t / beat);
            const double in = t - b * beat;
            v += (b % 4 == 0 ? 0.8 : 0.35) * std::exp(-in * 18.0) *
                 std::sin(2.0 * std::numbers::pi * 60.0 * in);
            const double off = in - beat / 2.0;
            if (off >= 0.0)
                v += 0.08 * std::exp(-off * 60.0) * (double(random()) / 2147483648.0 - 1.0);
        }
        s[i] = float(v);
    }
    return s;
}

void testTempos()
{
    for (double bpm : {90.0, 120.0, 128.0, 150.0}) {
        const double first = 0.4;
        const BeatTrack t = FindBeats(FindOnsets(song(bpm, 40.0, first), kRate));
        std::printf("  %.0f bpm: found %.2f, %d beats\n", bpm, t.bpm, int(t.beatsSec.size()));
        CHECK(std::abs(t.bpm - bpm) < 0.7);
        CHECK(t.loudness.size() == t.beatsSec.size());
        // Each on a kick, but for the first few, which run in.
        double worst = 0.0;
        int onBar = 0, bars = 0;
        for (size_t i = 4; i + 2 < t.beatsSec.size(); ++i) {
            const double at = (t.beatsSec[i] - first) / (60.0 / bpm);
            worst = std::max(worst, std::abs(at - std::round(at)) * 60.0 / bpm);
            if (i % 4 == size_t(t.downbeat))
                ++bars, onBar += int(std::lround(at)) % 4 == 0;
        }
        CHECK(worst < 0.04);
        CHECK(bars > 0 && onBar == bars);
    }
}

void testNoBeat()
{
    CHECK(FindBeats(FindOnsets(std::vector<float>(kRate * 20, 0.0f), kRate)).beatsSec.empty());
    CHECK(FindBeats(FindOnsets(song(120.0, 2.0, 0.0), kRate)).beatsSec.empty());
    CHECK(FindBeats(FindOnsets({}, kRate)).beatsSec.empty());
}

void testFile()
{
    QTemporaryDir dir;
    const std::string path = dir.filePath(QStringLiteral("song.wav")).toStdString();
    constexpr int rate = testmedia::kWavRate;
    testmedia::writeWav(path, 20 * rate, [](int i) {
        const double in = std::fmod(double(i) / rate, 0.5);
        return 0.7 * std::exp(-in * 18.0) * std::sin(2.0 * std::numbers::pi * 60.0 * in);
    });
    std::string err;
    const BeatTrack t = ReadBeats(path, err);
    CHECK(err.empty() && std::abs(t.durationSec - 20.0) < 0.1 && std::abs(t.bpm - 120.0) < 0.7);
    CHECK(ReadBeats(path + ".missing", err).durationSec == 0.0 && !err.empty());
}

} // namespace

int main()
{
    testTempos();
    testNoBeat();
    testFile();
    std::printf(g_failures ? "beats_test: %d check(s) FAILED\n" : "beats_test: all checks passed\n",
                g_failures);
    return g_failures;
}
