#include "Captions.h"

#include "TitleDesign.h"
#include "TitlePresets.h"
#include "TitleRender.h"
#include "../core/Timeline.h"
#include "../core/TitleClock.h"

#include <QCoreApplication>
#include <QFontDatabase>

#include <algorithm>

namespace captions {

namespace {

QString tr(const char *text) { return QCoreApplication::translate("captions", text); }

struct Plain {
    const char *id;
    uint32_t rgb;
    bool box;
};
constexpr Plain kPlain[] = {{"quiet", 0xffffff, false},
                            {"bold", 0xffffff, false},
                            {"yellow", 0xffe100, false},
                            {"box", 0xffffff, true}};

const Plain *plain(const QString &id)
{
    for (const Plain &p : kPlain)
        if (id == QLatin1String(p.id))
            return &p;
    return nullptr;
}

} // namespace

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

QList<Look> looks()
{
    QList<Look> out{
        {QStringLiteral("bold"), tr("Bold"), tr("Large white capitals with a dark edge.")},
        {QStringLiteral("yellow"), tr("Yellow"), tr("Large yellow capitals with a dark edge.")},
        {QStringLiteral("box"), tr("On a box"),
         tr("White on a dark box: easy to read over anything.")},
        {QStringLiteral("quiet"), tr("Discreet"), tr("Small and plain, near the foot.")}};
    for (const titledesign::Info &d : titledesign::all())
        out << Look{d.id, d.name, d.toolTip};
    return out;
}

int lettersPerRow(const QString &look, double aspect)
{
    const bool upright = aspect < 1.0;
    return look == QLatin1String("quiet") ? (upright ? 26 : 44) : (upright ? 18 : 30);
}

int add(Timeline &timeline, const QList<speech::Cue> &cues, qint64 startMs, const QString &look,
        double aspect)
{
    if (cues.isEmpty() || !(aspect > 0.0))
        return 0;
    const Plain *simple = plain(look);
    const titledesign::Info *design = simple ? nullptr : titledesign::find(look);
    if (!simple && !design)
        simple = &kPlain[1];
    const titlepresets::Preset *preset = titlepresets::find(
        titlepresets::designPreset(design ? design->design : title::Design::None));
    if (!preset)
        preset = &titlepresets::all().first();
    const bool upright = aspect < 1.0;
    const bool quiet = simple && look == QLatin1String("quiet");
    // On an upright frame clear of what the apps lay over its foot.
    const float y = quiet ? (upright ? 0.77f : 0.88f) : (upright ? 0.7f : 0.82f);

    title::Style style = titlepresets::styleFor(*preset);
    if (design) {
        style = titledesign::styled(style, design->design);
    } else {
        style.design = title::Design::None;
        style.rgb = simple->rgb;
        style.letterSpacing = 0.0f;
        style.outline = {};
        style.box = {};
        if (quiet || simple->box)
            setQuietFont(style);
        else
            setHeavyFont(style);
        if (simple->box) {
            style.shadow.on = false;
            style.box.on = true;
            style.box.rgb = 0x101010;
            style.box.opacity = 0.78f;
        } else {
            style.shadow.on = true;
            if (!quiet) {
                style.outline.on = true;
                style.outline.rgb = 0x000000;
                style.outline.width = 0.05f;
            }
        }
    }
    // One size for all of them, the longest one's: the words don't jump.
    float size = quiet ? (upright ? 0.033f : 0.045f) : (upright ? 0.05f : 0.08f);
    const auto shown = [&](const speech::Cue &c) {
        const QString text = title::escapeBraces(c.text);
        return quiet || (simple && simple->box) ? text : text.toUpper();
    };
    for (const speech::Cue &c : cues)
        size = std::min(size, fittingSize(shown(c), style, aspect));

    const qint64 endMs = startMs + cues.last().startMs + cues.last().spanMs;
    const QString name = tr("Subtitles");
    int track =
        timeline.freeTrackFor(startMs, endMs, true, [&](const Track &t) { return t.name == name; });
    if (!track) {
        track = timeline.addTrack(Track::Kind::Video, name);
        timeline.moveTrack(track, 0); // over what else is laid on the video
    }
    int first = 0;
    for (const speech::Cue &c : cues) {
        style.text = shown(c);
        inset::Look at = title::defaultLook();
        inset::Motion motion;
        if (design) {
            placeDesigned(at, style, aspect, y, 0.8f);
            motion = preset->motion;
            motion.in.ms = std::min<int64_t>(motion.in.ms, c.spanMs * 9 / 20);
            motion.out.ms = std::min<int64_t>(motion.out.ms, c.spanMs / 4);
        } else {
            at.width = size;
            at.centerX = 0.5f;
            at.centerY = y;
        }
        const int id =
            timeline.addTitleClip(track, startMs + c.startMs, style, c.spanMs, at, motion);
        first = first ? first : id;
    }
    return first;
}

} // namespace captions
