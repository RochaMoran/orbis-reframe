#pragma once

#include "MotionTelemetry.h"
#include "SourceTimeMap.h"
#include "Telemetry.h"
#include "Title.h"

#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

// A title's clock: fields in its text that show when the picture under it
// was recorded, and where the camera was then. `{time}` is the time of day
// in hours and minutes, `{time:ss}` with seconds, `{date}` the date written
// in full; `{speed}`, `{altitude}`, `{heading}` (in degrees) and
// `{heading:compass}` (N, NE, ...) come from the clip's GPS (Telemetry),
// with their unit, `{lean}` and `{g}` (the total G-force) from its motion
// (MotionTelemetry); `{{` is a brace of its own. The text box shows the
// fields, the picture their values (withFields) at each moment, from the
// main-track clip under the title then (title::Clock).
namespace title {

// Does `text` have a field in it?
bool hasFields(const QString &text);
// ... one that shows the time or the date (read from the recording time)?
bool hasClockFields(const QString &text);
// ... one that shows a value from the clip's telemetry, GPS or motion?
bool hasTelemetryFields(const QString &text);
// ... one that shows a GPS value?
bool hasGpsFields(const QString &text);
// ... one that shows the lean or the G-force (from the motion)? The G-force?
bool hasMotionFields(const QString &text);
bool hasGForceField(const QString &text);

// `text` with its fields filled in for the moment `at` (a wall-clock time,
// read as written: its date() and time()), written as `locale` writes a
// time and a date -- the hours as `hours` says; an invalid `at` (nothing
// says when it was recorded) gives `--:--`, `--:--:--` and an empty date.
// The GPS fields show `gps` in whole `units` (a speed under a walking
// pace, the GPS's jitter when standing still, as 0), or `--` with the unit
// when there's none; the motion fields show `motion` likewise (leanText,
// gText). `{{` becomes `{`; a brace that isn't a field stays as it is.
QString withFields(const QString &text, const QDateTime &at, const QLocale &locale = QLocale(),
                   Hours hours = Hours::System,
                   const std::optional<Telemetry::Values> &gps = std::nullopt, Units units = {},
                   const std::optional<MotionTelemetry::Values> &motion = std::nullopt);
// Does `text` have a field that shows the time (so Hours matters)?
bool hasTimeField(const QString &text);

// The text of an older project's title (before fields): every brace
// escaped, so it reads as the text it was.
QString escapeBraces(const QString &text);

// What the Insert menu puts in.
inline const QString kTimeField = QStringLiteral("{time}");
inline const QString kTimeSecondsField = QStringLiteral("{time:ss}");
inline const QString kDateField = QStringLiteral("{date}");
inline const QString kSpeedField = QStringLiteral("{speed}");
inline const QString kAltitudeField = QStringLiteral("{altitude}");
inline const QString kHeadingField = QStringLiteral("{heading}");
inline const QString kCompassField = QStringLiteral("{heading:compass}");
inline const QString kLeanField = QStringLiteral("{lean}");
inline const QString kGField = QStringLiteral("{g}");

// A lean in whole degrees, positive to the right, as `{lean}` and the lean
// dial write it: the degrees and the side, "23° R", upright "0°".
int leanDegrees(double leanDeg);
QString leanSide(int degrees); // "L", "R", or nothing upright
QString leanText(const std::optional<MotionTelemetry::Values> &motion, const QLocale &locale);
// The total G-force in hundredths of a g, as `{g}` and the G circle write
// it ("0.42 g"); nullopt where there's no motion, no known direction of
// travel (MotionTelemetry::Values::travelKnown) or no G-forces recorded
// (gKnown).
std::optional<int> gHundredths(const std::optional<MotionTelemetry::Values> &motion);
QString gNumber(int hundredths, const QLocale &locale); // "0.42"
QString gText(const std::optional<MotionTelemetry::Values> &motion, const QLocale &locale);

// The units the system's region writes in: miles and feet where it
// measures in imperial units, else kilometres and metres.
Units defaultUnits(const QLocale &locale = QLocale());

// The GPS and motion of files that are still being read when the clocks
// reading them are made: an export's or a screenshot's titles and gauges are
// made on the GUI thread, which mustn't wait seconds for a long take's read,
// so the thread that renders waits for them (fill()) before its first
// picture. Its files are added before any Clock is made with it; fill()
// runs once, on one thread, before the clocks are read there or on threads
// it starts after -- so no lock. Until it is filled, each file reads as one
// without GPS or motion.
class LateReadings {
public:
    // A file's readings; null where it has none.
    struct Readings {
        std::shared_ptr<const Telemetry> gps;
        std::shared_ptr<const MotionTelemetry> motion;
    };
    // How far the wait for a file has come, 0..1; false stops it.
    using Progress = std::function<bool(double fraction)>;
    // A file's readings, waited for on the calling thread; nullopt when
    // `progress` stopped the wait.
    using Wait = std::function<std::optional<Readings>(const Progress &progress)>;

