#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

#include <ClipMetadata.h> // camera::ClipTelemetry, ReadProgress

#include "MotionTelemetry.h"
#include "Telemetry.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

// What each file gives besides its picture, read once per file on a
// background thread (camera::ReadClipTelemetry): the IMU track the
// stabilizers are built from, and from it the vehicle's lean and G-forces for
// the overlays, and the GPS track. Facts of the file, not settings: not
// saved. A long GoPro take in chapters on a memory card is gigabytes to seek
// through, seconds of reading, so nothing here blocks the GUI thread unless
// it asks to (await()).
//
// One file is read at a time -- the files mostly share a card, and two reads
// seeking through it at once are slower than one after the other -- in the
// order asked, except that readFirst() puts a file ahead (the clip on
// screen), and so does a thread waiting for one. A file's IMU track is handed
// over as soon as it's read (trackReady()), before the motion is worked out
// from it, which takes about as long again; ready() fires when all of the
// file is in; progress() follows a long read.
//
// A file's IMU track (a long take's is about a hundred MB) is kept only once
// a stabilizer has asked for it (track(), trackWait()), and then only the
// last few files' used: a settings change rebuilds a stabilizer without
// reading the file again. A track nobody asked for, or an older file's, is
// dropped, its GPS and motion kept, and read again when asked for. A file
// replaced in place is forgotten (forget()). A read still running when the
// cache goes is stopped, and so is the motion worked out after it.
class TelemetryCache : public QObject {
    Q_OBJECT

public:
    // Null where the file has none (or its track was dropped, for `imu`).
    struct Readings {
        std::shared_ptr<const Telemetry> gps;
        std::shared_ptr<const MotionTelemetry> motion;
        std::shared_ptr<const orbiscore::ImuTrack> imu;
    };
    // camera::ReadClipTelemetry's shape: `imuRead` gets the track as soon as
    // it's read. A reader that doesn't call it has its track handed over
    // with the rest.
    using ReadFn = std::function<camera::ClipTelemetry(const std::string &path,
                                                       const camera::ReadProgress &progress,
                                                       const camera::ImuRead &imuRead)>;
    // A file's IMU track for another thread: waits for its track's read
    // (starting it, or reading the track again if it was dropped; not the
    // motion worked out after), calling `progress` with
    // how far it has come; when that returns false it stops waiting and
    // gives null. The read itself goes on for whoever else wants the file.
    // Null too when the file has none, or once the cache is gone.
    using TrackWait = std::function<std::shared_ptr<const orbiscore::ImuTrack>(
        const camera::ReadProgress &progress)>;
    // A file's GPS and motion for another thread, likewise: waits for all
    // of its read (`progress` following the track's read, then 1 while the
    // motion is worked out); nullopt when `progress` stopped the wait. Its
    // `imu` is left out. None once the cache is gone.
    using ReadingsWait =
        std::function<std::optional<Readings>(const camera::ReadProgress &progress)>;

    // How many files' IMU tracks are kept: the clip under the playhead, the
    // next one and a file previewed from the Media tab are built at once,
    // and one more spares a re-read when the playhead goes back.
    static constexpr int kTracks = 4;

    // `read` for tests; by default camera::ReadClipTelemetry.
    explicit TelemetryCache(ReadFn read = {}, QObject *parent = nullptr);
    ~TelemetryCache() override; // stops a running read and waits for it

    // The file's GPS and motion (and track, if kept), or none until it's
    // read: starts the read. Never blocks.
    Readings readings(const QString &path);
    // ... waiting for the read, on the calling thread.
    Readings await(const QString &path);
    // The file's IMU track, null while it's read (trackPending()) or if it
    // has none: starts the read, or reads it again if it was dropped. Asks
    // for the track to be kept, and counts as a use for which ones are.
    // Never blocks.
    std::shared_ptr<const orbiscore::ImuTrack> track(const QString &path);
    // A TrackWait for `path`, safe to call on any thread. Reads nothing until
    // it's called.
    TrackWait trackWait(const QString &path) const;
    // A ReadingsWait for `path`, likewise: for an export's or a
    // screenshot's titles and gauges, waited for on its own thread.
    ReadingsWait readingsWait(const QString &path) const;
    // Read `path` before the others waiting: the clip on screen.
    void readFirst(const QString &path);
    // Is `path` being read, or waiting to be (readings() gives what it had
    // before, if anything)?
    bool pending(const QString &path) const;
    // ... its IMU track, that is: false once the track is in, while the
    // motion is still worked out from it.
    bool trackPending(const QString &path) const;
    // How far `path`'s track's read has come, 0..1 (0 while it waits its
    // turn, 1 once the track is in).
    double progressOf(const QString &path) const;
    // Read these files again when next asked: replaced in place, or
    // relinked. A read of one still waiting its turn stays and reads the
    // file as it is now, for whoever waits.
    void forget(const QStringList &paths);

signals:
    // `path`'s IMU track is in (track() gives it; null if it has none).
    void trackReady(const QString &path);
    // All of `path` is in: its GPS and motion too.
    void ready(const QString &path);
    // A read under way, at most every 100 ms; ready() ends it.
    void progress(const QString &path, double fraction);

private:
    // What the read thread and the waiting threads share; locked by `mx`.
    struct Core;
    struct Job;
    using Track = std::shared_ptr<const orbiscore::ImuTrack>;
    struct Entry {
        std::shared_future<Readings> result;
        std::shared_future<Track> imu; // ready before `result`
        std::shared_ptr<std::atomic<double>> progress;
        quint64 id = 0; // which read, so one forgotten meanwhile isn't kept
        bool trackDropped = false;
        bool trackWanted = false; // a stabilizer asked for it: kept
        Readings before;          // what readings() gives while it's read again
    };

    void work();

    std::shared_ptr<Core> m_core;
    std::thread m_thread;
};
