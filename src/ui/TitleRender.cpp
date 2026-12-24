#include "TitleRender.h"

#include "OverlayText.h"
#include "PictureCache.h"
#include "Scenery.h"
#include "TitleDesign.h"

#include <QFont>
#include <QFontMetricsF>
#include <QGlyphRun>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QTextBoundaryFinder>
#include <QTextLayout>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace titlerender {

namespace {

// Pictures made lately: a title is re-pushed to playback on every edit, and
// its text only changes on some; a title typing on makes one per letter.
struct CacheKey {
    title::Style style;
    int fontPx = 0;
    int visible = -1;
    bool tabular = false;
    double aspect = 1.0; // a cover's
    bool operator==(const CacheKey &o) const
    {
        return aspect == o.aspect && fontPx == o.fontPx && visible == o.visible &&
               tabular == o.tabular && style == o.style;
    }
};
PictureCache<CacheKey, Picture> &cache()
{
    static PictureCache<CacheKey, Picture> c(64, size_t(256) << 20);
    return c;
}
// Sizes without their pixels, for many more: every title of a project is asked
// for its own on each edit, and a song's words alone can be hundreds.
PictureCache<CacheKey, Picture> &sizes()
{
    static PictureCache<CacheKey, Picture> c(4096, 1);
    return c;
}

// The text as it is laid out: a line break is a line separator.
QString layoutText(const QString &text)
{
    QString t = text;
    t.replace(QLatin1Char('\n'), QChar::LineSeparator);
    return t;
}

// Where the first `n` graphemes of `text` end.
qsizetype graphemeEnd(const QString &text, int n)
{
    QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, text);
    for (int i = 0; i < n; ++i)
        if (f.toNextBoundary() < 0)
            return text.size();
    return std::max<qsizetype>(0, f.position());
}

QColor colorOf(uint32_t rgb, float opacity = 1.0f)
{
    QColor c = QColor::fromRgb(rgb & 0xffffff);
    c.setAlphaF(std::clamp(opacity, 0.0f, 1.0f));
    return c;
}

// One pass of a box blur of radius `r` along rows (`horizontal`) or columns,
// outside the image counting as clear.
void boxBlurPass(QImage &a, int r, bool horizontal)
{
    const int w = a.width(), h = a.height();
    const int n = horizontal ? w : h;
    const int lines = horizontal ? h : w;
    std::vector<int> src(static_cast<size_t>(n));
    for (int l = 0; l < lines; ++l) {
        auto px = [&](int i) -> uchar & {
            return horizontal ? a.scanLine(l)[i] : a.scanLine(i)[l];
        };
        for (int i = 0; i < n; ++i)
            src[size_t(i)] = px(i);
        int sum = 0;
        for (int i = 0; i < std::min(r, n); ++i)
            sum += src[size_t(i)];
        const int span = 2 * r + 1;
        for (int i = 0; i < n; ++i) {
            if (i + r < n)
                sum += src[size_t(i + r)];
            if (i - r - 1 >= 0)
                sum -= src[size_t(i - r - 1)];
            px(i) = uchar((sum + span / 2) / span);
        }
    }
}

// Three box passes each way: close to a Gaussian, reaching `extentPx` out.
void blur(QImage &alpha, double extentPx)
{
    const int r = static_cast<int>(extentPx / 3.0);
    if (r < 1)
        return;
    for (int pass = 0; pass < 3; ++pass) {
        boxBlurPass(alpha, r, true);
        boxBlurPass(alpha, r, false);
    }
}

