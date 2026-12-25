#include "ClipPartsDialog.h"

#include "DurationText.h"
#include "SongPreview.h" // asTime
#include "Theme.h"
#include "../export/FlatVideoReader.h"
#include "../export/ReframeRenderer.h"

#include <NativeStitchSource.h>
#include <VulkanHwDevice.h>

#include <QButtonGroup>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <numbers>
#include <thread>
#include <vector>

using Part = montage::Source::Part;

namespace {

enum Column {
    StartColumn,
    EndColumn,
    LengthColumn,
    WholeColumn,
    ViewColumn
};
enum Role {
    FromRole = Qt::UserRole, // qint64 ms
    ToRole,
    LooksRole, // QVariantList: each look's moment and place
};

Part partOf(const QTreeWidgetItem *row)
{
    Part part{row->data(StartColumn, FromRole).toLongLong(),
              row->data(StartColumn, ToRole).toLongLong(),
              row->checkState(WholeColumn) == Qt::Checked,
              {}};
    const QVariantList looks = row->data(StartColumn, LooksRole).toList();
    for (qsizetype i = 0; i + 2 < looks.size(); i += 3)
        part.looks.push_back(
            {looks[i].toLongLong(), looks[i + 1].toDouble(), looks[i + 2].toDouble()});
    return part;
}

} // namespace

// The picture, as large as fits; dragging it turns the view.
class ClipPartsView : public QWidget {
public:
    explicit ClipPartsView(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumSize(640, 360);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    void show(const QImage &picture, const QString &text)
    {
        m_picture = picture;
        m_text = text;
        update();
    }
    std::function<void(QPointF)> dragged; // by this, of the widget's height
    std::function<void()> resized;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Qt::black);
        if (!m_picture.isNull()) {
            const QSize size = m_picture.size().scaled(this->size(), Qt::KeepAspectRatio);
            QRect at(QPoint(0, 0), size);
            at.moveCenter(rect().center());
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(at, m_picture);
        } else {
            p.setPen(Qt::white);
            p.drawText(rect(), Qt::AlignCenter, m_text);
        }
    }
    void mousePressEvent(QMouseEvent *event) override { m_last = event->position(); }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons() & Qt::LeftButton && dragged)
            dragged((event->position() - m_last) / std::max(1, height()));
        m_last = event->position();
    }
    void resizeEvent(QResizeEvent *) override
    {
        if (resized)
            resized();
    }

private:
    QImage m_picture;
    QString m_text;
    QPointF m_last;
};

// The whole clip as a bar: the parts on it, the one being marked, and where
// the picture is. It goes where it is clicked.
class ClipPartsBar : public QWidget {
public:
    ClipPartsBar(qint64 durationMs, QWidget *parent)
        : QWidget(parent)
        , m_durationMs(std::max<qint64>(1, durationMs))
    {
        setMinimumHeight(34);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
    }
    void show(const QList<Part> &parts, int current, qint64 startMs, qint64 atMs)
    {
        m_parts = parts;
        m_current = current;
        m_startMs = startMs;
        m_atMs = atMs;
        update();
    }
    std::function<void(qint64)> clicked;

protected:
    void paintEvent(QPaintEvent *) override
    {
        const theme::Colors &tc = theme::colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF bar(0.0, 6.0, width(), height() - 12.0);
        p.setPen(Qt::NoPen);
        p.setBrush(tc.button);
        p.drawRoundedRect(bar, 4.0, 4.0);
        const auto block = [&](qint64 from, qint64 to, QColor color, double opacity) {
            color.setAlphaF(float(opacity));
            p.setBrush(color);
            p.drawRoundedRect(
                QRectF(x(from), bar.top(), std::max(3.0, x(to) - x(from)), bar.height()), 3.0, 3.0);
        };
        for (int i = 0; i < m_parts.size(); ++i)
            block(m_parts[i].fromMs, m_parts[i].toMs, tc.accent, i == m_current ? 0.95 : 0.55);
        if (m_startMs >= 0)
            block(std::min(m_startMs, m_atMs), std::max(m_startMs, m_atMs), tc.text, 0.3);
        p.setBrush(tc.text);
        p.drawRect(QRectF(x(m_atMs) - 1.0, 0.0, 2.0, height()));
    }
    void mousePressEvent(QMouseEvent *event) override { go(event); }
    void mouseMoveEvent(QMouseEvent *event) override { go(event); }

private:
    double x(qint64 ms) const { return double(ms) / double(m_durationMs) * width(); }
    void go(QMouseEvent *event)
    {
        if (event->buttons() & Qt::LeftButton && clicked)
            clicked(
                std::llround(std::clamp(event->position().x() / std::max(1, width()), 0.0, 1.0) *
                             double(m_durationMs)));
    }

