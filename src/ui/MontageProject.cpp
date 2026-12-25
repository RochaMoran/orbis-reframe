#include "MontageProject.h"

#include "LightSpots.h"
#include "MediaProbe.h"
#include "PrivacyBlur.h"
#include "ReframeExportController.h"
#include "RenderJobs.h"
#include "TitleDesign.h"
#include "TitlePresets.h"
#include "TitleRender.h"
#include "../core/MotionTelemetry.h"
#ifdef ORBIS_REFRAME_HAVE_FACES
#include "../export/ReframeRenderer.h"
#include "../track/FaceDetector.h"
#include "../track/TrackGeometry.h"
#endif
#include "../core/Project.h"
#include "../core/Timeline.h"

#include <NativeStitchSource.h>
#include <VulkanHwDevice.h>
#include <orbis-core/audio/Beats.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImage>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>

namespace montageproject {
namespace {

QString tr(const char *text) { return QCoreApplication::translate("montageproject", text); }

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

// A plain font of a middle weight, for words that aren't to draw the eye.
void setQuietFont(title::Style &style)
{
    static const QString family = [] {
        const QStringList have = QFontDatabase::families();
        for (const char *name :
             {"Montserrat SemiBold", "Segoe UI Semibold", "Inter SemiBold", "Noto Sans SemiBold"})
            if (const QString f = QString::fromLatin1(name); have.contains(f))
                return f;
        return QString();
    }();
    style.bold = family.isEmpty();
    if (!family.isEmpty())
        style.font = family;
    style.italic = false;
    style.letterSpacing = 0.0f;
}

// The words sung or cut out go with the titles where their design's font is
// one of heavy capitals.
void setFontOf(title::Style &style, const QString &design)
{
    using title::Design;
    const titledesign::Info *i = titledesign::find(design);
    constexpr Design kHeavy[] = {Design::Poster,  Design::Speed,   Design::Bars,   Design::Sticker,
                                 Design::Comic,   Design::Echo,    Design::Glitch, Design::Swiss,
                                 Design::Stencil, Design::Marquee, Design::Candy,  Design::Power,
                                 Design::Barbell, Design::Offer};
    if (!i || std::ranges::find(kHeavy, i->design) == std::end(kHeavy))
        return;
    titledesign::registerFonts();
    style.font = i->font;
    style.bold = false;
}

// The size and height a title in a design gets: across nearly all of the
// frame, less where that would be too tall, and on an upright frame clear of
// what the apps lay over its foot.
void placeDesigned(inset::Look &look, const title::Style &style, double aspect, float y,
                   float scale)
{
    constexpr int kPx = 60;
    const titlerender::Picture pic = titlerender::render(style, kPx);
    if (pic.empty())
        return;
    const double tall = pic.widthPerFontPx * pic.height / pic.width; // ems
    // (An offer's number is what it is all about.)
    const bool seal = style.design == title::Design::Offer;
    const double most = aspect < 1.0 ? (seal ? 0.46 : 0.36) : (seal ? 0.6 : 0.5);
    look.width = float(std::min({0.95 * aspect / pic.widthPerFontPx, most / tall, 0.2})) * scale;
    const double half = look.width * tall / 2.0;
    look.centerX = 0.5f;
    look.centerY = float(std::clamp(double(y), half, (aspect < 1.0 ? 0.88 : 0.98) - half));
}

montage::Plan planOf(const Media &media, const Request &request)
{
    QList<montage::Source> sources;
    for (const Media::File &f : media.files)
        sources.push_back(f.source);
    montage::Options options = request.options;
    options.aspect = request.output.aspectRatio();
    return montage::plan(sources, media.song, options);
}

// Where the views picked for a clip's parts are, steadied: `stabAt` as
// ReadSphere, false when it isn't known.
void turnLooks(montage::Source &s, const std::function<bool(qint64 ms, float stab[9])> &stabAt)
{
    for (montage::Source::Part &p : s.parts)
        for (montage::Source::Part::Look &l : p.looks) {
            float stab[9];
            if (stabAt(l.atMs, stab))
                std::tie(l.yawDeg, l.pitchDeg) = bodymotion::viewOf(l.x, l.y, stab);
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

montage::Song songOf(const orbiscore::BeatTrack &track)
{
    montage::Song song;
    song.durationMs = std::llround(track.durationSec * 1000.0);
    for (double b : track.beatsSec)
        song.beatsMs.push_back(b * 1000.0);
    for (float l : track.loudness)
        song.loudness.push_back(l);
    song.downbeat = track.downbeat;
    return song;
}

Media read(const Request &request, const ClipBackend &backend, const ReadMotion &motion,
           const std::function<bool(const QString &, double)> &progress)
{
    Media out;
    QStringList files = request.files;
    // A routine goes by the list: the first clip with the first line.
    const montage::Style *style = montage::findStyle(request.options.style);
    if (!style || style->order != montage::Style::Order::Routine)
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
        for (const QString &named : {path, item->path})
            if (const auto it = request.parts.constFind(QFileInfo(named).absoluteFilePath());
                it != request.parts.constEnd())
                s.parts = *it;
        // Until review() knows how it is steadied.
        turnLooks(s, [](qint64, float stab[9]) {
            for (int i = 0; i < 9; ++i)
                stab[i] = i % 4 == 0 ? 1.0f : 0.0f;
            return true;
        });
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
            out.song = songOf(t);
        } else {
            out.refused << tr("%1: %2").arg(name, QString::fromStdString(err));
        }
        if (!progress(label, 1.0))
            return {};
    }
    return out;
}

bool worthSeeing(const QImage &picture, bool lights)
{
    if (picture.isNull())
        return true;
    const QImage grey = picture.convertToFormat(QImage::Format_Grayscale8);
    double sum = 0.0, squares = 0.0;
    int dark = 0, bright = 0;
    for (int y = 0; y < grey.height(); ++y) {
        const uchar *row = grey.constScanLine(y);
        for (int x = 0; x < grey.width(); ++x) {
            sum += row[x];
            squares += double(row[x]) * row[x];
            dark += row[x] < 32;
            bright += row[x] > 150;
        }
    }
    const double n = double(grey.width()) * grey.height();
    const double mean = sum / n;
    const double spread = std::sqrt(std::max(0.0, squares / n - mean * mean));
    // A night: dark, with something shining in it, or a dusk's sky.
    if (lights && spread > 12.0 && (mean > 26.0 || (mean > 5.0 && bright > 0.002 * n)))
        return true;
    return mean > 52.0 && dark < 0.5 * n && spread > 20.0;
}

bool covered(const QImage &picture)
{
    if (picture.isNull())
        return false;
    const QImage rgb = picture.convertToFormat(QImage::Format_RGB32);
    constexpr int kBlock = 16;
    // Where a view has its sky, its trees or its walls; the ground is often as
    // plain and as warm as a hand.
    const int rows = rgb.height() * 6 / 10 / kBlock, columns = rgb.width() / kBlock;
    int near = 0;
    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column) {
            double red = 0.0, green = 0.0, blue = 0.0, detail = 0.0;
            for (int y = row * kBlock; y < (row + 1) * kBlock; ++y) {
                const auto *line = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
                const auto *below = reinterpret_cast<const QRgb *>(rgb.constScanLine(y + 2));
                for (int x = column * kBlock; x < (column + 1) * kBlock; ++x) {
                    red += qRed(line[x]);
                    green += qGreen(line[x]);
                    blue += qBlue(line[x]);
                    const int beside = std::min(x + 2, rgb.width() - 1);
                    detail += std::abs(qGray(line[x]) - qGray(line[beside])) +
                              std::abs(qGray(line[x]) - qGray(below[x]));
                }
            }
            constexpr double kPixels = double(kBlock) * kBlock;
            const double light = (0.299 * red + 0.587 * green + 0.114 * blue) / kPixels;
            // Plain, neither black nor as bright as the sky, and of a skin's
            // warmth, whatever its shade.
            near += detail / kPixels < 16.0 && light > 30.0 && light < 185.0 && red >= green &&
                    (red - blue) / kPixels > 0.15 * light;
        }
    // Hands over the lens fill half of it and more; a rider's face and
    // shoulders, or an arm at the edge, less than a third.
    return near > 0.4 * rows * columns;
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

namespace {

// A clip's whole sphere at a moment, and how to steady it: the last clip asked
// for stays open.
class Spheres {
public:
    explicit Spheres(const renderjobs::Tracks &tracks)
        : m_tracks(tracks)
    {
    }
    // An empty frame when it can't be read. `stab`: ReframeView::stab.
    stitch::Frame at(const ClipItem &clip, qint64 sourceMs, float stab[9])
    {
        if (m_path != clip.sourcePath || m_mode != clip.stabilization.mode) {
            m_source.reset();
            m_path = clip.sourcePath;
            m_mode = clip.stabilization.mode;
            const Timeline none;
            const PrivacyBlur privacy;
            m_job = renderjobs::clipJob(clip, none, privacy, m_tracks);
            m_job.buildStab();
            stitch::PreviewStitchConfig config;
            config.width = 1920;
            config.height = 960;
            config.lensGuard = m_job.lensGuard;
            config.lensCalibration = m_job.lensCalibration;
            auto source = std::make_unique<stitch::NativeStitchSource>();
            if (source->Open(clip.sourcePath.toStdString(), config))
                m_source = std::move(source);
        }
        if (!m_source)
            return {};
        stitch::Frame frame = m_source->GetFrame(sourceMs);
        float m[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
        if (m_job.stab)
            m_job.stab->correctionMatrix(double(frame.timestamp_us) * 1e-6, m);
        std::copy(&m[0][0], &m[0][0] + 9, stab);
        return frame;
    }

private:
    renderjobs::Tracks m_tracks;
    QString m_path; // the clip `m_source` has open, steadied by `m_mode`
    orbiscore::StabMode m_mode = orbiscore::StabMode::Off;
    std::unique_ptr<stitch::NativeStitchSource> m_source;
    ReframeExportController::ClipJob m_job;
};

FindFace faceFinder([[maybe_unused]] const std::shared_ptr<Spheres> &spheres)
{
#ifdef ORBIS_REFRAME_HAVE_FACES
    const auto detector = std::make_shared<track::FaceDetector>();
    if (!detector->ready())
        return {};
    return [spheres, detector](const ClipItem &clip,
                               qint64 sourceMs) -> std::optional<montage::Source::Face> {
        constexpr int kSide = track::FaceDetector::kSide;
        constexpr double kFov = std::numbers::pi / 2.0;
        // Smaller ones are people going by.
        constexpr double kLeastDeg = 8.0;
        const core::GpuJobScope gpuJob;
        exportpipe::ReframeView view;
        view.pose.fov = view::fovFor(kFov, 0.0, 1.0);
        view.pose.distortion = 0.0f;
        const stitch::Frame frame = spheres->at(clip, sourceMs, view.stab);
        if (frame.rgba.empty())
            return std::nullopt;
        montage::Source::Face out;
        out.atMs = sourceMs;
        std::vector<uint8_t> picture(size_t(kSide) * kSide * 4);
        // Six views overlapping enough for a face on the edge of one to be
        // whole in the next.
        for (int i = 0; i < 6; ++i) {
            view.pose.yaw = float(i * std::numbers::pi / 3.0);
            exportpipe::RenderRectilinear(frame.rgba.data(), frame.width, frame.height,
                                          picture.data(), kSide, kSide, view);
            for (const track::FaceBox &b : detector->find(picture.data())) {
                const auto at = [&](double x, double y) {
                    return track::viewPointToStab(x / kSide, y / kSide, view.pose.yaw, 0.0, 0.0,
                                                  kFov, 0.0, 1.0);
                };
                const double middle = b.x + b.w / 2.0;
                const double size = track::angleBetween(at(middle, b.y), at(middle, b.y + b.h)) *
                                    180.0 / std::numbers::pi;
                if (size < kLeastDeg || size <= out.sizeDeg)
                    continue;
                double yaw = 0.0, pitch = 0.0;
                track::yawPitchFromDir(at(middle, b.y + b.h / 2.0), yaw, pitch);
                out.seen = true;
                out.yawDeg = yaw * 180.0 / std::numbers::pi;
                out.pitchDeg = pitch * 180.0 / std::numbers::pi;
                out.sizeDeg = size;
            }
        }
        return out;
    };
#else
    return {};
#endif
}

// The camera's own small preview of a clip reads several times as fast as the
// clip; without it the looks are further apart.
swimspots::Reel readReel(const renderjobs::Tracks &tracks, const ClipItem &clip, qint64 fromMs,
                         qint64 toMs, const std::function<bool(double)> &progress)
{
    const qint64 durationMs = toMs - fromMs;
    constexpr int kMostLooks = 5400, kMostSlowLooks = 300;
    const Timeline none;
    const PrivacyBlur privacy;
    ReframeExportController::ClipJob job = renderjobs::clipJob(clip, none, privacy, tracks);
    job.buildStab();
    stitch::PreviewStitchConfig config;
    config.width = 512;
    config.height = 256;
    config.proxy = true;
    config.seamFlow = false;
    config.lensGuard = job.lensGuard;
    config.lensCalibration = job.lensCalibration;
    stitch::NativeStitchSource source;
    if (!source.Open(clip.sourcePath.toStdString(), config))
        return {};
    swimspots::Reel out;
    const bool fast = source.UsingProxy();
    out.everyMs = !fast ? 1000 : durationMs < 240000 ? 250 : 500;
    out.everyMs = std::max(out.everyMs, int(durationMs / (fast ? kMostLooks : kMostSlowLooks)));
    for (qint64 ms = 0; ms < durationMs; ms += out.everyMs) {
        if (!progress(double(ms) / double(durationMs)))
            return {};
        const core::GpuJobScope gpuJob;
        const stitch::Frame frame = source.GetFrame(fromMs + ms);
        if (frame.rgba.empty())
            break;
        out.frames.push_back(swimspots::shrunk(frame.rgba.data(), frame.width, frame.height));
        float m[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
        if (job.stab)
            job.stab->correctionMatrix(double(frame.timestamp_us) * 1e-6, m);
        std::copy(&m[0][0], &m[0][0] + 9, out.stabs.emplace_back().begin());
    }
    return out;
}

} // namespace

Finders finders(const renderjobs::Tracks &tracks)
{
    const auto spheres = std::make_shared<Spheres>(tracks);
    return {faceFinder(spheres),
            [spheres](const ClipItem &clip,
                      qint64 sourceMs) -> std::optional<montage::Source::LightLook> {
                const core::GpuJobScope gpuJob;
                float stab[9];
                const stitch::Frame frame = spheres->at(clip, sourceMs, stab);
                if (frame.rgba.empty())
                    return std::nullopt;
                return montage::Source::LightLook{
                    sourceMs, lightspots::find(frame.rgba.data(), frame.width, frame.height, stab)};
            },
            [spheres](const ClipItem &clip, qint64 sourceMs, float stab[9]) {
                const core::GpuJobScope gpuJob;
                const stitch::Frame frame = spheres->at(clip, sourceMs, stab);
                return frame.rgba.empty()
                           ? bodymotion::Grey{}
                           : bodymotion::shrunk(frame.rgba.data(), frame.width, frame.height, 192);
            },
            [tracks](const ClipItem &clip, qint64 fromMs, qint64 toMs,
                     const std::function<bool(double)> &progress) {
                return readReel(tracks, clip, fromMs, toMs, progress);
            }};
}

namespace {

// When to look into a clip: `looks` of a length, evenly over what of it may be
// used. Each part picked by hand gets two at least, and one shown in one piece
// one every `wholeMs` (0: like the others).
QList<qint64> looksInto(const montage::Source &s, const std::function<int(qint64)> &looks,
                        qint64 wholeMs = 0)
{
    constexpr int kMostInWhole = 40;
    QList<qint64> out;
    const auto over = [&out](qint64 fromMs, qint64 lengthMs, int n) {
        for (int k = 0; k < n; ++k)
            out.push_back(fromMs + lengthMs * (2 * k + 1) / (2 * n));
    };
    if (s.parts.isEmpty()) {
        over(0, s.durationMs, looks(s.durationMs));
        return out;
    }
    qint64 all = 0;
    for (const montage::Source::Part &p : s.parts)
        all += p.toMs - p.fromMs;
    const double each = double(looks(all)) / double(std::max<qint64>(1, all));
    for (const montage::Source::Part &p : s.parts) {
        const qint64 length = std::min(p.toMs, s.durationMs) - p.fromMs;
        if (length < montage::kMinSourceMs)
            continue;
        int n = std::max(2, int(std::lround(each * double(length))));
        if (p.whole && wholeMs > 0)
            n = std::max(n, std::min(kMostInWhole, int(length / wholeMs)));
        over(p.fromMs, length, n);
    }
    return out;
}

// What of a clip to look for a swim in: all of it, or the parts picked by hand
// with a while on either side -- a camera at the edge is compared with how the
// place looks with nobody there.
QList<std::pair<qint64, qint64>> swimRanges(const montage::Source &s)
{
    constexpr qint64 kAroundMs = 20000;
    QList<std::pair<qint64, qint64>> out;
    for (const montage::Source::Part &p : s.parts)
        out.push_back({std::max<qint64>(0, p.fromMs - kAroundMs),
                       std::min(s.durationMs, p.toMs + kAroundMs)});
    std::sort(out.begin(), out.end());
    qint64 all = 0;
    for (qsizetype i = 0; i < out.size();) {
        if (i > 0 && out[i].first <= out[i - 1].second) {
            all += std::max<qint64>(0, out[i].second - out[i - 1].second);
            out[i - 1].second = std::max(out[i - 1].second, out[i].second);
            out.removeAt(i);
        } else {
            all += out[i].second - out[i].first;
            ++i;
        }
    }
    if (out.isEmpty() || all > s.durationMs * 7 / 10)
        out = {{0, s.durationMs}};
    return out;
}

} // namespace

bool review(Media &media, const Request &request, const Still &still,
            const std::function<bool(const QString &, double)> &progress, const Finders &find)
{
    const montage::Style *style = montage::findStyle(request.options.style);
    // A swim is looked for first: where it is found, the shots go by that and
    // not by faces.
    bool swims = false;
    // What was found is kept while the app runs: a long recording takes a
    // minute or two, and another style or version wants the same.
    static QMutex mutex;
    static QHash<QString, QList<montage::Source::Swim>> known;
    if (style && style->swim)
        for (Media::File &f : media.files) {
            montage::Source &s = f.source;
            s.swims.clear();
            if (s.durationMs < montage::kMinSourceMs)
                continue;
            const QFileInfo file(f.item.path);
            // (`handheld` says how it is steadied, which turns the views.)
            const QString all = QStringLiteral("%1|%2|%3|%4")
                                    .arg(file.absoluteFilePath())
                                    .arg(file.size())
                                    .arg(file.lastModified().toMSecsSinceEpoch())
                                    .arg(f.handheld);
            // (A flat video reads fast enough to look at it all.)
            const QList<std::pair<qint64, qint64>> ranges =
                s.flat ? QList<std::pair<qint64, qint64>>{{0, s.durationMs}} : swimRanges(s);
            QString key = all;
            if (ranges.first() != std::pair<qint64, qint64>(0, s.durationMs))
                for (const auto &[from, to] : ranges)
                    key += QStringLiteral("|%1-%2").arg(from).arg(to);
            {
                const QMutexLocker lock(&mutex);
                auto it = known.constFind(all);
                if (it == known.constEnd())
                    it = known.constFind(key);
                if (it != known.constEnd()) {
                    s.swims = *it;
                    swims = swims || !s.swims.isEmpty();
                    continue;
                }
            }
            bool read = true;
            const QString label = tr("Looking for swimming in %1…").arg(file.fileName());
            bool stopped = false;
            const auto on = [&](double fraction) {
                stopped = stopped || !progress(label, fraction);
                return !stopped;
            };
            if (s.flat) {
                const swimspots::Reel reel = swimspots::read(f.item.path, on);
                read = !reel.frames.empty();
                s.swims = swimspots::find(reel);
            } else if (find.reel) {
                Media one;
                one.files = {f};
                Project trial;
                if (!build(trial, one, request))
                    continue;
                const ClipItem clip = trial.timeline()->clipAt(0);
                for (const auto &[from, to] : ranges) {
                    const swimspots::Reel reel = find.reel(clip, from, to, on);
                    if (stopped)
                        return false;
                    read = read && !reel.frames.empty();
                    for (montage::Source::Swim m : swimspots::find(reel)) {
                        m.atMs += from;
                        for (montage::Source::Swim::Spot &spot : m.spots)
                            spot.atMs += from;
                        s.swims.push_back(m);
                    }
                }
            }
            if (stopped)
                return false;
            if (read) {
                const QMutexLocker lock(&mutex);
                known.insert(key, s.swims);
            }
            swims = swims || !s.swims.isEmpty();
        }
    const FindFace face = swims ? FindFace() : find.face;
    // Moments of a clip looked at for faces, and how near one of them the
    // middle of a shot counts as looked at.
    constexpr int kFaceLooks = 6, kMostFaceLooks = 16;
    constexpr qint64 kLookedMs = 1000;
    // In a part shown in one piece the view follows them.
    constexpr qint64 kWholeFaceMs = 1500;
    // With no more clips than this, the ones the video doesn't use are looked
    // at too: one may turn out to be a ride.
    constexpr int kLookAtAll = 12;
    const auto scan = [&](Media::File &f) {
        // A clip of the file, steadied as the video's will be.
        Media one;
        one.files = {f};
        Project trial;
        if (!build(trial, one, request))
            return true;
        const ClipItem clip = trial.timeline()->clipAt(0);
        montage::Source &s = f.source;
        s.faces.clear();
        const QList<qint64> looks = looksInto(
            s, [&](qint64 ms) { return std::clamp(int(ms / 60000), kFaceLooks, kMostFaceLooks); },
            kWholeFaceMs);
        for (int k = 0; k < looks.size(); ++k) {
            if (!progress(tr("Looking for faces in %1…").arg(QFileInfo(f.item.path).fileName()),
                          double(k) / double(looks.size())))
                return false;
            if (const auto seen = face(clip, looks[k]))
                s.faces.push_back(*seen);
        }
        return true;
    };
    const auto lookFor = [&](Media::File &f) {
        f.lookedForFaces = true;
        if (!scan(f))
            return false;
        const std::optional<double> rider = montage::riderYawDeg(f.source);
        if (!f.handheld || !rider)
            return true;
        // Fixed to something after all: steadied as a ride then, which turns
        // the views, so the faces are looked for again in those.
        f.handheld = false;
        f.source.ride = true;
        if (!scan(f))
            return false;
        if (request.facing == Facing::Auto) {
            f.source.roadYawDeg = montage::riderYawDeg(f.source).value_or(*rider) + 180.0;
            media.facingUnknown.removeAll(QFileInfo(f.item.path).fileName());
        }
        return true;
    };
    if (face && media.files.size() <= kLookAtAll)
        for (Media::File &f : media.files)
            if (!f.source.flat && f.source.durationMs >= montage::kMinSourceMs && !lookFor(f))
                return false;
    const bool lights = style && style->lights;
    // Lights go by in seconds, so they are looked for closely, once each clip
    // is steadied as it will be; and again over each shot of some.
    constexpr qint64 kLightsEveryMs = 4000;
    constexpr int kMostLightLooks = 50;
    constexpr qint64 kLitLookedMs = 400;
    const auto lookAt = [&](Media::File &f, const ClipItem &clip, qint64 atMs) {
        QList<montage::Source::LightLook> &have = f.source.lights;
        const auto look = find.lights(clip, atMs);
        have.insert(std::upper_bound(have.begin(), have.end(), atMs,
                                     [](qint64 ms, const auto &l) { return ms < l.atMs; }),
                    look ? *look : montage::Source::LightLook{atMs, {}});
    };
    if (lights && find.lights)
        for (Media::File &f : media.files) {
            if (f.source.flat || f.source.durationMs < montage::kMinSourceMs)
                continue;
            Media one;
            one.files = {f};
            Project trial;
            if (!build(trial, one, request))
                continue;
            const ClipItem clip = trial.timeline()->clipAt(0);
            f.source.lights.clear();
            const QList<qint64> looks = looksInto(f.source, [&](qint64 ms) {
                return std::clamp(int(ms / kLightsEveryMs), 1, kMostLightLooks);
            });
            for (int k = 0; k < looks.size(); ++k) {
                if (!progress(
                        tr("Looking for lights in %1…").arg(QFileInfo(f.item.path).fileName()),
                        double(k) / double(looks.size())))
                    return false;
                lookAt(f, clip, looks[k]);
            }
        }
    // Who trains in front of a camera that stands still: in a flat video all
    // the way through, in a 360 clip, where a look takes long, every so often.
    constexpr qint64 kMovesEveryMs = 2000, kMoveMs = 250;
    constexpr int kMostMoveLooks = 60;
    if (style && style->training)
        for (Media::File &f : media.files) {
            montage::Source &s = f.source;
            if (s.durationMs < montage::kMinSourceMs)
                continue;
            const QString label =
                tr("Looking for reps in %1…").arg(QFileInfo(f.item.path).fileName());
            bool stopped = false;
            const auto on = [&](double fraction) {
                stopped = stopped || !progress(label, fraction);
                return !stopped;
            };
            if (s.flat) {
                s.moves = bodymotion::watch(f.item.path, on);
            } else if (find.sphere) {
                Media one;
                one.files = {f};
                Project trial;
                if (!build(trial, one, request))
                    continue;
                const ClipItem clip = trial.timeline()->clipAt(0);
                const QList<qint64> looks = looksInto(s, [&](qint64 ms) {
                    return std::clamp(int(ms / kMovesEveryMs), 1, kMostMoveLooks);
                });
                bodymotion::Watcher watcher(true);
                QHash<qint64, std::array<float, 9>> stabs;
                for (int k = 0; k < looks.size() && on(double(k) / double(looks.size())); ++k) {
                    const qint64 atMs = looks[k];
                    std::array<float, 9> stab{};
                    const bodymotion::Grey before = find.sphere(clip, atMs, stab.data());
                    const bodymotion::Grey after = find.sphere(clip, atMs + kMoveMs, stab.data());
                    watcher.look(atMs, before, after);
                    stabs.insert(atMs, stab);
                }
                s.moves = watcher.moves();
                for (montage::Source::Move &m : s.moves) {
                    const auto [yaw, pitch] = bodymotion::viewOf(m.x, m.y, stabs[m.atMs].data());
                    m.yawDeg = yaw;
                    m.pitchDeg = pitch;
                }
            }
            if (stopped)
                return false;
            if (!s.moves.isEmpty())
                s.energy = montage::energyOf(s.moves, s.durationMs);
        }
    if (find.sphere)
        for (Media::File &f : media.files) {
            if (f.source.flat ||
                std::none_of(f.source.parts.begin(), f.source.parts.end(),
                             [](const montage::Source::Part &p) { return !p.looks.isEmpty(); }))
                continue;
            Media one;
            one.files = {f};
            Project trial;
            if (!build(trial, one, request))
                continue;
            const ClipItem clip = trial.timeline()->clipAt(0);
            turnLooks(f.source, [&](qint64 ms, float stab[9]) {
                return !find.sphere(clip, ms, stab).px.empty();
            });
        }
    constexpr int kRounds = 12;
    const bool upright = request.output.height > request.output.width;
    const int width = upright ? 144 : 256, height = upright ? 256 : 144;
    QSet<QString> seen;
    QHash<QString, int> good, dark;
    for (int round = 0; round < kRounds; ++round) {
        Project trial;
        if (!build(trial, media, request))
            return true;
        const Timeline &t = *trial.timeline();
        bool changed = false;
        const auto fileOf = [&media](const ClipItem &c) {
            return std::find_if(media.files.begin(), media.files.end(),
                                [&](const Media::File &f) { return f.item.path == c.sourcePath; });
        };
        for (int i = 0; face && i < t.count(); ++i) {
            const auto f = fileOf(t.clipAt(i));
            if (f == media.files.end() || f->source.flat || f->lookedForFaces)
                continue;
            changed = true;
            if (!lookFor(*f))
                return false;
        }
        if (changed)
            continue; // other shots now
        const QList<montage::Shot> shots = planOf(media, request).shots;
        // Where a shot's lights are at both ends of it and between, a clip at
        // a time: opening one takes longer than looking.
        if (lights && find.lights)
            for (Media::File &f : media.files)
                for (int i = 0; i < std::min(t.count(), int(shots.size())); ++i) {
                    const ClipItem &c = t.clipAt(i);
                    if (!shots[i].lit || c.sourcePath != f.item.path)
                        continue;
                    for (double part : {0.0, 0.5, 1.0}) {
                        const qint64 atMs = std::min(
                            c.trimInMs + std::llround(part * double(c.trimmedDurationMs())),
                            f.source.durationMs - 100);
                        if (std::any_of(f.source.lights.begin(), f.source.lights.end(),
                                        [&](const montage::Source::LightLook &l) {
                                            return std::abs(l.atMs - atMs) < kLitLookedMs;
                                        }))
                            continue;
                        if (!progress(tr("Checking the shots…"), double(round) / kRounds))
                            return false;
                        lookAt(f, c, atMs);
                        changed = true;
                    }
                }
        if (changed)
            continue;
        for (int i = 0; i < t.count(); ++i) {
            if (!progress(tr("Checking the shots…"), (round + double(i) / t.count()) / kRounds))
                return false;
            const ClipItem &c = t.clipAt(i);
            // (Found in the pictures already, and water is all one tone.)
            if (c.flat || (i < shots.size() && shots[i].swim))
                continue;
            // A shot of a face: is it there at that very moment, and where?
            const auto f = fileOf(c);
            if (face && f != media.files.end() && i < shots.size() && shots[i].faceAt >= 0.0) {
                const qint64 middle =
                    c.trimInMs + std::llround(shots[i].faceAt * double(c.trimmedDurationMs()));
                const auto near = [&](const montage::Source::Face &l) {
                    return std::abs(l.atMs - middle) < kLookedMs;
                };
                if (std::none_of(f->source.faces.begin(), f->source.faces.end(), near))
                    if (const auto seen = face(c, middle)) {
                        f->source.faces.push_back(*seen);
                        changed = true;
                        continue;
                    }
            }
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
                const QImage picture = still(c, atMs, width, height);
                const bool seeable = worthSeeing(picture, lights);
                if (seeable && !covered(picture))
                    continue;
                // A hand comes and goes: no reason to leave the whole clip out.
                if (!seeable)
                    ++dark[c.sourcePath];
                if (f != media.files.end())
                    f->source.duds.push_back({atMs, double(pose.yaw) * 180.0 / std::numbers::pi});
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
            // (Parts picked by hand stay: whoever picked them saw them.)
            if (left > 1 && f.source.durationMs > 0 && f.source.parts.isEmpty() &&
                dark.value(f.item.path) >= 4 && dark.value(f.item.path) > good.value(f.item.path)) {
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
    const montage::Style *found = montage::findStyle(request.options.style);
    const montage::Style &style = found ? *found : montage::styles().first();
    const montage::Plan plan = planOf(media, request);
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
            // Zoomed in by this much at the keys' zoom of 1: room to go out to
            // and to shake in.
            constexpr double kRoom = 1.15;
            // A view is about this wide: what a turn of it moves the picture.
            constexpr double kViewDeg = 90.0;
            const double length = shot.keys.isEmpty() ? 0.0 : shot.keys.last().sec;
            QList<FramingKey> keys;
            for (const templates::MoveKey &k : shot.keys) {
                FramingKey key;
                key.timeMs =
                    clip.trimInMs +
                    (length > 0.0 ? std::llround(double(clip.trimmedDurationMs()) * k.sec / length)
                                  : 0);
                const bool view = k.shape == templates::MoveKey::Shape::View;
                const double zoom = view ? std::max(1.0, kRoom / k.zoom) : 1.0;
                key.framing = {float(zoom),
                               float(shot.focusX + (view ? k.yawDeg / kViewDeg / zoom : 0.0)),
                               float(shot.focusY - (view ? k.pitchDeg / kViewDeg / zoom : 0.0))};
                key.ease = k.ease;
                keys.push_back(key);
            }
            FramingTrack framing;
            framing.setKeys(keys);
            timeline->setClipFraming(id, framing);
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
            ReframePose other;
            other.yaw = float(shot.backYawDeg * std::numbers::pi / 180.0);
            other.pitch = float(shot.backPitchDeg * std::numbers::pi / 180.0);
            if (shot.inset) {
                pane::Split split;
                split.layout = pane::Layout::Inset;
                split.insetCorner = pane::Corner::BottomRight;
                ReframePose back = other;
                back.fov = 1.6;
                const std::vector<Timeline::PanePose> panes{{0, base}, {1, back}};
                timeline->setClipSplit(id, split, clip.trimInMs, &panes);
            }
            if (shot.duo) {
                pane::Split split;
                split.layout = aspect < 1.0 ? pane::Layout::Stacked : pane::Layout::SideBySide;
                const std::vector<Timeline::PanePose> panes{{0, base}, {1, other}};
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
        if (style.songDb != 0.0)
            timeline->setTrackAudio(track, style.songDb, false);
        // The clips' own sound under it, or off: on their tracks, so one
        // click brings all of it back.
        for (int i = 0; i < timeline->trackCount(); ++i)
            if (const Track &t = timeline->trackAt(i); t.isStreamTrack())
                timeline->setTrackAudio(t.id, style.cameraDb.value_or(0.0), !style.cameraDb);
    }

    // What covers the frame goes under every word: its tracks are made last,
    // and a new track is the lowest.
    QList<montage::Title> titles = plan.titles;
    const auto layer = [](const montage::Title &t) {
        return t.cover.scenery() ? 3 : t.cover.on() ? 2 : t.ghost ? 1 : 0;
    };
    std::stable_sort(titles.begin(), titles.end(),
                     [&](const auto &a, const auto &b) { return layer(a) < layer(b); });
    const QString design = request.options.design.isEmpty() ? style.design : request.options.design;
    const montage::Cutout *cutout = montage::findCutout(design);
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
        const bool heavy = !t.designed && !t.quiet && (t.cover.on() || t.sung || t.large);
        if (t.preset == QLatin1String("caption")) {
            // The date and time: a small sign in narrow capitals.
            titledesign::registerFonts();
            words.font = QStringLiteral("Bebas Neue");
            words.letterSpacing = 0.08f;
        }
        if (heavy)
            setHeavyFont(words);
        if (t.quiet) {
            setQuietFont(words);
            words.rgb = 0xffffff;
        } else if (t.sung) {
            setFontOf(words, design);
        }
        // The heavy fonts are wider.
        const float fits = fittingSize(shown, words, aspect) * (heavy ? 0.88f : 1.0f);
        look.width =
            std::min(t.large  ? 0.3f
                     : t.sung ? (t.size > 0.0f ? t.size : kSungSize)
                              : look.width * (t.preset == QLatin1String("caption") ? 0.75f : 1.6f),
                     fits);
        inset::Motion motion = preset->motion;
        if (t.designed)
            placeDesigned(look, words, aspect, t.y, t.scale);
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
            if ((cutout || t.cover.move != title::Cover::Move::None) && !t.text.isEmpty()) {
                titledesign::registerFonts();
                words.font = cutout ? cutout->font : QStringLiteral("Anton");
                words.bold = false;
            }
            if (t.cover.move == title::Cover::Move::Wall) {
                // Seven rows or so on an upright frame, four on a wide one.
                words.cover.textSize = aspect < 1.0 ? 0.15f : 0.26f;
            } else if (t.cover.move != title::Cover::Move::None) {
                const QRectF box =
                    titledesign::letters(words, t.cover.move == title::Cover::Move::Stack)
                        .boundingRect();
                if (!box.isEmpty())
                    words.cover.textSize =
                        float(std::min({0.9 * aspect / box.width(), 0.62 / box.height(), 0.75}));
            } else if (cutout && !t.text.isEmpty()) {
                // As large as fits: more of the video in them.
                title::Style bare = words;
                bare.cover = {};
                constexpr int kPx = 60;
                if (const titlerender::Picture pic = titlerender::render(bare, kPx); !pic.empty())
                    words.cover.textSize = float(
                        std::min({0.96 * aspect / pic.widthPerFontPx,
                                  0.6 * pic.width / (pic.widthPerFontPx * pic.height), 0.45}));
            }
            look = title::coverLook();
            look.opacity = t.opacity;
            motion = {};
        }
        // A word on screen for one beat has no time for more.
        motion.in.ms = std::min<int64_t>(motion.in.ms, t.designed ? spanMs * 9 / 20 : spanMs / 3);
        motion.out.ms = std::min<int64_t>(motion.out.ms, spanMs / 4);
        if (t.designed && t.startMs + spanMs >= totalMs - 50)
            motion.out = {}; // the last thing seen stays up
        int track =
            timeline->freeTrackFor(t.startMs, t.startMs + spanMs, true,
                                   [&](const Track &have) { return !above.contains(have.id); });
        if (!track)
            track = timeline->addTrack(Track::Kind::Video, t.cover.scenery() ? tr("Scenery")
                                                           : t.cover.on()    ? tr("Effects")
                                                           : t.ghost         ? tr("Glitch")
                                                                             : tr("Titles"));
        const int id = timeline->addTitleClip(track, t.startMs, words, spanMs, look, motion);
        if (t.fadeInMs > 0 || t.fadeOutMs > 0)
            timeline->setTrackClipFades(id, t.fadeInMs, t.fadeOutMs);
    }
    return true;
}

} // namespace montageproject