// `visible` < 0: all of the text; else its first `visible` graphemes, the
// picture otherwise as it would be with all of it. `measure`: only its size,
// without pixels.
Picture draw(const title::Style &style, int fontPx, int visible, bool tabularDigits,
             bool measure = false)
{
    Picture pic;
    if (style.text.trimmed().isEmpty() || fontPx <= 0)
        return pic;
    if (style.design != title::Design::None && !style.cover.on()) {
        const QImage img =
            titledesign::draw(style, fontPx, visible < 0 ? 1.0 : double(visible) / kWindowSteps);
        if (img.isNull())
            return pic;
        pic.width = img.width();
        pic.height = img.height();
        auto rgba = std::make_shared<std::vector<uint8_t>>(size_t(pic.width) * pic.height * 4);
        for (int y = 0; y < pic.height; ++y)
            std::memcpy(rgba->data() + size_t(y) * pic.width * 4, img.constScanLine(y),
                        size_t(pic.width) * 4);
        pic.rgba = std::move(rgba);
        pic.widthPerFontPx = double(pic.width) / fontPx;
        return pic;
    }
    const double em = fontPx;
    QFont font(titledesign::familyFor(style.font));
    font.setPixelSize(fontPx);
    font.setBold(style.bold);
    font.setItalic(style.italic);
    // Unhinted: the shapes then scale evenly, so the view (rendered smaller)
    // and the export match.
    font.setHintingPreference(QFont::PreferNoHinting);
    if (tabularDigits)
        font.setFeature(QFont::Tag("tnum"), 1);
    const double letterPx = style.letterSpacing * em;
    if (letterPx != 0.0)
        font.setLetterSpacing(QFont::AbsoluteSpacing, letterPx);
    const QFontMetricsF fm(font);

    // Laid out as QPainter lays out text in a rectangle: lines on whole
    // pixels, each a QTextLine's height (times the line spacing) below the
    // last, each lined up by its advance -- less the spacing after its last
    // letter, so the letters themselves line up. Not clipped to that
    // rectangle, as QPainter would: an italic's overhang and the last line's
    // descenders reach past it.
    const QString text = layoutText(style.text);
    // Typed up to here: the text's end, or the end of its first `visible`
    // graphemes.
    const qsizetype shownTo = visible < 0 ? text.size() : graphemeEnd(text, visible);
    QTextLayout layout(text, font);
    layout.setCacheEnabled(true);
    std::vector<double> advance;
    // Typed so far: each line's first `shown` characters, `shownAdvance`
    // wide (all of a line: `advance`).
    std::vector<int> letterCount, shown;
    std::vector<double> shownAdvance;
    double textW = 0.0;
    double textH = 0.0;
    layout.beginLayout();
    for (double y = -fm.leading();;) {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;
        line.setLineWidth(0x01000000);
        y = std::ceil(y + fm.leading());
        line.setPosition(QPointF(0.0, y));
        textH = y + line.height();
        y += line.height() * style.lineSpacing;
        // A line's text ends with the separator to the next.
        const QString letters =
            text.mid(line.textStart(), line.textLength()).remove(QChar::LineSeparator);
        const double trailing = letters.isEmpty() ? 0.0 : letterPx;
        advance.push_back(std::max(0.0, line.horizontalAdvance() - trailing));
        textW = std::max(textW, advance.back());
        const int n =
            static_cast<int>(std::clamp<qsizetype>(shownTo - line.textStart(), 0, letters.size()));
        letterCount.push_back(static_cast<int>(letters.size()));
        shown.push_back(n);
        // Measured in the full line's shaping, as its glyphs are drawn.
        shownAdvance.push_back(n == letters.size() ? advance.back()
                               : n == 0 ? 0.0
                                        : std::max(0.0, line.cursorToX(line.textStart() + n) -
                                                            line.cursorToX(line.textStart()) -
                                                            letterPx));
    }
    layout.endLayout();

    // What reaches past the letters: their outline, and the shadow beyond it.
    const double outlinePx = style.outline.on ? style.outline.width * em : 0.0;
    const double shadowDx = style.shadow.on ? style.shadow.distance * em * M_SQRT1_2 : 0.0;
    const double shadowBlurPx = style.shadow.on ? style.shadow.blur * em : 0.0;
    const double beyondLetters = style.shadow.on ? outlinePx + shadowDx + shadowBlurPx : outlinePx;
    const double boxPadPx = style.box.on ? style.box.padding * em : 0.0;
    // Room for an italic's overhang and the antialiased edge, and for what
    // is drawn round the text. The same on both sides, so the text's middle
    // is the picture's.
    const auto pad = [&](double letterRoom) {
        return static_cast<int>(std::max(std::ceil(letterRoom + beyondLetters),
                                         boxPadPx > 0.0 ? std::ceil(boxPadPx) + 1.0 : 0.0));
    };
    const int padX = pad(fontPx * 0.25);
    const int padY = pad(fontPx * 0.1);
    const QRectF textRect(padX, padY, std::ceil(textW), std::ceil(textH));
    const int w = static_cast<int>(textRect.width()) + 2 * padX;
    const int h = static_cast<int>(textRect.height()) + 2 * padY;
    if (measure) {
        pic.width = w;
        pic.height = h;
        return pic;
    }

    // Where each line is drawn: its layout position moved by this. A line
    // being typed lines up by what is typed of it, so its typed part grows
    // from the edge (or the middle) the alignment names.
    auto lineOffset = [&](int i) {
        const double free = textRect.width() - shownAdvance[size_t(i)];
        const double x = style.align == title::Align::Left    ? 0.0
                         : style.align == title::Align::Right ? free
                                                              : free / 2.0;
        return QPointF(textRect.left() + x, textRect.top());
    };
    // A line's glyphs that are typed: those of its first characters, as the
    // whole line shapes them -- no reshaping as letters come.
    const auto whole = [&](int i) { return shown[size_t(i)] == letterCount[size_t(i)]; };
    const auto shownRuns = [&](int i) {
        const QTextLine line = layout.lineAt(i);
        return whole(i)                ? line.glyphRuns()
               : shown[size_t(i)] == 0 ? QList<QGlyphRun>()
                                       : line.glyphRuns(line.textStart(), shown[size_t(i)]);
    };
    // The outline's and the shadow's shapes. (Read on the overlay text
    // thread, as the letters are drawn: see OverlayText.h.)
    QPainterPath letters;
    if (outlinePx > 0.0 || style.shadow.on)
        for (int i = 0; i < layout.lineCount(); ++i)
            for (const QGlyphRun &run : shownRuns(i)) {
                const QRawFont raw = run.rawFont();
                const QList<quint32> glyphs = run.glyphIndexes();
                const QList<QPointF> at = run.positions();
                for (qsizetype g = 0; g < glyphs.size(); ++g)
                    letters.addPath(raw.pathForGlyph(glyphs[g]).translated(at[g] + lineOffset(i)));
            }
    letters.setFillRule(Qt::WindingFill);
    const QPen outlinePen(Qt::black, 2.0 * outlinePx, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);

    QImage img(w, h, QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        if (style.box.on) {
            const QRectF box = textRect.adjusted(-boxPadPx, -boxPadPx, boxPadPx, boxPadPx);
            const double radius = style.box.cornerRadius * std::min(box.width(), box.height());
            p.setPen(Qt::NoPen);
            p.setBrush(colorOf(style.box.rgb, style.box.opacity));
            p.drawRoundedRect(box, radius, radius);
        }
        if (style.shadow.on && style.shadow.opacity > 0.0f) {
            QImage alpha(w, h, QImage::Format_Alpha8);
            alpha.fill(0);
            {
                QPainter sp(&alpha);
                sp.setRenderHint(QPainter::Antialiasing);
                sp.translate(shadowDx, shadowDx);
                if (outlinePx > 0.0)
                    sp.strokePath(letters, outlinePen);
                sp.fillPath(letters, Qt::black);
            }
            blur(alpha, shadowBlurPx);
            QImage shadow(w, h, QImage::Format_RGBA8888_Premultiplied);
            const QColor c = colorOf(style.shadow.rgb);
            const double gain = std::clamp(style.shadow.opacity, 0.0f, 1.0f) / 255.0;
            for (int y = 0; y < h; ++y) {
                const uchar *a = alpha.constScanLine(y);
                uchar *o = shadow.scanLine(y);
                for (int x = 0; x < w; ++x) {
                    const double k = a[x] * gain; // premultiplied
                    o[4 * x + 0] = uchar(std::lround(c.red() * k));
                    o[4 * x + 1] = uchar(std::lround(c.green() * k));
                    o[4 * x + 2] = uchar(std::lround(c.blue() * k));
                    o[4 * x + 3] = uchar(std::lround(255.0 * k));
                }
            }
            p.drawImage(0, 0, shadow);
        }
        if (outlinePx > 0.0) {
            QPen pen = outlinePen;
            pen.setColor(colorOf(style.outline.rgb));
            p.strokePath(letters, pen);
        }
        p.setPen(colorOf(style.rgb));
        for (int i = 0; i < layout.lineCount(); ++i)
            overlaytext::fillGlyphRuns(p, shownRuns(i), lineOffset(i));
    }
    auto rgba = std::make_shared<std::vector<uint8_t>>(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y)
        std::memcpy(rgba->data() + size_t(y) * w * 4, img.constScanLine(y), size_t(w) * 4);
    pic.rgba = std::move(rgba);
    pic.width = w;
    pic.height = h;
    pic.widthPerFontPx = double(w) / fontPx;
    // The point the look's centreX names: the text's (or its box's) edge.
    switch (style.align) {
    case title::Align::Left:
        pic.anchorX = (textRect.left() - boxPadPx) / w;
        break;
    case title::Align::Right:
        pic.anchorX = (textRect.right() + boxPadPx) / w;
        break;
    case title::Align::Centre:
        pic.anchorX = 0.5;
        break;
    }
    return pic;
}

