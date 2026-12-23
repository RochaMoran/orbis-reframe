// SPDX-License-Identifier: MIT OR Apache-2.0
#include <orbis-core/audio/Beats.h>

#include <orbis-core/audio/AudioDemux.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace orbiscore {
namespace {

constexpr double kStepSec = 0.01;
constexpr double kMinBpm = 60.0;
constexpr double kMaxBpm = 200.0;
// How firmly the beats keep to the tempo against landing on a strong onset.
constexpr double kTightness = 100.0;

// Out of `v`: its slow level, then scaled to a spread of 1.
void whiten(std::vector<float> &v)
{
    const size_t n = v.size();
    const size_t half = static_cast<size_t>(0.5 / kStepSec);
    std::vector<double> sum(n + 1, 0.0);
    for (size_t i = 0; i < n; ++i)
        sum[i + 1] = sum[i] + v[i];
    double power = 0.0;
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i) {
        const size_t lo = i > half ? i - half : 0, hi = std::min(n, i + half + 1);
        out[i] = std::max(0.0f, v[i] - static_cast<float>((sum[hi] - sum[lo]) / double(hi - lo)));
        power += double(out[i]) * out[i];
    }
    const double spread = std::sqrt(power / std::max<size_t>(1, n));
    if (spread > 1e-9)
        for (float &x : out)
            x = static_cast<float>(x / spread);
    v = std::move(out);
}

} // namespace

OnsetEnvelope FindOnsets(const std::vector<float> &mono, int rate)
{
    OnsetEnvelope env;
    const size_t hop = static_cast<size_t>(std::lround(rate * kStepSec));
    if (hop == 0 || mono.size() < 2 * hop)
        return env;
    env.stepSec = double(hop) / rate; // whole samples: not quite kStepSec
    const size_t n = mono.size() / hop;
    env.onset.assign(n, 0.0f);
    env.low.assign(n, 0.0f);
    env.rms.assign(n, 0.0f);
    // Three bands from two one-pole low-passes: bass, middle, and the hats.
    const auto pole = [rate](double hz) {
        return static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * hz / rate));
    };
    const float a1 = pole(150.0), a2 = pole(2500.0);
    float lp1 = 0.0f, lp1b = 0.0f, lp2 = 0.0f;
    double before[3] = {0, 0, 0};
    for (size_t i = 0; i < n; ++i) {
        double e[3] = {0, 0, 0}, all = 0.0;
        for (size_t k = i * hop; k < (i + 1) * hop; ++k) {
            const float x = mono[k];
            lp1 += a1 * (x - lp1);
            lp1b += a1 * (lp1 - lp1b);
            lp2 += a2 * (x - lp2);
            const float bands[3] = {lp1b, lp2 - lp1b, x - lp2};
            for (int b = 0; b < 3; ++b)
                e[b] += double(bands[b]) * bands[b];
            all += double(x) * x;
        }
        env.rms[i] = static_cast<float>(std::sqrt(all / double(hop)));
        for (int b = 0; b < 3; ++b) {
            // Loudness as the ear takes it, above a floor of -60 dB.
            const double level = std::log10(e[b] / double(hop) + 1e-6);
            const double rise = i == 0 ? 0.0 : std::max(0.0, level - before[b]);
            before[b] = level;
            env.onset[i] += static_cast<float>(rise);
            if (b == 0)
                env.low[i] = static_cast<float>(rise);
        }
    }
    return env;
}