    const qint64 m_durationMs;
    QList<Part> m_parts;
    int m_current = -1;
    qint64 m_startMs = -1;
    qint64 m_atMs = 0;
};

// The thread that reads the clip, and what it is asked for.
struct ClipPartsDialog::Shared {
    using Clock = std::chrono::steady_clock;

    std::mutex mx;
    std::condition_variable cv;
    bool stop = false;
    uint64_t asked = 1; // a new one for anything below that changes
    qint64 atMs = 0;
    bool playing = false;
    double speed = 1.0;
    Clock::time_point since; // `atMs` was right, playing
    double yaw = 0.0, pitch = 0.0;
    QSize size{640, 360};
    // The last picture, for the dialog to take.
    bool waiting = false;
    QImage picture;
    qint64 pictureMs = 0;
    uint64_t pictureFor = 0; // what was `asked`

    qint64 durationMs = 0;
    bool sphere = false;
    std::function<void()> notify; // that there is one
    std::thread reader;

    ~Shared()
    {
        {
            const std::lock_guard lock(mx);
            stop = true;
        }
        cv.notify_all();
        if (reader.joinable())
            reader.join();
    }

    void read(const Open &open)
    {
        const Frames frames = open ? open() : Frames();
        QImage whole;
        qint64 wholeMs = -1;
        uint64_t done = 0;
        std::unique_lock lock(mx);
        while (!stop) {
            if (!playing || wholeMs >= durationMs)
                cv.wait(lock, [&] { return stop || asked != done; });
            else // no faster than a screen shows them
                cv.wait_for(lock, std::chrono::milliseconds(12), [&] { return stop; });
            if (stop)
                break;
            done = asked;
            const qint64 ms = now();
            const double toYaw = yaw, toPitch = pitch;
            const QSize to = size;
            lock.unlock();
            if (ms != wholeMs) {
                whole = frames ? frames(ms) : QImage();
                wholeMs = ms;
            }
            const QImage made = sphere && !whole.isNull() ? view(whole, toYaw, toPitch, to) : whole;
            lock.lock();
            picture = made;
            pictureMs = ms;
            pictureFor = done;
            if (!waiting && !stop) {
                waiting = true;
                notify();
            }
        }
    }

    qint64 now() const
    {
        if (!playing)
            return atMs;
        const double gone = std::chrono::duration<double, std::milli>(Clock::now() - since).count();
        return std::min(durationMs, atMs + std::llround(gone * speed));
    }

    static QImage view(const QImage &whole, double yaw, double pitch, const QSize &size)
    {
        exportpipe::ReframeView v;
        const double aspect = double(size.width()) / size.height();
        v.aspect = float(aspect);
        v.pose.fov = view::fovFor(std::numbers::pi / 2.0, 0.0, aspect);
        v.pose.distortion = 0.0f;
        v.pose.yaw = float(yaw);
        v.pose.pitch = float(pitch);
        QImage out(size, QImage::Format_RGBA8888);
        exportpipe::RenderRectilinear(whole.constBits(), whole.width(), whole.height(), out.bits(),
                                      size.width(), size.height(), v);
        return out;
    }
};

qint64 ClipParts::lengthMs() const
{
    qint64 out = 0;
    for (const Part &p : parts)
        out += p.toMs - p.fromMs;
    return out;
}