// The point of `path` (ems) deepest inside a stroke, the nearer the middle the
// better, and how far it is from the stroke's edge.
struct Focus {
    QPointF at;
    double reach = 0.05;
};
Focus deepest(const QPainterPath &path)
{
    constexpr double kPxPerEm = 40.0;
    const QRectF box = path.boundingRect();
    const int w = int(std::ceil(box.width() * kPxPerEm)) + 2;
    const int h = int(std::ceil(box.height() * kPxPerEm)) + 2;
    QImage ink(w, h, QImage::Format_Alpha8);
    ink.fill(0);
    {
        QPainter p(&ink);
        p.translate(1.0, 1.0);
        p.scale(kPxPerEm, kPxPerEm);
        p.translate(-box.topLeft());
        p.fillPath(path, Qt::black);
    }
    // Steps to the nearest pixel outside, by a pass each way.
    std::vector<float> d(size_t(w) * h, 0.0f);
    const auto at = [&](int x, int y) -> float & { return d[size_t(y) * w + x]; };
    constexpr float kSlant = 1.4142f;
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x)
            if (ink.constScanLine(y)[x] > 127)
                at(x, y) = std::min({at(x - 1, y) + 1.0f, at(x, y - 1) + 1.0f,
                                     at(x - 1, y - 1) + kSlant, at(x + 1, y - 1) + kSlant});
    Focus best;
    double score = 0.0;
    for (int y = h - 2; y > 0; --y)
        for (int x = w - 2; x > 0; --x) {
            float &v = at(x, y);
            v = std::min({v, at(x + 1, y) + 1.0f, at(x, y + 1) + 1.0f, at(x + 1, y + 1) + kSlant,
                          at(x - 1, y + 1) + kSlant});
            const double off = std::hypot(double(x) / w - 0.5, double(y) / h - 0.5);
            if (v * (1.0 - 0.4 * off) > score) {
                score = v * (1.0 - 0.4 * off);
                best = {box.topLeft() + QPointF(x - 0.5, y - 0.5) / kPxPerEm,
                        std::max(0.02, (v - 1.0) / kPxPerEm)};
            }
        }
    return best;
}