BeatTrack FindBeats(const OnsetEnvelope &env)
{
    BeatTrack out;
    const int n = static_cast<int>(env.onset.size());
    const double step = env.stepSec;
    out.durationSec = n * step;
    if (!(step > 0.0) || out.durationSec < 4.0 ||
        *std::max_element(env.rms.begin(), env.rms.end()) < 1e-4f)
        return out;
    std::vector<float> onset = env.onset;
    whiten(onset);

    // The tempo: how well the onsets match themselves one beat, and two and
    // four, later.
    const int maxLag = std::min(n - 1, static_cast<int>(4 * 60.0 / kMinBpm / step) + 4);
    std::vector<double> match(static_cast<size_t>(maxLag) + 1, 0.0);
    for (int lag = 1; lag <= maxLag; ++lag) {
        double s = 0.0;
        for (int i = lag; i < n; ++i)
            s += double(onset[i]) * onset[i - lag];
        match[lag] = s / (n - lag);
    }
    const auto at = [&](double lag) {
        const int i = static_cast<int>(lag);
        if (i + 1 > maxLag)
            return 0.0;
        return match[i] + (lag - i) * (match[i + 1] - match[i]);
    };
    double bestScore = 0.0, period = 0.0;
    for (double bpm = kMinBpm; bpm <= kMaxBpm; bpm += 0.1) {
        const double lag = 60.0 / bpm / step;
        const double octaves = std::log2(bpm / 120.0);
        const double score = (at(lag) + 0.5 * at(2 * lag) + 0.25 * at(4 * lag)) *
                             std::exp(-0.5 * octaves * octaves / (0.9 * 0.9));
        if (score > bestScore)
            bestScore = score, period = lag;
    }
    if (period <= 0.0)
        return out;

    // The best run of beats ending at each slice.
    std::vector<double> total(n);
    std::vector<int> from(n, -1);
    const int near = static_cast<int>(period / 2), far = static_cast<int>(period * 2);
    for (int i = 0; i < n; ++i) {
        double best = 0.0;
        for (int gap = near; gap <= far && gap <= i; ++gap) {
            const double off = std::log(gap / period);
            const double s = total[i - gap] - kTightness * off * off;
            if (from[i] < 0 ? s > 0.0 : s > best)
                best = s, from[i] = i - gap;
        }
        total[i] = onset[i] + best;
    }
    int last = n - 1;
    for (int i = std::max(0, n - far); i < n; ++i)
        if (total[i] > total[last])
            last = i;
    for (int i = last; i >= 0; i = from[i])
        out.beatsSec.push_back(i * step);
    std::reverse(out.beatsSec.begin(), out.beatsSec.end());
    if (out.beatsSec.size() < 4) {
        out.beatsSec.clear();
        return out;
    }
    out.bpm = 60.0 * double(out.beatsSec.size() - 1) / (out.beatsSec.back() - out.beatsSec[0]);

    // Each beat's loudness, and which one of four the bass falls on most.
    double bass[4] = {0, 0, 0, 0};
    for (size_t b = 0; b < out.beatsSec.size(); ++b) {
        const int i0 = static_cast<int>(std::lround(out.beatsSec[b] / step));
        const int i1 = b + 1 < out.beatsSec.size()
                           ? static_cast<int>(std::lround(out.beatsSec[b + 1] / step))
                           : std::min(n, i0 + static_cast<int>(period));
        double power = 0.0;
        for (int i = i0; i < i1; ++i)
            power += double(env.rms[i]) * env.rms[i];
        out.loudness.push_back(static_cast<float>(std::sqrt(power / std::max(1, i1 - i0))));
        for (int i = std::max(0, i0 - 3); i <= std::min(n - 1, i0 + 3); ++i)
            bass[b % 4] += env.low[i];
    }
    out.downbeat = static_cast<int>(std::max_element(bass, bass + 4) - bass);
    return out;
}

BeatTrack ReadBeats(const std::string &path, std::string &err, const std::atomic<bool> *cancel)
{
    constexpr int kRate = 22050;
    AudioDemux d;
    if (!d.open(path, kRate, 1, err))
        return {};
    std::vector<float> mono, chunk;
    while (d.readNext(chunk, nullptr, err)) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            return {};
        mono.insert(mono.end(), chunk.begin(), chunk.end());
    }
    if (mono.empty()) {
        if (err.empty())
            err = "no sound in it";
        return {};
    }
    err.clear(); // a song cut short plays as far as it goes
    BeatTrack t = FindBeats(FindOnsets(mono, kRate));
    t.durationSec = double(mono.size()) / kRate;
    return t;
}

} // namespace orbiscore