    // `path`'s readings, given by `wait` when filled. Once per path.
    void add(const QString &path, Wait wait);
    int count() const { return int(m_files.size()); }
    bool isEmpty() const { return m_files.empty(); }
    // Which file `path` is, -1 if it isn't one.
    int indexOf(const QString &path) const;
    // Wait for each file in turn, `progress(file, count(), fraction)`
    // following each wait (file counts from 0); false when it stopped one
    // -- the files not read yet stay without readings.
    bool fill(const std::function<bool(int file, int files, double fraction)> &progress = {});
    const Readings &at(int i) const { return m_files[size_t(i)].readings; }

private:
    struct File {
        QString path;
        Wait wait;
        Readings readings;
    };
    std::vector<File> m_files;
};

// When the picture at each moment of the timeline was recorded, and the GPS
// and the vehicle's motion then: the file playing there (SourceTimeMap)
// gives its recording start plus how far into it the picture is, and its
// telemetry at that point. A copy, safe to use on any thread (one reading
// LateReadings as that says).
class Clock {
public:
    using Telemetries = QHash<QString, std::shared_ptr<const Telemetry>>;
    using Motions = QHash<QString, std::shared_ptr<const MotionTelemetry>>;

    Clock() = default;
    // `recorded`: each file's recording start by its path; a file that
    // isn't there, or an invalid time, is a clip nothing says the time of.
    // `gps` likewise each file's telemetry; none (or null) is a clip
    // without GPS; `motion` each file's lean and G-forces. A file of
    // `late`'s reads its GPS and motion there instead, as they are when
    // read.
    Clock(SourceTimeMap map, const QHash<QString, QDateTime> &recorded, const Telemetries &gps = {},
          const Motions &motion = {}, std::shared_ptr<const LateReadings> late = {});

    bool isEmpty() const { return m_map.isEmpty(); }
    // The wall-clock time at `timelineMs` in whole seconds (the camera
    // writes its recording start to the second; the first frame's fraction
    // of a second isn't known), invalid where nothing says.
    QDateTime at(qint64 timelineMs) const;
    // The GPS values at `timelineMs`, nullopt where there are none.
    std::optional<Telemetry::Values> gpsAt(qint64 timelineMs) const;
    // The lean and G-forces at `timelineMs`, nullopt where there are none.
    std::optional<MotionTelemetry::Values> motionAt(qint64 timelineMs) const;
    // Where the camera was over the whole timeline, for a route: its
    // position every `stepMs` of the timeline and at each clip's end, one
    // stretch for each run of GPS with no gap in it and no cut to another
    // clip (the clips may be miles apart).
    struct Fix {
        qint64 timelineMs = 0;
        double latitude = 0.0;
        double longitude = 0.0;
    };
    std::vector<std::vector<Fix>> route(qint64 stepMs = 500) const;
    // The first timeline ms after `timelineMs` where at() lands in another
    // `stepSeconds`-long stretch of the wall clock (a new second or minute)
    // or another clip starts, or -1 if none does.
    qint64 nextTick(qint64 timelineMs, int stepSeconds) const;

private:
    // Span `i`'s recording start, ms since the epoch of a clock read as UTC
    // (no daylight-saving jumps).
    qint64 baseMs(int i) const;
    // Span `i`'s GPS and motion, null where it has none.
    const Telemetry *gps(size_t i) const;
    const MotionTelemetry *motion(size_t i) const;

    SourceTimeMap m_map;
    std::vector<QDateTime> m_recorded;                            // per span
    std::vector<std::shared_ptr<const Telemetry>> m_gps;          // per span, null: none
    std::vector<std::shared_ptr<const MotionTelemetry>> m_motion; // likewise
    std::shared_ptr<const LateReadings> m_late;
    std::vector<int> m_lateFile; // per span: its file in m_late, -1 none
};

} // namespace title