// Cuts a moving cover's letters out of `img`, `t` (0..1) of the way through.
void cutMoving(QImage &img, const title::Style &style, double t)
{
    using Move = title::Cover::Move;
    const title::Cover &cover = style.cover;
    const double w = img.width(), h = img.height();
    const auto part = [](double x, double a, double b) {
        return std::clamp((x - a) / (b - a), 0.0, 1.0);
    };
    const double px = cover.textSize * h;
    const QPointF middle(cover.centerX * w, cover.centerY * h);
    const QPainterPath path =
        titledesign::letters(style, cover.move == Move::Wall || cover.move == Move::Stack);
    if (path.isEmpty())
        return;
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
    if (cover.move == Move::Wall) {
        const QRectF box = path.boundingRect();
        const double row = 1.14 * box.height(), each = box.width() + 0.45;
        const int rows = int(std::ceil(h / (row * px))) | 1; // one in the middle
        const double across = w / px;
        p.translate(middle);
        p.scale(px, px);
        for (int i = 0; i < rows; ++i) {
            // By turns to the left and the right, slowing down.
            const double run = (i % 2 ? 1.0 : -1.0) * (1.0 - std::pow(1.0 - t, 2.0)) * 1.6;
            const double first = std::fmod(run + 0.37 * i * each, each) - each;
            const double y = (i - rows / 2) * row;
            for (double x = first - std::ceil(across / 2.0 / each) * each; x < across / 2.0;
                 x += each)
                p.fillPath(path.translated(x - box.left(), y - box.center().y()), Qt::black);
        }
        return;
    }
    if (cover.move == Move::Stack) {
        const QRectF box = path.boundingRect();
        constexpr double kGap = 0.1;
        const double row = box.height() + kGap;
        const int rows = std::max(1, int((0.97 * h / px + kGap) / row));
        p.translate(w / 2.0, h / 2.0);
        p.scale(px, px);
        for (int i = 0; i < rows; ++i) {
            // In from the sides by turns, the middle one there from the start.
            const double late = 0.04 * std::abs(i - (rows - 1) / 2);
            const double left = std::pow(1.0 - part(t, late, late + 0.22), 3.0);
            const double x = i == (rows - 1) / 2 ? 0.0 : (i % 2 ? 1.0 : -1.0) * left * w / px;
            p.fillPath(path.translated(x - box.center().x(),
                                       (i - (rows - 1) / 2.0) * row - box.center().y()),
                       Qt::black);
        }
        return;
    }
    if (cover.move == Move::Through) {
        const Focus f = deepest(path);
        // Slowly closer, then faster and faster, until the letter is wider
        // than the frame.
        const double go = part(t, 0.3, 1.0);
        const double far = 1.15 * std::hypot(w, h) / 2.0 / (f.reach * px);
        const double k = (1.0 + 0.08 * t) * std::pow(std::max(1.0, far), go * go);
        const double to = go * go * (3.0 - 2.0 * go);
        const QPointF from = middle + f.at * px;
        p.translate(from + (QPointF(w / 2.0, h / 2.0) - from) * to);
        p.scale(k * px, k * px);
        p.translate(-f.at);
        p.fillPath(path, Qt::black);
        return;
    }
    p.translate(middle);
    p.scale(px, px);
    p.fillPath(path, Qt::black);
    p.end();
    double apart = cover.move == Move::Split ? part(t, 0.5, 1.0) : 1.0 - part(t, 0.0, 0.3);
    apart = cover.move == Move::Split ? apart * apart * apart : apart * apart;
    if (apart <= 0.0)
        return;
    // Torn a little aslant.
    const double slant = 0.05 * w;
    const double shift = apart * (std::max(middle.y(), h - middle.y()) + slant + 2.0);
    const QImage whole = img;
    img.fill(Qt::transparent);
    QPainter q(&img);
    q.setRenderHint(QPainter::Antialiasing);
    for (int side : {-1, 1}) {
        const double edge = side < 0 ? 0.0 : h;
        QPainterPath half;
        half.addPolygon(
            QPolygonF({QPointF(0.0, edge), QPointF(w, edge), QPointF(w, middle.y() - slant),
                       QPointF(0.0, middle.y() + slant), QPointF(0.0, edge)}));
        q.save();
        q.translate(0.0, std::round(side * shift));
        q.setClipPath(half);
        q.drawImage(0, 0, whole);
        q.restore();
    }
}