ClipPartsDialog::Open ClipPartsDialog::reader(const MediaItem &clip)
{
    if (clip.kind == MediaItem::Kind::Video)
        return [path = clip.path]() -> Frames {
            const auto reader = std::make_shared<exportpipe::FlatVideoReader>();
            std::string error;
            if (!reader->open(path.toStdString(), error))
                return {};
            const auto &info = reader->info();
            const double scale = std::min(1.0, 540.0 / std::max(1, info.height));
            reader->setOutputSize(std::max(2, int(info.width * scale)) & ~1,
                                  std::max(2, int(info.height * scale)) & ~1);
            return [reader](qint64 ms) {
                const exportpipe::VideoFrame *f = reader->frameAtUs(ms * 1000);
                return f && !f->rgba.empty() ? QImage(f->rgba.data(), f->width, f->height,
                                                      f->width * 4, QImage::Format_RGBA8888)
                                                   .copy()
                                             : QImage();
            };
        };
    return [path = clip.path]() -> Frames {
        stitch::PreviewStitchConfig config;
        config.width = 1440;
        config.height = 720;
        config.proxy = true;
        config.seamFlow = false;
        const auto source = std::make_shared<stitch::NativeStitchSource>();
        if (!source->Open(path.toStdString(), config))
            return {};
        return [source](qint64 ms) {
            const core::GpuJobScope gpuJob;
            const stitch::Frame f = source->GetFrame(ms);
            return f.rgba.empty() ? QImage()
                                  : QImage(f.rgba.data(), f.width, f.height, f.width * 4,
                                           QImage::Format_RGBA8888)
                                        .copy();
        };
    };
}

qint64 ClipPartsDialog::timeOf(const QString &text)
{
    static const QRegularExpression time(
        QStringLiteral(R"(^(?:(?:(\d{1,2}):)?(\d{1,3}):)?(\d{1,5}(?:[.,]\d+)?)$)"));
    const QRegularExpressionMatch m = time.match(text.trimmed());
    if (!m.hasMatch())
        return -1;
    const double seconds = m.captured(3).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
    if (m.hasCaptured(2) && !m.captured(2).isEmpty() && seconds >= 60.0)
        return -1;
    return std::llround((m.captured(1).toInt() * 3600 + m.captured(2).toInt() * 60 + seconds) *
                        1000.0);
}

