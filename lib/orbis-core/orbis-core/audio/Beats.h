// SPDX-License-Identifier: MIT OR Apache-2.0
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace orbiscore {

// A song's beats, for cutting a picture to it.
struct BeatTrack {
    double durationSec = 0.0;     // the song's; 0: it couldn't be read
    double bpm = 0.0;             // 0: no steady beat found
    std::vector<double> beatsSec; // ascending
    std::vector<float> loudness;  // each beat's, up to the next: RMS, 0..1
    int downbeat = 0;             // the first beat of a bar of four: 0..3
};

// How strongly something starts in each slice of a sound, and how loud the
// slice is: what the beats are found in.
struct OnsetEnvelope {
    double stepSec = 0.0;
    std::vector<float> onset; // every band together, >= 0
    std::vector<float> low;   // the bass alone: where a bar starts
    std::vector<float> rms;
};

// `mono` at `rate` Hz.
OnsetEnvelope FindOnsets(const std::vector<float> &mono, int rate);

// The beats of `env`: the tempo its onsets repeat at (nearest 120 bpm where
// two fit, one twice the other), then the run of beats that keeps to it best
// while landing on onsets (Ellis, "Beat Tracking by Dynamic Programming",
// 2007). No beats for silence or a sound too short to have a tempo.
BeatTrack FindBeats(const OnsetEnvelope &env);

// Reads the whole song at `path` and finds its beats; `err` set, and an empty
// track, when it can't be read. A second or two for a song: run it off the
// GUI thread. `cancel` ends it early with an empty track. FFmpeg-only, no Qt.
BeatTrack ReadBeats(const std::string &path, std::string &err,
                    const std::atomic<bool> *cancel = nullptr);

} // namespace orbiscore