int coverWidth(int heightPx, double aspect)
{
    return std::max(1, static_cast<int>(std::lround(heightPx * aspect)));
}

// A cover: the frame in its colour, the text or the window left open.
Picture drawCover(const title::Style &style, int heightPx, int step, bool tabularDigits,
                  double aspect)
{
    using Kind = title::Cover::Kind;
    const title::Cover &cover = style.cover;
    Picture pic;
    if (heightPx <= 0 || !(aspect > 0.0))
        return pic;
    const int h = heightPx;
    const int w = coverWidth(h, aspect);
    QImage img(w, h, QImage::Format_RGBA8888_Premultiplied);
    if (cover.scenery())
        img = scenery::draw(cover, w, h, std::max(0, step) * kSceneryStepMs / 1000.0);
    else
        img.fill(colorOf(cover.rgb));
    if (cover.scenery()) {
        // (Its text is only its name.)
    } else if (cover.kind == Kind::Letters && cover.moves()) {
        // (One that isn't asked for a moment: at its start.)
        if (!style.text.trimmed().isEmpty())
            cutMoving(img, style, double(std::max(0, step)) / kWindowSteps);
    } else {
        QPainter p(&img);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        if (cover.kind == Kind::Window) {
            const auto r = cover.windowAt(double(std::max(0, step)) / kWindowSteps);
            p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
            p.fillRect(QRectF(r.x * w, r.y * h, r.w * w, r.h * h), Qt::black);
        } else if (!style.text.trimmed().isEmpty()) {
            const int px = std::max(1, static_cast<int>(std::lround(cover.textSize * h)));
            const Picture text = draw(style, px, -1, tabularDigits);
            if (!text.empty()) {
                if (cover.kind == Kind::Letters)
                    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                const QImage letters(text.rgba->data(), text.width, text.height, text.width * 4,
                                     QImage::Format_RGBA8888_Premultiplied);
                p.drawImage(QPointF(cover.centerX * w - text.anchorX * text.width,
                                    cover.centerY * h - text.height / 2.0),
                            letters);
            }
        }
    }
    auto rgba = std::make_shared<std::vector<uint8_t>>(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y)
        std::memcpy(rgba->data() + size_t(y) * w * 4, img.constScanLine(y), size_t(w) * 4);
    pic.rgba = std::move(rgba);
    pic.width = w;
    pic.height = h;
    pic.widthPerFontPx = double(w) / h;
    return pic;
}

} // namespace