ClipPartsDialog::ClipPartsDialog(const MediaItem &clip, const ClipParts &parts, Open open,
                                 QWidget *parent)
    : QDialog(parent)
    , m_durationMs(clip.durationMs)
    , m_sphere(clip.kind == MediaItem::Kind::Clip360)
    , m_shared(std::make_unique<Shared>())
{
    setObjectName(QStringLiteral("clipPartsDialog"));
    setWindowTitle(tr("Choose parts of %1").arg(QFileInfo(clip.path).fileName()));

    m_auto = new QRadioButton(tr("&Automatic: the style picks the best moments"), this);
    m_auto->setObjectName(QStringLiteral("clipPartsAuto"));
    m_manual = new QRadioButton(tr("&Manual: only the parts I mark"), this);
    m_manual->setObjectName(QStringLiteral("clipPartsManual"));
    auto *mode = new QButtonGroup(this);
    mode->addButton(m_auto);
    mode->addButton(m_manual);
    (parts.manual ? m_manual : m_auto)->setChecked(true);
    connect(m_manual, &QRadioButton::toggled, this, &ClipPartsDialog::refresh);

    m_view = new ClipPartsView(this);
    m_view->setObjectName(QStringLiteral("clipPartsView"));
    m_view->show({}, tr("Reading…"));
    m_bar = new ClipPartsBar(m_durationMs, this);
    m_bar->setObjectName(QStringLiteral("clipPartsBar"));
    m_bar->clicked = [this](qint64 ms) { goTo(ms); };

    const auto button = [this](const QString &text, const char *name, const QString &toolTip) {
        auto *b = new QPushButton(text, this);
        b->setObjectName(QString::fromLatin1(name));
        b->setAutoDefault(false);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(toolTip);
        return b;
    };
    m_play = button({}, "clipPartsPlay", tr("Play or stop (Space)"));
    auto *back = button(tr("−5 s"), "clipPartsBack", tr("Five seconds back (Left; Shift: one)"));
    auto *on = button(tr("+5 s"), "clipPartsOn", tr("Five seconds on (Right; Shift: one)"));
    m_speed = new QComboBox(this);
    m_speed->setObjectName(QStringLiteral("clipPartsSpeed"));
    m_speed->setFocusPolicy(Qt::NoFocus);
    m_speed->setToolTip(tr("How fast it plays here; the video isn't changed"));
    for (int x : {1, 2, 4, 8})
        m_speed->addItem(QStringLiteral("%1×").arg(x), x);
    m_time = new QLabel(this);
    m_start = button(tr("Start here (I)"), "clipPartsStart", tr("A part starts at this moment"));
    m_end = button(tr("End here (O)"), "clipPartsEnd", tr("... and ends at this one"));
    m_remove = button(tr("Remove part"), "clipPartsRemove", tr("Takes the part selected away"));
    connect(m_play, &QPushButton::clicked, this, [this] { play(!m_playing); });
    connect(back, &QPushButton::clicked, this, [this] { goTo(m_atMs - 5000); });
    connect(on, &QPushButton::clicked, this, [this] { goTo(m_atMs + 5000); });
    connect(m_speed, &QComboBox::currentIndexChanged, this, [this] {
        if (m_playing)
            play(true);
    });
    connect(m_start, &QPushButton::clicked, this, &ClipPartsDialog::markStart);
    connect(m_end, &QPushButton::clicked, this, &ClipPartsDialog::markEnd);
    connect(m_remove, &QPushButton::clicked, this, &ClipPartsDialog::removePart);

    m_list = new QTreeWidget(this);
    m_list->setObjectName(QStringLiteral("clipPartsList"));
    m_list->setRootIsDecorated(false);
    m_list->setColumnCount(5);
    m_list->setHeaderLabels({tr("Start"), tr("End"), tr("Length"), tr("Use whole"), tr("My view")});
    m_list->setColumnHidden(ViewColumn, !m_sphere);
    m_list->headerItem()->setToolTip(
        ViewColumn, tr("Looks where you had turned the picture to as you marked its start and its "
                       "end; otherwise where the style looks. Tick it to use the view above."));
    m_list->headerItem()->setToolTip(
        WholeColumn, tr("In one piece from its start to its end; otherwise the style takes "
                        "one or more shots from it"));
    m_list->header()->setSectionResizeMode(QHeaderView::Stretch);
    m_list->setMinimumHeight(120);
    m_list->setMaximumHeight(180);
    m_list->setToolTip(tr("Double-click a start or an end to type it, like 2:05.5"));
    connect(m_list, &QTreeWidget::itemChanged, this, &ClipPartsDialog::edited);
    connect(m_list, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *row) {
        if (row) {
            const Part part = partOf(row);
            if (!part.looks.isEmpty())
                lookAt(part.looks.first());
            goTo(part.fromMs);
        }
        refresh();
    });
    connect(m_list, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *row, int column) {
        if (column >= WholeColumn)
            return;
        const Part part = partOf(row);
        if (!part.looks.isEmpty())
            lookAt(column == EndColumn ? part.looks.last() : part.looks.first());
        goTo(column == EndColumn ? part.toMs : part.fromMs);
    });
    // (Only the times can be typed.)
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(m_list, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem *row, int column) {
                if (column == StartColumn || column == EndColumn)
                    m_list->editItem(row, column);
            });

    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("dialogHint"));
    m_summary->setWordWrap(true);
    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Whatever has the focus: the eyes are on the picture.
    const auto key = [this](const QKeySequence &keys, const std::function<void()> &does) {
        connect(new QShortcut(keys, this), &QShortcut::activated, this, does);
    };
    key(Qt::Key_Space, [this] { play(!m_playing); });
    key(Qt::Key_I, [this] { markStart(); });
    key(Qt::Key_O, [this] {
        if (m_end->isEnabled())
            markEnd();
    });
    key(Qt::Key_Left, [this] { goTo(m_atMs - 5000); });
    key(Qt::Key_Right, [this] { goTo(m_atMs + 5000); });
    key(Qt::SHIFT | Qt::Key_Left, [this] { goTo(m_atMs - 1000); });
    key(Qt::SHIFT | Qt::Key_Right, [this] { goTo(m_atMs + 1000); });
    key(Qt::Key_Delete, [this] { removePart(); });

    auto *modes = new QHBoxLayout;
    modes->setSpacing(20);
    modes->addWidget(m_auto);
    modes->addWidget(m_manual);
    modes->addStretch(1);
    auto *row = new QHBoxLayout;
    row->addWidget(m_play);
    row->addWidget(back);
    row->addWidget(on);
    row->addWidget(m_speed);
    row->addWidget(m_time);
    row->addStretch(1);
    row->addWidget(m_start);
    row->addWidget(m_end);
    auto *foot = new QHBoxLayout;
    foot->addWidget(m_summary, 1);
    foot->addWidget(m_remove, 0, Qt::AlignTop);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(10);
    layout->addLayout(modes);
    layout->addWidget(m_view, 1);
    layout->addWidget(m_bar);
    layout->addLayout(row);
    layout->addWidget(m_list);
    layout->addLayout(foot);
    layout->addWidget(m_buttons);

    for (const Part &p : parts.parts) {
        const QSignalBlocker quiet(m_list);
        showRow(new QTreeWidgetItem(m_list), p);
    }

    Shared *s = m_shared.get();
    s->durationMs = m_durationMs;
    s->sphere = m_sphere;
    s->notify = [this] {
        QMetaObject::invokeMethod(this, &ClipPartsDialog::showPicture, Qt::QueuedConnection);
    };
    if (s->sphere)
        m_view->dragged = [this, s](QPointF by) {
            m_turned = true;
            const std::lock_guard lock(s->mx);
            // The view opens 90 degrees.
            s->yaw =
                std::remainder(s->yaw + by.x() * std::numbers::pi / 2.0, 2.0 * std::numbers::pi);
            s->pitch = std::clamp(s->pitch + by.y() * std::numbers::pi / 2.0, -1.5, 1.5);
            ++s->asked;
            s->cv.notify_all();
        };
    m_view->resized = [this, s] {
        const std::lock_guard lock(s->mx);
        // As large as it is seen, within reason.
        const int width = std::clamp(m_view->width(), 320, 960) & ~3;
        s->size = {width,
                   std::clamp(width * m_view->height() / std::max(1, m_view->width()), 180, 960) &
                       ~1};
        ++s->asked;
        s->cv.notify_all();
    };
    s->reader = std::thread([s, open = std::move(open)] { s->read(open); });
    resize(900, 800);
    refresh();
}

