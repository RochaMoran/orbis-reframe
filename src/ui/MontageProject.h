#pragma once

#include "BodyMotion.h"
#include "ClipBackend.h"
#include "RenderJobs.h"
#include "SwimSpots.h"
#include "../core/MediaPool.h"
#include "../core/Montage.h"
#include "../core/OutputSettings.h"
#include "../core/SourceStitch.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

class MotionTelemetry;
class QImage;
struct ClipItem;
class Project;

namespace orbiscore {
struct BeatTrack;
}

// Create video (montage::plan) between files and a project: reading what the
// planner needs from the clips and the song, and putting its plan on a new
// project's timeline.
namespace montageproject {

// When a clip was filmed: by the date and time cameras put in its name
// (VID_20260314_072524_...), else its file's.
QDateTime filmedAt(const QString &path);

// Which way the camera was mounted: what "the road" is.
enum class Facing {
    Auto,  // from the motion: the way the vehicle travels
    Road,  // the front lens looks ahead
    Rider, // ... and back at the rider
};

struct Request {
    QStringList files; // 360 clips and flat videos
    // The parts to use of the files where they were picked by hand, by their
    // absolute paths; a file not in here: whatever the style finds in it.
    QHash<QString, QList<montage::Source::Part>> parts;
    QString song; // empty: none
    Facing facing = Facing::Auto;
    OutputSettings output;
    montage::Options options;
    QString words; // options.words as they were typed, for the window
};

// What was read, one entry for each file that could be.
struct Media {
    struct File {
        MediaItem item;
        stitch::LensGuardProfiles lensGuards = stitch::LensGuardProfiles::all();
        int audioStreams = 0;
        montage::Source source;
        bool lookedForFaces = false;
        // Its motion shows no vehicle's: carried by hand, or standing.
        bool handheld = false;
    };
    QList<File> files;
    MediaItem songItem;
    montage::Song song;
    QStringList refused; // "name: why"
    // Files filmed so that the way they travel couldn't be told (Facing::
    // Auto): taken as facing the road.
    QStringList facingUnknown;
};

// A file's motion, waited for: null when it has none, or `progress` (0..1)
// returned false.
using ReadMotion = std::function<std::shared_ptr<const MotionTelemetry>(
    const QString &path, const std::function<bool(double)> &progress)>;

// A song's beats as montage::plan takes them.
montage::Song songOf(const orbiscore::BeatTrack &track);

// Reads them all, in the order they were filmed (by name). Seconds per clip:
// off the GUI thread. `progress` says what is read and how far it has come,
// 0..1; false stops it, and the result is then without files.
Media read(const Request &request, const ClipBackend &backend, const ReadMotion &motion,
           const std::function<bool(const QString &label, double fraction)> &progress);

// Looks at a few pictures of each shot the plan makes, and marks the moments
// with nothing to see in them (montage::Source::duds) so that build()
// takes others; a few rounds, as new shots are looked at too. `still` renders
// one small, on the calling thread; a null picture counts as good. False when
// `progress` stopped it.
using Still = std::function<QImage(const ClipItem &clip, qint64 sourceMs, int width, int height)>;
// The largest face all round `clip` at a moment (montage::Source::faces),
// steadied as `still`; none when the frame can't be read.
using FindFace =
    std::function<std::optional<montage::Source::Face>(const ClipItem &clip, qint64 sourceMs)>;
// The groups of lights all round it in the dark (montage::Source::lights),
// steadied likewise; none when the frame can't be read.
using FindLights =
    std::function<std::optional<montage::Source::LightLook>(const ClipItem &clip, qint64 sourceMs)>;
// A small picture of the whole sphere (equirectangular, not steadied: the
// camera stands still) and `stab`, ReframeView::stab; empty when it can't be read.
using ReadSphere =
    std::function<bodymotion::Grey(const ClipItem &clip, qint64 sourceMs, float stab[9])>;
// A 360 clip from one moment to another in small pictures (swimspots::find),
// read from the camera's preview file where there is one; empty when it can't
// be read or `progress` (0..1) returned false.
using ReadReel = std::function<swimspots::Reel(const ClipItem &clip, qint64 fromMs, qint64 toMs,
                                               const std::function<bool(double)> &progress)>;
struct Finders {
    FindFace face;
    FindLights lights;
    ReadSphere sphere;
    ReadReel reel;
};
// With `find.face`, also looks for faces through each clip used, and at the
// moment of each shot of one; with `find.lights`, for a style made for them,
// for lights through every clip and over each shot of some. For a style made for
// training, looks for who moves (montage::Source::moves) in every clip: in a 360
// one with `find.sphere`. For a style made for a swim, looks for its moments
// (montage::Source::swims) in every clip, in a 360 one with `find.reel`; with
// any found, faces aren't looked for. Of a file with parts picked by hand only
// those are looked into.
bool review(Media &media, const Request &request, const Still &still,
            const std::function<bool(const QString &label, double fraction)> &progress,
            const Finders &find = {});
// Whether `picture` is worth showing: not nearly all dark, nor all one tone.
// With `lights` (montage::Style::lights) a dark one is, if something shines
// in it or there is at least a dusk's light.
bool worthSeeing(const QImage &picture, bool lights = false);
// Whether a hand or an arm right in front of the lens fills much of `picture`
// (a view of 144 x 256 or so): plain and warm where the sky would be.
bool covered(const QImage &picture);
// The app's `still`, on the graphics card: steadied as the video will be, from
// the files' IMU tracks (`tracks`), each file's stabilizer built once.
Still stillRenderer(const renderjobs::Tracks &tracks);
// The app's `find`; without `face` when this build has no face detector or its
// model is missing. One thread at a time.
Finders finders(const renderjobs::Tracks &tracks);

// Puts a video made from `media` on `project`, which is new and empty. False
// when no file is long enough to use. `stitch` gives a file's stitch
// settings (Project::setStitchDefaults); empty: the timeline's own.
bool build(Project &project, const Media &media, const Request &request,
           const std::function<SourceStitch(const Media::File &)> &stitch = {});

} // namespace montageproject