int graphemeCount(const QString &text)
{
    const QString t = layoutText(text);
    QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, t);
    int n = 0;
    while (f.toNextBoundary() >= 0)
        ++n;
    return n;
}

int visibleAt(int count, const inset::Motion &motion, int64_t localMs, int64_t spanMs)
{
    const inset::MotionPhase phase = inset::motionPhase(motion, localMs, spanMs);
    if (!phase.part || phase.part->kind != inset::Motion::Kind::Type)
        return -1;
    // (Less a hair, so a q * count that should be whole isn't rounded up.)
    const int k = static_cast<int>(std::ceil(phase.q * count - 1e-9));
    return k >= count ? -1 : std::max(0, k);
}

int stateAt(const title::Style &style, const inset::Motion &motion, int64_t localMs, int64_t spanMs)
{
    if (style.design == title::Design::None || style.cover.on())
        return visibleAt(graphemeCount(style.text), motion, localMs, spanMs);
    constexpr int64_t kStepMs = 16;
    const inset::MotionPhase phase =
        inset::motionPhase(motion, localMs / kStepMs * kStepMs, spanMs);
    if (!phase.part || phase.part->kind != inset::Motion::Kind::Type || phase.q >= 1.0)
        return -1;
    return static_cast<int>(std::lround(phase.q * kWindowSteps));
}

namespace {
// Typed letters past the text's end are all of it; a design's steps aren't
// letters.
int shownState(const title::Style &style, int visible)
{
    const bool all = style.design == title::Design::None ? visible >= graphemeCount(style.text)
                                                         : visible >= kWindowSteps;
    return visible >= 0 && all ? -1 : visible;
}
} // namespace

Picture cached(const title::Style &style, int fontPx, int visible, bool tabularDigits,
               double aspect)
{
    if (style.cover.on())
        return cache().find({style, fontPx, visible, tabularDigits, aspect});
    visible = shownState(style, visible);
    return cache().find({style, fontPx, visible, tabularDigits});
}

Picture render(const title::Style &style, int fontPx, int visible, bool tabularDigits,
               double aspect)
{
    if (style.cover.on()) {
        if (Picture hit = cached(style, fontPx, visible, tabularDigits, aspect); !hit.empty())
            return hit;
        Picture pic = overlaytext::onTextThread(
            [&] { return drawCover(style, fontPx, visible, tabularDigits, aspect); });
        return cache().insert({style, fontPx, visible, tabularDigits, aspect}, std::move(pic));
    }
    visible = shownState(style, visible);
    if (Picture hit = cached(style, fontPx, visible, tabularDigits); !hit.empty())
        return hit;
    Picture pic =
        overlaytext::onTextThread([&] { return draw(style, fontPx, visible, tabularDigits); });
    return cache().insert({style, fontPx, visible, tabularDigits}, std::move(pic));
}

QSize sizeOf(const title::Style &style, int fontPx, bool tabularDigits, double aspect)
{
    if (style.cover.on())
        return fontPx > 0 && aspect > 0.0 ? QSize(coverWidth(fontPx, aspect), fontPx) : QSize();
    const CacheKey key{style, fontPx, -1, tabularDigits};
    Picture pic = sizes().find(key);
    if (pic.width <= 0) {
        pic =
            overlaytext::onTextThread([&] { return draw(style, fontPx, -1, tabularDigits, true); });
        pic.rgba.reset(); // (a design is drawn to be measured)
        sizes().insert(key, pic);
    }
    return pic.width > 0 ? QSize(pic.width, pic.height) : QSize();
}

int fontPxFor(float maxSize, int outH, int capPx)
{
    return std::clamp(static_cast<int>(std::lround(double(maxSize) * outH)), 8, std::max(8, capPx));
}

} // namespace titlerender