ClipPartsDialog::~ClipPartsDialog()
{
    m_view->resized = {};
    m_shared.reset(); // stops the thread, which calls back here
}

ClipParts ClipPartsDialog::parts() const
{
    ClipParts out;
    for (int i = 0; i < m_list->topLevelItemCount(); ++i)
        out.parts.push_back(partOf(m_list->topLevelItem(i)));
    out.manual = m_manual->isChecked() && !out.parts.isEmpty();
    return out;
}

void ClipPartsDialog::goTo(qint64 ms)
{
    m_atMs = std::clamp<qint64>(ms, 0, m_durationMs);
    play(m_playing);
}

void ClipPartsDialog::play(bool on)
{
    if (on && m_atMs >= m_durationMs)
        m_atMs = 0;
    m_playing = on;
    {
        const std::lock_guard lock(m_shared->mx);
        m_shared->atMs = m_atMs;
        m_shared->playing = on;
        m_shared->speed = m_speed->currentData().toDouble();
        m_shared->since = Shared::Clock::now();
        ++m_shared->asked;
    }
    m_shared->cv.notify_all();
    refresh();
}

void ClipPartsDialog::showPicture()
{
    QImage picture;
    bool ended = false;
    {
        const std::lock_guard lock(m_shared->mx);
        m_shared->waiting = false;
        picture = m_shared->picture;
        if (m_playing && m_shared->pictureFor == m_shared->asked) {
            m_atMs = m_shared->pictureMs;
            ended = m_atMs >= m_durationMs;
        }
    }
    m_view->show(picture, tr("This video can't be shown"));
    if (ended)
        play(false);
    refresh();
}

// Where the picture looks, as a point of the recorded sphere.
Part::Look ClipPartsDialog::look() const
{
    const std::lock_guard lock(m_shared->mx);
    // (A view's yaw goes to the left.)
    const double x = 0.5 - m_shared->yaw / (2.0 * std::numbers::pi);
    return {m_atMs, x - std::floor(x), 0.5 - m_shared->pitch / std::numbers::pi};
}

void ClipPartsDialog::lookAt(const Part::Look &look)
{
    m_turned = true;
    const std::lock_guard lock(m_shared->mx);
    m_shared->yaw = (0.5 - look.x) * 2.0 * std::numbers::pi;
    m_shared->pitch = std::clamp((0.5 - look.y) * std::numbers::pi, -1.5, 1.5);
}

void ClipPartsDialog::markStart()
{
    m_startMs = m_atMs;
    m_startLook = look();
    m_note.clear();
    refresh();
}

void ClipPartsDialog::markEnd()
{
    if (m_startMs < 0)
        return;
    Part part{std::min(m_startMs, m_atMs), std::max(m_startMs, m_atMs)};
    if (m_sphere && m_turned) {
        part.looks = {m_startLook, look()};
        if (m_atMs < m_startMs)
            std::swap(part.looks[0], part.looks[1]);
    }
    if (part.toMs - part.fromMs < montage::kMinSourceMs) {
        m_note = tr("That is too short: a part lasts at least 1.5 seconds.");
        refresh();
        return;
    }
    m_startMs = -1;
    addPart(part);
}

