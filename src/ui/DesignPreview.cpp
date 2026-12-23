#include "DesignPreview.h"

#include "TitleDesign.h"
#include "TitlePresets.h"
#include "TitleRender.h"

#include "../core/Montage.h"

#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace {
constexpr int kFrameMs = 33;
constexpr int64_t kSpanMs = 2400; // on, at rest, off
constexpr int64_t kGapMs = 250;   // the road alone, before it starts over

void paintRoad(QPainter &p, const QRectF &r)
{
    const double horizon = r.top() + r.height() * 0.45;
    QLinearGradient sky(0, r.top(), 0, horizon);
    sky.setColorAt(0, QColor(0x3f, 0x6f, 0xa8));
    sky.setColorAt(1, QColor(0xf2, 0xc3, 0x9a));
    p.fillRect(QRectF(r.left(), r.top(), r.width(), horizon - r.top()), sky);
    p.fillRect(QRectF(r.left(), horizon, r.width(), r.bottom() - horizon),
               QColor(0x3d, 0x4c, 0x38));
    const double mid = r.center().x();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x35, 0x37, 0x3d));
    p.drawPolygon(QPolygonF({QPointF(mid - r.width() * 0.02, horizon),
                             QPointF(mid + r.width() * 0.02, horizon),
                             QPointF(mid + r.width() * 0.34, r.bottom()),
                             QPointF(mid - r.width() * 0.34, r.bottom())}));
}
} // namespace

DesignPreview::DesignPreview(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("montageDesignPreview"));
    setAccessibleName(tr("Preview of the title's design"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_timer.setInterval(kFrameMs);
    connect(&m_timer, &QTimer::timeout, this, qOverload<>(&QWidget::update));
}

QSize DesignPreview::sizeHint() const { return {320, 120}; }

void DesignPreview::setTitle(const QString &design, const QString &text)
{
    if (m_design == design && m_text == text)
        return;
    m_design = design;
    m_text = text;
    m_clock.restart();
    update();
}

void DesignPreview::showEvent(QShowEvent *)
{
    m_clock.restart();
    m_timer.start();
}
void DesignPreview::hideEvent(QHideEvent *) { m_timer.stop(); }

void DesignPreview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath frame;
    frame.addRoundedRect(rect(), 6, 6);
    p.setClipPath(frame);
    paintRoad(p, rect());
    const int64_t at = m_clock.isValid() ? m_clock.elapsed() % (kSpanMs + kGapMs) : 0;
    if (at >= kSpanMs || m_text.trimmed().isEmpty())
        return;
    const montage::Cutout *cut = montage::findCutout(m_design);
    const titlepresets::Preset *preset = titlepresets::find(QStringLiteral("design-") + m_design);
    if (!preset)
        preset = titlepresets::find(QStringLiteral("heading-pop"));
    title::Style style = titlepresets::styleFor(*preset);
    style.text = m_text;
    const qreal dpr = devicePixelRatioF();
    const double w = width() * dpr, h = height() * dpr;
    const auto draw = [&](const titlerender::Picture &pic, double scale) {
        const QImage img(pic.rgba->data(), pic.width, pic.height, pic.width * 4,
                         QImage::Format_RGBA8888_Premultiplied);
        const double pw = pic.width * scale / dpr, ph = pic.height * scale / dpr;
        p.drawImage(QRectF((width() - pw) / 2.0, (height() - ph) / 2.0, pw, ph), img);
    };
    if (cut) {
        // A word at a time, as the video shows them.
        using Move = title::Cover::Move;
        const QStringList words = m_text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const int n = int(words.size());
        const int word = int(at * n / kSpanMs);
        titledesign::registerFonts();
        style.font = cut->font;
        style.bold = false;
        style.shadow.on = style.outline.on = false;
        style.cover.kind = title::Cover::Kind::Letters;
        style.cover.rgb = cut->grounds[word % cut->grounds.size()];
        style.text = words[word];
        double t = double(at * n % kSpanMs) / kSpanMs;
        if (cut->move == Move::Split || cut->move == Move::Wall) {
            style.text = m_text;
            t = double(at) / kSpanMs;
        }
        if (cut->move != Move::Through || word + 1 == n)
            style.cover.move = cut->move;
        if (style.cover.move == Move::Wall) {
            style.cover.textSize = 0.3f;
        } else {
            const QRectF box = titledesign::letters(style, cut->move == Move::Stack).boundingRect();
            if (!box.isEmpty())
                style.cover.textSize =
                    float(std::min({0.86 * w / h / box.width(), 0.8 / box.height(), 1.0}));
        }
        const int step = style.cover.moves() ? int(t * titlerender::kWindowSteps) : -1;
        const titlerender::Picture pic = titlerender::render(style, int(h), step, false, w / h);
        if (!pic.empty())
            draw(pic, 1.0);
        return;
    }
    const titlerender::Picture whole = titlerender::render(style, 60);
    if (whole.empty())
        return;
    const double px =
        std::min(0.94 * w, 0.94 * h * whole.width / whole.height) / whole.widthPerFontPx;
    const titlerender::Picture pic = titlerender::render(
        style, std::max(4, int(px)), titlerender::stateAt(style, preset->motion, at, kSpanMs));
    if (pic.empty())
        return;
    // A plain title's pop.
    inset::Look rest;
    rest.width = 1.0f;
    const double grown = inset::moved(rest, preset->motion, at, kSpanMs, 1.0, 1.0).width;
    if (grown > 0.01)
        draw(pic, grown);
}
