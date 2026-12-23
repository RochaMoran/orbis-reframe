#include "MontageProject.h"

#include "MediaProbe.h"
#include "PrivacyBlur.h"
#include "ReframeExportController.h"
#include "RenderJobs.h"
#include "TitlePresets.h"
#include "../core/MotionTelemetry.h"
#include "../core/Project.h"
#include "../core/Timeline.h"

#include <orbis-core/audio/Beats.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImage>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>

namespace montageproject {
namespace {

QString tr(const char *text) { return QCoreApplication::translate("MontageProject", text); }

// How steady the clips are held: Lean follow, as the templates.
constexpr float kSteady = 0.6f;
// The song goes out over the last of the video.
constexpr qint64 kSongFadeMs = 1200;
// The song's words: their size and how far down the frame they are.
constexpr float kSungSize = 0.085f;
constexpr float kSungY = 0.3f;

// The largest text size at which `text` fits the frame across: a letter is
// about 0.66 em wide in the bold fonts titles use, its spacing on top.
float fittingSize(const QString &text, const title::Style &style, double aspect)
{
    qsizetype longest = 1;
    for (const QString &line : text.split(QLatin1Char('\n')))
        longest = std::max(longest, line.size());
    return float(0.86 * aspect / ((0.66 + style.letterSpacing) * double(longest)));
}

// The heaviest plain font there is, for words the video shows through and
// words sung: thin letters would leave nothing to see.
void setHeavyFont(title::Style &style)
{
    static const QString family = [] {
        const QStringList have = QFontDatabase::families();
        for (const char *name : {"Montserrat Black", "Montserrat ExtraBold", "Segoe UI Black",
                                 "Arial Black", "Inter Black", "Noto Sans Black"})
            if (const QString f = QString::fromLatin1(name); have.contains(f))
                return f;
        return QString();
    }();
    if (!family.isEmpty()) {
        style.font = family;
        style.bold = false; // it is already
    }
}

} // namespace

QDateTime filmedAt(const QString &path)
{
    static const QRegularExpression digits(
        QStringLiteral("(?<!\\d)(20\\d{6})(?:_(\\d{6}))?(?!\\d)"));
    const QFileInfo file(path);
    if (const auto m = digits.match(file.fileName()); m.hasMatch())
        if (const QDate d = QDate::fromString(m.captured(1), QStringLiteral("yyyyMMdd"));
            d.isValid()) {
            const QTime t = QTime::fromString(m.captured(2), QStringLiteral("HHmmss"));
            return QDateTime(d, t.isValid() ? t : QTime(0, 0));
        }
    return file.lastModified();
}

Media read(const Request &request, const ClipBackend &backend, const ReadMotion &motion,
           const std::function<bool(const QString &, double)> &progress)
{
    Media out;
    QStringList files = request.files;
    std::sort(files.begin(), files.end(), [](const QString &a, const QString &b) {
        return QFileInfo(a).fileName() < QFileInfo(b).fileName();
    });
    const double steps = double(files.size()) + (request.song.isEmpty() ? 0.0 : 1.0);
    double done = 0.0;
    QStringList seen;
    for (const QString &path : files) {
        const QString name = QFileInfo(path).fileName();
        const QString label = tr("Looking through %1…").arg(name);
        if (!progress(label, done / steps))
            return {};
        QString why;
        stitch::ClipProbe probe;
        probe.lens_guards = stitch::LensGuardProfiles::all(); // a flat video's
        const std::optional<MediaItem> item = probeMedia(path, &why, backend.probe, &probe);
        const double base = done / steps;
        done += 1.0;
        if (!item || item->kind == MediaItem::Kind::Audio) {
            out.refused << tr("%1: %2").arg(name, item ? tr("not a video") : why);
            continue;
        }
        if (seen.contains(item->path))
            continue; // another file of a take or a split recording already in
        seen << item->path;
        Media::File f;
        f.item = *item;
        f.lensGuards = probe.lens_guards;
        f.audioStreams = backend.audioStreamCount(item->path.toStdString());
        montage::Source &s = f.source;
        s.durationMs = item->durationMs;
        s.fps = item->fps > 0.0 ? item->fps : 30.0;
        s.flat = item->kind == MediaItem::Kind::Video;
        if (const QDate day = filmedAt(item->path).date(); day.isValid()) {
            s.year = day.year();
            s.month = day.month();
        }
        for (int64_t ms : probe.highlight_ms)
            s.marks.push_back(ms);
        for (const SourceGap &g : item->gaps())
            s.gaps.push_back({g.fromMs, g.toMs});
        if (!s.flat) {
            bool stopped = false;
            const auto m = motion(item->path, [&](double fraction) {
                stopped = stopped || !progress(label, base + fraction / steps);
                return !stopped;
            });
            if (stopped)
                return {};
            if (m)
                s.energy = montage::energyOf(*m, s.durationMs);
            const std::optional<double> travel = m ? m->travelYawDeg() : std::nullopt;
            if (request.facing == Facing::Rider)
                s.roadYawDeg = 180.0;
            else if (request.facing == Facing::Auto && travel)
                s.roadYawDeg = *travel;
            else if (request.facing == Facing::Auto)
                out.facingUnknown << name;
            f.handheld = !travel;
            s.ride = travel.has_value();
        }
        out.files.push_back(f);
    }
    if (!request.song.isEmpty()) {
        const QString name = QFileInfo(request.song).fileName();
        const QString label = tr("Finding the beat of %1…").arg(name);
        if (!progress(label, done / steps))
            return {};
        std::string err;
        const orbiscore::BeatTrack t = orbiscore::ReadBeats(request.song.toStdString(), err);
        if (t.durationSec > 0.0) {
            out.songItem.path = QFileInfo(request.song).absoluteFilePath();
            out.songItem.kind = MediaItem::Kind::Audio;
            out.songItem.durationMs = std::llround(t.durationSec * 1000.0);
            out.song.durationMs = out.songItem.durationMs;
            for (double b : t.beatsSec)
                out.song.beatsMs.push_back(b * 1000.0);
            for (float l : t.loudness)
                out.song.loudness.push_back(l);
            out.song.downbeat = t.downbeat;
        } else {
            out.refused << tr("%1: %2").arg(name, QString::fromStdString(err));
        }
        if (!progress(label, 1.0))
            return {};
    }
    return out;
}

bool worthSeeing(const QImage &picture)
{
    if (picture.isNull())
        return true;
    const QImage grey = picture.convertToFormat(QImage::Format_Grayscale8);
    double sum = 0.0, squares = 0.0;
    int dark = 0;
    for (int y = 0; y < grey.height(); ++y) {
        const uchar *row = grey.constScanLine(y);
        for (int x = 0; x < grey.width(); ++x) {
            sum += row[x];
            squares += double(row[x]) * row[x];
            dark += row[x] < 32;
        }
    }
    const double n = double(grey.width()) * grey.height();
    const double mean = sum / n;
    const double spread = std::sqrt(std::max(0.0, squares / n - mean * mean));
    return mean > 52.0 && dark < 0.5 * n && spread > 20.0;
}

Still stillRenderer(const renderjobs::Tracks &tracks)
{
    using Stabilizer = std::shared_ptr<const orbiscore::GyroStabilizer>;
    return [tracks, built = std::make_shared<QHash<QString, Stabilizer>>()](
               const ClipItem &clip, qint64 sourceMs, int width, int height) {
        const Timeline none;
        const PrivacyBlur privacy;
        ReframeExportController::ClipJob job = renderjobs::clipJob(clip, none, privacy, tracks);
        // A file's clips are all steadied alike (build()).
        auto it = built->find(clip.sourcePath);
        if (it == built->end()) {
            job.buildStab();
            it = built->insert(clip.sourcePath, job.stab);
        }
        job.stab = *it;
        job.stabTrack = {};
        QString error;
        return ReframeExportController::renderStill(job, sourceMs, clip.reframe.sample(sourceMs),
                                                    width, height, error);
    };
}

bool review(Media &media, const Request &request, const Still &still,
            const std::function<bool(const QString &, double)> &progress)
{
    constexpr int kRounds = 12;
    const bool upright = request.output.height > request.output.width;
    const int width = upright ? 144 : 256, height = upright ? 256 : 144;
    QSet<QString> seen;
    QHash<QString, int> good;
    for (int round = 0; round < kRounds; ++round) {
        Project trial;
        if (!build(trial, media, request))
            return true;
        const Timeline &t = *trial.timeline();
        bool changed = false;
        for (int i = 0; i < t.count(); ++i) {
            if (!progress(tr("Checking the shots…"), (round + double(i) / t.count()) / kRounds))
                return false;
            const ClipItem &c = t.clipAt(i);
            if (c.flat)
                continue;
            // Near both ends too: a hand or a sleeve over the lens comes and
            // goes within a shot.
            bool fine = true, looked = false;
            for (double part : {0.5, 0.2, 0.8}) {
                const qint64 atMs = c.trimInMs + std::llround(part * double(c.trimmedDurationMs()));
                const ReframePose pose = c.reframe.sample(atMs);
                const QString key =
                    QStringLiteral("%1 %2 %3").arg(c.sourcePath).arg(atMs).arg(pose.yaw);
                if (seen.contains(key))
                    continue;
                seen.insert(key);
                looked = true;
                if (worthSeeing(still(c, atMs, width, height)))
                    continue;
                for (Media::File &f : media.files)
                    if (f.item.path == c.sourcePath)
                        f.source.duds.push_back(
                            {atMs, double(pose.yaw) * 180.0 / std::numbers::pi});
                fine = false;
                break;
            }
            if (fine && looked)
                ++good[c.sourcePath];
            if (fine)
                continue;
            changed = true;
        }
        // A clip that keeps coming up dark goes, while there are others.
        int left = int(std::count_if(media.files.begin(), media.files.end(), [](const auto &f) {
            return f.source.durationMs >= montage::kMinSourceMs;
        }));
        for (Media::File &f : media.files)
            if (left > 1 && f.source.durationMs > 0 && f.source.duds.size() >= 4 &&
                f.source.duds.size() > good.value(f.item.path)) {
                f.source.durationMs = 0;
                --left;
                media.refused << tr("%1: too dark").arg(QFileInfo(f.item.path).fileName());
            }
        if (!changed)
            break;
    }
    return true;
}

bool build(Project &project, const Media &media, const Request &request,
           const std::function<SourceStitch(const Media::File &)> &stitch)
{
    QList<montage::Source> sources;
    for (const Media::File &f : media.files)
        sources.push_back(f.source);
    const montage::Style *found = montage::findStyle(request.options.style);
    const montage::Style &style = found ? *found : montage::styles().first();
    montage::Options options = request.options;
    options.aspect = request.output.aspectRatio();
    const montage::Plan plan = montage::plan(sources, media.song, options);
    if (plan.shots.isEmpty())
        return false;

    QHash<QString, int> streams;
    for (const Media::File &f : media.files) {
        project.mediaPool()->add(f.item);
        streams.insert(f.item.path, f.audioStreams);
    }
    project.setAudioStreamCounter([streams](const QString &path) { return streams.value(path); });
    if (stitch)
        project.setStitchDefaults([files = media.files, stitch](const QString &path) {
            for (const Media::File &f : files)
                if (f.item.path == path)
                    return stitch(f);
            return SourceStitch{};
        });
    project.setOutput(request.output);
    const double aspect = request.output.aspectRatio();
    Timeline *timeline = project.timeline();

    int before = 0;
    qint64 beforeOutMs = 0;
    for (const montage::Shot &shot : plan.shots) {
        const Media::File &f = media.files[shot.source];
        const MediaItem &item = f.item;
        const bool flat = f.source.flat;
        const qint64 fromMs = timeline->totalDurationMs();
        const int id =
            timeline->insertClip(timeline->count(), item.path, item.durationMs, item.fps,
                                 item.width, item.height, f.audioStreams, flat, f.lensGuards);
        if (shot.speed != 1.0)
            timeline->setClipSpeed(id, shot.speed);
        // A trim lands on a frame, so a shot's end is only near its beat: the
        // next one counts from where it did end, not from the beat, and the
        // cuts don't drift off the music.
        const qint64 inMs = shot.follows ? beforeOutMs : shot.inMs;
        const qint64 spanMs = std::max<qint64>(
            ClipItem::kMinTrimMs, std::llround(double(shot.endMs - fromMs) * shot.speed));
        timeline->setClipTrims(id, inMs, std::min(inMs + spanMs, item.durationMs));
        const ClipItem clip = *timeline->clipById(id);
        beforeOutMs = clip.trimOutMs;
        if (flat) {
            timeline->setClipFit(id, ClipItem::Fit::Fill);
        } else {
            // Lean follow keeps a ride's corners; a camera in the hand has no
            // posture to follow, and is held level.
            auto stab = orbiscore::StabConfig::preset(f.handheld ? orbiscore::StabMode::HorizonLock
                                                                 : orbiscore::StabMode::LeanFollow);
            if (!f.handheld)
                stab.windowYawSec = stab.windowPitchSec = stab.windowRollSec =
                    orbiscore::leanWindowFromStrength(kSteady);
            timeline->setClipStabilization(id, stab);
            ReframePose base;
            base.yaw = float(shot.yawDeg * std::numbers::pi / 180.0);
            if (shot.inset) {
                pane::Split split;
                split.layout = pane::Layout::Inset;
                split.insetCorner = pane::Corner::BottomRight;
                ReframePose back = base;
                back.yaw += std::numbers::pi_v<float>;
                back.fov = 1.6;
                const std::vector<Timeline::PanePose> panes{{0, base}, {1, back}};
                timeline->setClipSplit(id, split, clip.trimInMs, &panes);
            }
            if (shot.duo) {
                pane::Split split;
                split.layout = aspect < 1.0 ? pane::Layout::Stacked : pane::Layout::SideBySide;
                ReframePose back = base;
                back.yaw += std::numbers::pi_v<float>;
                const std::vector<Timeline::PanePose> panes{{0, base}, {1, back}};
                timeline->setClipSplit(id, split, clip.trimInMs, &panes);
            }
            const double length = shot.keys.isEmpty() ? 0.0 : shot.keys.last().sec;
            QList<ReframeKey> keys;
            for (const templates::MoveKey &k : shot.keys) {
                ReframeKey key;
                key.timeMs =
                    clip.trimInMs +
                    (length > 0.0 ? std::llround(double(clip.trimmedDurationMs()) * k.sec / length)
                                  : 0);
                key.pose = templates::poseOf(k, base);
                key.ease = k.ease;
                keys.push_back(key);
            }
            if (!keys.isEmpty())
                timeline->replaceClipReframeSpan(id, clip.trimInMs, clip.trimOutMs, keys);
        }
        const QString wanted = shot.look.isEmpty() ? style.look : shot.look;
        if (!wanted.isEmpty()) {
            fx::ClipEffects e;
            e.look = fx::Look{};
            e.look->preset = wanted.toStdString();
            timeline->setClipEffects(id, e);
        }
        if (before && shot.transition)
            timeline->setTransition(before, *shot.transition, shot.transitionMs);
        before = id;
    }

    const qint64 totalMs = timeline->totalDurationMs();
    if (!media.songItem.path.isEmpty()) {
        project.mediaPool()->add(media.songItem);
        const int track = timeline->addTrack(Track::Kind::Audio, tr("Music"));
        const int id =
            timeline->addAudioClip(track, media.songItem.path, media.songItem.durationMs, 0);
        timeline->setTrackClipTrimIn(id, plan.songInMs);
        timeline->setTrackClipTrimOut(id, plan.songInMs + totalMs);
        timeline->moveTrackClip(id, track, 0); // trimming its head moved it
        timeline->setTrackClipFades(id, 0, std::min(kSongFadeMs, totalMs / 4));
        // The clips' own sound under it, or off: on their tracks, so one
        // click brings all of it back.
        for (int i = 0; i < timeline->trackCount(); ++i)
            if (const Track &t = timeline->trackAt(i); t.isStreamTrack())
                timeline->setTrackAudio(t.id, style.cameraDb.value_or(0.0), !style.cameraDb);
    }

    // What covers the frame goes under every word: its tracks are made last,
    // and a new track is the lowest.
    QList<montage::Title> titles = plan.titles;
    const auto layer = [](const montage::Title &t) { return t.cover.on() ? 2 : t.ghost ? 1 : 0; };
    std::stable_sort(titles.begin(), titles.end(),
                     [&](const auto &a, const auto &b) { return layer(a) < layer(b); });
    QSet<int> above; // the tracks of the layers over the one being laid
    int laying = 0;
    for (const montage::Title &t : titles) {
        if (layer(t) != laying) {
            laying = layer(t);
            for (int i = 0; i < timeline->trackCount(); ++i)
                above.insert(timeline->trackAt(i).id);
        }
        const titlepresets::Preset *preset = titlepresets::find(t.preset);
        if (!preset || t.startMs >= totalMs)
            continue;
        const qint64 spanMs = std::min(t.spanMs, totalMs - t.startMs);
        title::Style words = titlepresets::styleFor(*preset);
        words.text = t.text;
        inset::Look look = preset->look;
        // A date's field is written out in about twenty letters.
        const QString shown =
            t.text.contains(QLatin1Char('{')) ? QString(26, QLatin1Char('0')) : t.text;
        const bool heavy = t.cover.on() || t.sung || t.large;
        if (heavy)
            setHeavyFont(words);
        // The heavy fonts are wider.
        const float fits = fittingSize(shown, words, aspect) * (heavy ? 0.88f : 1.0f);
        look.width =
            std::min(t.large  ? 0.3f
                     : t.sung ? (t.size > 0.0f ? t.size : kSungSize)
                              : look.width * (t.preset == QLatin1String("caption") ? 0.75f : 1.6f),
                     fits);
        inset::Motion motion = preset->motion;
        if (t.sung) {
            motion = t.motion;
            look.centerY = t.y > 0.0f ? t.y : kSungY;
            if (t.coloured)
                words.rgb = t.rgb;
        }
        if (t.ghost) {
            motion = {};
            look.centerX += t.dx;
            words.shadow.on = words.outline.on = false;
            words.rgb = t.rgb;
        }
        look.opacity *= t.opacity;
        if (t.cover.on()) {
            words.shadow.on = words.outline.on = words.box.on = false;
            words.cover = t.cover;
            words.cover.textSize = std::min(0.3f, fits);
            look = title::coverLook();
            look.opacity = t.opacity;
            motion = {};
        }
        // A word on screen for one beat has no time for more.
        motion.in.ms = std::min<int64_t>(motion.in.ms, spanMs / 3);
        motion.out.ms = std::min<int64_t>(motion.out.ms, spanMs / 4);
        int track =
            timeline->freeTrackFor(t.startMs, t.startMs + spanMs, true,
                                   [&](const Track &have) { return !above.contains(have.id); });
        if (!track)
            track = timeline->addTrack(Track::Kind::Video, t.cover.on() ? tr("Effects")
                                                           : t.ghost    ? tr("Glitch")
                                                                        : tr("Titles"));
        const int id = timeline->addTitleClip(track, t.startMs, words, spanMs, look, motion);
        if (t.fadeInMs > 0 || t.fadeOutMs > 0)
            timeline->setTrackClipFades(id, t.fadeInMs, t.fadeOutMs);
    }
    return true;
}

} // namespace montageproject