void ClipPartsDialog::addPart(const Part &part)
{
    m_note.clear();
    auto *row = new QTreeWidgetItem;
    {
        const QSignalBlocker quiet(m_list);
        // By time, as they are on the bar.
        int at = 0;
        while (at < m_list->topLevelItemCount() &&
               partOf(m_list->topLevelItem(at)).fromMs <= part.fromMs)
            ++at;
        m_list->insertTopLevelItem(at, row);
        showRow(row, part);
        m_list->setCurrentItem(row);
    }
    m_list->viewport()->update();
    m_manual->setChecked(true);
    refresh();
}

void ClipPartsDialog::removePart()
{
    {
        const QSignalBlocker quiet(m_list);
        delete m_list->currentItem();
    }
    m_list->viewport()->update();
    refresh();
}

void ClipPartsDialog::showRow(QTreeWidgetItem *row, const Part &part)
{
    row->setFlags(row->flags() | Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
    row->setData(StartColumn, FromRole, part.fromMs);
    row->setData(StartColumn, ToRole, part.toMs);
    QVariantList looks;
    for (const Part::Look &l : part.looks)
        looks << l.atMs << l.x << l.y;
    row->setData(StartColumn, LooksRole, looks);
    row->setCheckState(ViewColumn, looks.isEmpty() ? Qt::Unchecked : Qt::Checked);
    row->setText(StartColumn, SongPreview::asTime(part.fromMs, true));
    row->setText(EndColumn, SongPreview::asTime(part.toMs, true));
    row->setText(LengthColumn, tr("%1 s").arg(double(part.toMs - part.fromMs) / 1000.0, 0, 'f', 1));
    row->setCheckState(WholeColumn, part.whole ? Qt::Checked : Qt::Unchecked);
}

void ClipPartsDialog::edited(QTreeWidgetItem *row, int column)
{
    m_note.clear();
    Part part = partOf(row);
    if (column == StartColumn || column == EndColumn) {
        const qint64 ms = timeOf(row->text(column));
        Part typed = part;
        (column == StartColumn ? typed.fromMs : typed.toMs) = std::min(ms, m_durationMs);
        if (ms < 0)
            m_note = tr("Write a time as minutes and seconds, like 2:05.5.");
        else if (typed.toMs - typed.fromMs < montage::kMinSourceMs)
            m_note = tr("A part ends at least 1.5 seconds after it starts.");
        else
            part = typed;
    }
    if (column == ViewColumn) {
        const bool own = row->checkState(ViewColumn) == Qt::Checked;
        if (own == part.looks.isEmpty())
            part.looks = own ? QList<Part::Look>{look()} : QList<Part::Look>{};
    }
    {
        const QSignalBlocker quiet(m_list);
        showRow(row, part);
    }
    m_list->viewport()->update();
    if (column < WholeColumn)
        goTo(column == EndColumn ? part.toMs : part.fromMs);
    refresh();
}

void ClipPartsDialog::refresh()
{
    ClipParts now = parts();
    m_play->setText(m_playing ? tr("Stop") : tr("Play"));
    m_play->setIcon(theme::icon(m_playing ? QStringLiteral("pause") : QStringLiteral("play")));
    m_time->setText(QStringLiteral("%1 / %2").arg(SongPreview::asTime(m_atMs, true),
                                                  durationText(m_durationMs)));
    m_end->setEnabled(m_startMs >= 0);
    m_remove->setEnabled(m_list->currentItem() != nullptr);
    m_bar->show(now.parts, m_list->indexOfTopLevelItem(m_list->currentItem()), m_startMs, m_atMs);
    const bool missing = m_manual->isChecked() && now.parts.isEmpty();
    m_summary->setText(
        !m_note.isEmpty() ? m_note
        : m_startMs >= 0  ? tr("The part starts at %1. Go to where it ends and press End here.")
                                .arg(SongPreview::asTime(m_startMs, true))
        : now.parts.isEmpty()
            ? tr("Go to where a part starts and press Start here, then to its end and press End "
                 "here. As many as you like, of any length.") +
                  (m_sphere ? QLatin1Char(' ') + tr("Drag the picture to what you want to see: the "
                                                    "part looks there.")
                            : QString())
            : tr("Parts: %1 · %2 in all. Mark as many as you like.")
                  .arg(now.parts.size())
                  .arg(durationText(now.lengthMs())));
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!missing);
}
