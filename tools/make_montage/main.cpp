// make_montage: Create video (montageproject) without the window -- the
// project it makes from some clips and a song, and optionally its export, to
// look at a style on real footage.

#include "ClipBackend.h"
#include "MontageProject.h"
#include "PrivacyBlur.h"
#include "ReframeExportController.h"
#include "RenderJobs.h"
#include "../core/MotionTelemetry.h"
#include "../core/Project.h"
#include "../core/Timeline.h"

#include <ClipMetadata.h>

#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void usage()
{
    std::printf("make_montage --out F.orp [options] clip...\n"
                "  --montage ID      lyric-ride, velocity, blast-off, full-throttle,\n"
                "                    word-rush, rapid-fire, colour-burst, spin-out,\n"
                "                    night-lights, light-show, christmas,\n"
                "                    gym-hype, workout,\n"
                "                    beat-drop, glitch-hype,\n"
                "                    kinetic-type, sing-along, freeze-frame, countdown,\n"
                "                    trailer, dual-cam,\n"
                "                    year-recap, moto-hype, road-trip, cinematic,\n"
                "                    rider-pov, day-recap,\n"
                "                    product-launch, flash-sale, brand-story, top-list,\n"
                "                    before-after, customer-voice, event-promo, place-tour,\n"
                "                    food-promo, adrenaline, drop-zone, chase, bullet-time,\n"
                "                    highlight-reel, cyber-run, party-time, postcards,\n"
                "                    super-8, love-story, mini-vlog,\n"
                "                    big-splash, pool-session, deep-blue, swim-diary\n"
                "  --part A-B        only this of the clip before it, in seconds, once for\n"
                "                    each part; A-B+ in one piece\n"
                "  --look X,Y        ... the part before it looking at this point of the\n"
                "                    recorded sphere, 0..1\n"
                "  --lyrics F        an .lrc, .srt or text file\n"
                "  --lyrics-look X   small, large; default: the style's\n"
                "  --song F          an audio file\n"
                "  --song-start SEC  default: where the music picks up\n"
                "  --length SEC      default 30\n"
                "  --seed N          another version\n"
                "  --title T         --end-title T\n"
                "  --design ID       how the titles are drawn: magazine, stencil,\n"
                "                    signature, cinema, frame, fill, halves, swiss,\n"
                "                    retro, trails, marquee, festive, candy, power, barbell,\n"
                "                    offer, label, water,\n"
                "                    poster, speed, bars,\n"
                "                    sticker, brush, neon, comic, echo, glitch, badge,\n"
                "                    editorial, cutout (also -through, -split, -wall,\n"
                "                    -colour, -paper), plain; default: the style's\n"
                "  --facing X        auto, road, rider\n"
                "  --size WxH        default 1080x1920\n"
                "  --export F.mp4    render it too\n"
                "  --bitrate KBPS    default 20000\n");
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QString out, video;
    qint64 kbps = 20000;
    montageproject::Request r;
    r.output.aspect = OutputSettings::Aspect::Portrait9x16;
    r.output.width = 1080;
    r.output.height = 1920;
    r.options.style = QStringLiteral("moto-hype");
    const QStringList args = QCoreApplication::arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString &k = args[i];
        if (!k.startsWith(QLatin1String("--"))) {
            r.files << QFileInfo(k).absoluteFilePath();
            continue;
        }
        if (i + 1 >= args.size()) {
            usage();
            return 2;
        }
        const QString v = args[++i];
        if (k == QLatin1String("--out"))
            out = QFileInfo(v).absoluteFilePath();
        else if (k == QLatin1String("--part") && !r.files.isEmpty()) {
            const bool whole = v.endsWith(QLatin1Char('+'));
            const QString span = whole ? v.chopped(1) : v;
            r.parts[r.files.last()].push_back(
                {std::llround(span.section(QLatin1Char('-'), 0, 0).toDouble() * 1000.0),
                 std::llround(span.section(QLatin1Char('-'), 1, 1).toDouble() * 1000.0), whole});
        } else if (k == QLatin1String("--look") && !r.files.isEmpty() &&
                   !r.parts.value(r.files.last()).isEmpty()) {
            montage::Source::Part &part = r.parts[r.files.last()].last();
            part.looks = {{part.fromMs, v.section(QLatin1Char(','), 0, 0).toDouble(),
                           v.section(QLatin1Char(','), 1, 1).toDouble()}};
        } else if (k == QLatin1String("--montage"))
            r.options.style = v;
        else if (k == QLatin1String("--song"))
            r.song = QFileInfo(v).absoluteFilePath();
        else if (k == QLatin1String("--song-start"))
            r.options.songFromMs = qint64(v.toDouble() * 1000.0);
        else if (k == QLatin1String("--lyrics")) {
            QFile f(v);
            if (!f.open(QIODevice::ReadOnly)) {
                std::fprintf(stderr, "can't read %s\n", qPrintable(v));
                return 1;
            }
            r.options.words = lyrics::parse(QString::fromUtf8(f.readAll()));
        } else if (k == QLatin1String("--lyrics-look"))
            r.options.wordsLook = v == QLatin1String("small")   ? montage::Options::WordsLook::Small
                                  : v == QLatin1String("large") ? montage::Options::WordsLook::Large
                                                                : montage::Options::WordsLook::Auto;
        else if (k == QLatin1String("--length"))
            r.options.lengthMs = qint64(v.toDouble() * 1000.0);
        else if (k == QLatin1String("--seed"))
            r.options.seed = v.toUInt();
        else if (k == QLatin1String("--title"))
            r.options.title = v;
        else if (k == QLatin1String("--end-title"))
            r.options.endTitle = v;
        else if (k == QLatin1String("--design"))
            r.options.design = v;
        else if (k == QLatin1String("--facing"))
            r.facing = v == QLatin1String("road")    ? montageproject::Facing::Road
                       : v == QLatin1String("rider") ? montageproject::Facing::Rider
                                                     : montageproject::Facing::Auto;
        else if (k == QLatin1String("--size") && v.contains(QLatin1Char('x'))) {
            r.output.width = v.section(QLatin1Char('x'), 0, 0).toInt();
            r.output.height = v.section(QLatin1Char('x'), 1, 1).toInt();
            r.output.aspect = r.output.width > r.output.height
                                  ? OutputSettings::Aspect::Landscape16x9
                                  : OutputSettings::Aspect::Portrait9x16;
        } else if (k == QLatin1String("--export"))
            video = QFileInfo(v).absoluteFilePath();
        else if (k == QLatin1String("--bitrate"))
            kbps = v.toLongLong();
        else {
            usage();
            return 2;
        }
    }
    if (out.isEmpty() || r.files.isEmpty() || !montage::findStyle(r.options.style)) {
        usage();
        return 2;
    }

    const montageproject::ReadMotion motion = [](const QString &path,
                                                 const std::function<bool(double)> &progress) {
        return std::make_shared<const MotionTelemetry>(
            camera::ReadClipTelemetry(path.toStdString(), progress).motion);
    };
    QString last;
    montageproject::Media media =
        montageproject::read(r, ClipBackend::real(), motion, [&last](const QString &label, double) {
            if (label != last)
                std::printf("%s\n", qPrintable(label));
            last = label;
            return true;
        });
    montageproject::review(
        media, r, montageproject::stillRenderer({}), [](const QString &, double) { return true; },
        montageproject::finders({}));
    for (const montageproject::Media::File &f : media.files) {
        std::printf("faces %s:", qPrintable(QFileInfo(f.item.path).fileName()));
        for (const montage::Source::Face &l : f.source.faces)
            if (l.seen)
                std::printf(" %.0fs(%.0f,%.0f %.0fdeg)", l.atMs / 1000.0, l.yawDeg, l.pitchDeg,
                            l.sizeDeg);
            else
                std::printf(" %.0fs(-)", l.atMs / 1000.0);
        std::printf("\n");
    }
    for (const montageproject::Media::File &f : media.files) {
        double most = 0.0;
        for (const montage::Source::LightLook &l : f.source.lights)
            for (const montage::Source::Light &one : l.seen)
                most = std::max(most, one.strength);
        if (!f.source.lights.isEmpty())
            std::printf("lights %s: %d looks, the best %.2f\n",
                        qPrintable(QFileInfo(f.item.path).fileName()), int(f.source.lights.size()),
                        most);
    }
    for (const montageproject::Media::File &f : media.files) {
        if (f.source.moves.isEmpty())
            continue;
        std::printf("moves %s: a digit a second, 9 the most:\n  ",
                    qPrintable(QFileInfo(f.item.path).fileName()));
        for (qsizetype i = 0; i < f.source.energy.size(); i += 2)
            std::printf("%d", int(std::clamp(f.source.energy[i] * 6.0f, 0.0f, 9.0f)));
        std::printf("\n");
    }
    for (const montageproject::Media::File &f : media.files) {
        if (f.source.swims.isEmpty())
            continue;
        std::printf("swims %s:", qPrintable(QFileInfo(f.item.path).fileName()));
        constexpr const char *kKinds[] = {"jump", "plunge", "under", "stroke"};
        for (const montage::Source::Swim &m : f.source.swims) {
            std::printf(" %s@%.1fs+%.1f(%.2f", kKinds[int(m.kind)], m.atMs / 1000.0,
                        m.spanMs / 1000.0, m.strength);
            if (!m.spots.isEmpty())
                std::printf(" %.0f,%.0f", m.spots.first().yawDeg, m.spots.first().pitchDeg);
            std::printf(")");
        }
        std::printf("\n");
    }
    for (const QString &why : media.refused)
        std::printf("left out: %s\n", qPrintable(why));
    for (const montageproject::Media::File &f : media.files)
        std::printf("%s: %.1f s, %.2f fps, road at %.0f deg, %d marks, %d views left out\n",
                    qPrintable(QFileInfo(f.item.path).fileName()), f.source.durationMs / 1000.0,
                    f.source.fps, f.source.roadYawDeg, int(f.source.marks.size()),
                    int(f.source.duds.size()));
    for (const QString &name : media.facingUnknown)
        std::printf("%s: the way it travels isn't known\n", qPrintable(name));
    if (media.song.beatsMs.size() > 1)
        std::printf("song: %.1f s, %d beats, %.1f bpm\n", media.song.durationMs / 1000.0,
                    int(media.song.beatsMs.size()),
                    60000.0 * double(media.song.beatsMs.size() - 1) /
                        (media.song.beatsMs.last() - media.song.beatsMs.first()));

    Project project;
    if (!montageproject::build(project, media, r)) {
        std::fprintf(stderr, "no clip is long enough\n");
        return 1;
    }
    const Timeline &t = *project.timeline();
    for (int i = 0; i < t.count(); ++i) {
        const ClipItem &c = t.clipAt(i);
        std::printf("%7.3f s  %s  %.2f-%.2f s  x%.2g  %d keys\n", t.clipToTimeline(i, 0) / 1000.0,
                    qPrintable(QFileInfo(c.sourcePath).fileName()), c.trimInMs / 1000.0,
                    c.trimOutMs / 1000.0, c.speed, int(c.reframe.count()));
    }
    QString error;
    if (!project.save(out, &error)) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return 1;
    }
    std::printf("wrote %s, %.2f s\n", qPrintable(out), t.totalDurationMs() / 1000.0);
    if (video.isEmpty())
        return 0;

    PrivacyBlur privacy;
    ReframeExportController::Request req;
    req.outPath = video;
    req.fps = r.output.effectiveFps(t.clipAt(0).fps);
    req.outWidth = r.output.width;
    req.outHeight = r.output.height;
    req.bitrateKbps = kbps;
    for (int i = 0; i < t.count(); ++i)
        req.clips.push_back(renderjobs::clipJob(t.clipAt(i), t, privacy));
    req.mix = renderjobs::mixClips(t);
    req.insets = renderjobs::insetJobs(t, req.outWidth, req.outHeight, privacy);
    ReframeExportController exporter;
    bool ok = false;
    QObject::connect(&exporter, &ReframeExportController::finished,
                     [&](bool done, const QString &message, const QString &, const QString &more) {
                         ok = done;
                         if (!message.isEmpty())
                             std::printf("%s %s\n", qPrintable(message), qPrintable(more));
                     });
    exporter.run(req);
    std::printf(ok ? "exported %s\n" : "export failed: %s\n", qPrintable(video));
    return ok ? 0 : 1;
}
