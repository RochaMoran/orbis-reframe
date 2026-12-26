#include "SongPreview.h"

#include "MontageProject.h"
#include "Theme.h"

#include <orbis-core/audio/Beats.h>
#include <orbis-core/audio/ClipAudioReader.h>

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QHash>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QSlider>
#include <QStyle>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace {

constexpr int kRate = AudioOutput::kSampleRate;
constexpr int kChannels = AudioOutput::kChannels;
constexpr int kChunkFrames = kRate / 10;
// Read ahead this far.
constexpr size_t kAheadSamples = size_t(kRate) * kChannels;
// A start or a jump comes in over this, without a click.
constexpr int kFadeFrames = kRate / 100;

// A bar that goes where it is clicked.
class SeekBar : public QSlider {
public:
    using QSlider::QSlider;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        setSliderDown(true);
        moveTo(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (isSliderDown())
            moveTo(event);
    }
    void mouseReleaseEvent(QMouseEvent *) override { setSliderDown(false); }

private:
    void moveTo(QMouseEvent *event)
    {
        setSliderPosition(QStyle::sliderValueFromPosition(
            minimum(), maximum(), int(event->position().x()), std::max(1, width())));
    }
};

} // namespace

struct SongPreview::Shared {
    std::mutex mx;
    std::condition_variable cv;
    bool stop = false;
    // What is asked for; a new `asked` every time.
    uint64_t asked = 0;
    QString path;
    qint64 fromMs = -1;
    montage::Options options;
    bool playing = false;
    // What there is of it, once `ready` is `asked`.
    uint64_t ready = 0;
    bool failed = false;
    qint64 durationMs = 0;
    qint64 baseMs = 0;
    int64_t heard = 0; // frames handed out since baseMs
    std::deque<float> queue;
    bool atEnd = false;

    std::atomic<bool> cancel{false}; // gives up reading a song for the next
    std::thread reader;

    ~Shared()
    {
        {
            const std::lock_guard lock(mx);
            stop = true;
            cancel = true;
        }
        cv.notify_all();
        if (reader.joinable())
            reader.join();
    }

    void read()
    {
        QHash<QString, montage::Song> songs; // those read already
        orbiscore::ClipAudioReader audio(kRate, kChannels);
        QString open;
        bool has = false;
        std::vector<float> chunk(size_t(kChunkFrames) * kChannels);
        std::unique_lock lock(mx);
        for (;;) {
            cv.wait(lock, [&] {
                return stop || ready != asked ||
                       (!failed && !atEnd && !path.isEmpty() && queue.size() < kAheadSamples);
            });
            if (stop)
                return;
            if (ready != asked) {
                const uint64_t now = asked;
                const QString wanted = path;
                const qint64 from = fromMs;
                const montage::Options with = options;
                cancel = false;
                lock.unlock();
                if (!songs.contains(wanted)) {
                    std::string err;
                    const montage::Song song = montageproject::songOf(
                        orbiscore::ReadBeats(wanted.toStdString(), err, &cancel));
                    if (!cancel)
                        songs.insert(wanted, song);
                }
                const montage::Song song = songs.value(wanted);
                if (open != wanted) {
                    has = audio.open(wanted.toStdString(), -1);
                    open = wanted;
                }
                const qint64 at =
                    std::clamp<qint64>(from >= 0 ? from : montage::songStart(song, with), 0,
                                       std::max<qint64>(0, song.durationMs - 1000));
                audio.seek(at * kRate / 1000);
                lock.lock();
                if (now != asked)
                    continue; // another one meanwhile
                ready = now;
                failed = !has || song.durationMs <= 0;
                durationMs = song.durationMs;
                baseMs = at;
                heard = 0;
                queue.clear();
                atEnd = false;
                continue;
            }
            const uint64_t now = asked;
            lock.unlock();
            audio.read(chunk.data(), kChunkFrames);
            const qint64 upTo = audio.position() * 1000 / kRate;
            lock.lock();
            if (now != asked)
                continue;
            queue.insert(queue.end(), chunk.begin(), chunk.end());
            atEnd = upTo >= durationMs;
        }
    }

    // The sound output's thread.
    void pull(float *out, uint32_t frames)
    {
        std::fill(out, out + size_t(frames) * kChannels, 0.0f);
        const std::lock_guard lock(mx);
        if (!playing || ready != asked)
            return;
        const size_t n = std::min<size_t>(frames, queue.size() / kChannels);
        for (size_t i = 0; i < n; ++i) {
            const float gain = std::min(1.0f, float(heard + int64_t(i)) / float(kFadeFrames));
            for (int c = 0; c < kChannels; ++c)
                out[i * kChannels + size_t(c)] = gain * queue[i * kChannels + size_t(c)];
        }
        queue.erase(queue.begin(), queue.begin() + std::ptrdiff_t(n * kChannels));
        heard += int64_t(n);
        cv.notify_all();
    }

    void ask(const QString &song, qint64 from, const montage::Options &with)
    {
        {
            const std::lock_guard lock(mx);
            ++asked;
            cancel = true;
            path = song;
            fromMs = from;
            options = with;
            playing = true;
        }
        if (!reader.joinable())
            reader = std::thread([this] { read(); });
        cv.notify_all();
    }
};

SongPreview::SongPreview(std::function<montage::Options()> options, QWidget *parent,
                         AudioOutput::Backend backend)
    : QWidget(parent)
    , m_options(std::move(options))
    , m_backend(backend)
    , m_shared(std::make_unique<Shared>())
{
    setObjectName(QStringLiteral("songPreview"));
    m_button = new QPushButton(this);
    m_button->setObjectName(QStringLiteral("songPreviewPlay"));
    m_button->setAutoDefault(false);
    m_bar = new SeekBar(Qt::Horizontal, this);
    m_bar->setObjectName(QStringLiteral("songPreviewBar"));
    m_bar->setToolTip(tr("Click to listen to another part of the song"));
    m_bar->setRange(0, 0); // until the song is read
    m_bar->setPageStep(5000);
    m_bar->setSingleStep(1000);
    m_time = new QLabel(this);
    m_time->setObjectName(QStringLiteral("songPreviewTime"));
    m_time->setMinimumWidth(
        m_time->fontMetrics().horizontalAdvance(QStringLiteral("00:00 / 00:00")));
    m_here = new QPushButton(tr("Start here"), this);
    m_here->setObjectName(QStringLiteral("songPreviewHere"));
    m_here->setAutoDefault(false);
    m_here->setToolTip(tr("Start the video at this place in the song"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_bar);
    auto *row = new QHBoxLayout;
    row->addWidget(m_button);
    row->addWidget(m_time);
    row->addStretch(1);
    row->addWidget(m_here);
    layout->addLayout(row);

    m_timer = new QTimer(this);
    m_timer->setInterval(50);
    connect(m_timer, &QTimer::timeout, this, &SongPreview::refresh);
    connect(m_button, &QPushButton::clicked, this, &SongPreview::toggle);
    connect(m_here, &QPushButton::clicked, this, [this] { emit startPicked(m_bar->value()); });
    // Moved by hand: playing goes on from there, else the next listen does.
    const auto go = [this] {
        if (m_playing)
            play(m_bar->sliderPosition());
        else
            m_pausedMs = m_bar->sliderPosition();
        refresh();
    };
    connect(m_bar, &QSlider::sliderReleased, this, go);
    connect(m_bar, &QSlider::actionTriggered, this, [this, go](int action) {
        if (action != QAbstractSlider::SliderMove)
            go();
    });
    connect(m_bar, &QSlider::sliderMoved, this, [this] { refresh(); });
    refresh();
}

SongPreview::~SongPreview()
{
    // The output first: it pulls from what the reader fills.
    m_output.reset();
}

QString SongPreview::asTime(qint64 ms, bool tenths)
{
    const qint64 t = tenths ? (ms + 50) / 100 : ms / 1000 * 10;
    const QString s =
        QStringLiteral("%1:%2").arg(t / 600).arg(t / 10 % 60, 2, 10, QLatin1Char('0'));
    return t % 10 ? QStringLiteral("%1.%2").arg(s).arg(t % 10) : s;
}

void SongPreview::setSong(const QString &path)
{
    if (path == m_song)
        return;
    m_song = path;
    m_pausedMs = -1;
    m_bar->setRange(0, 0);
    if (m_playing && !path.isEmpty())
        play(-1);
    else
        pause();
    m_pausedMs = -1;
    refresh();
}

void SongPreview::startChanged()
{
    if (!m_playing)
        m_pausedMs = -1;
}

void SongPreview::hideEvent(QHideEvent *event)
{
    pause();
    QWidget::hideEvent(event);
}

void SongPreview::toggle()
{
    if (m_playing)
        pause();
    else
        listen();
}

void SongPreview::listen()
{
    if (!m_playing && !m_song.isEmpty())
        play(m_pausedMs);
}

qint64 SongPreview::positionMs() const
{
    if (!m_playing)
        return -1;
    const std::lock_guard lock(m_shared->mx);
    return m_shared->ready == m_shared->asked && !m_shared->failed
               ? m_shared->baseMs + m_shared->heard * 1000 / kRate
               : -1;
}

void SongPreview::setStartButton(bool shown) { m_here->setVisible(shown); }

void SongPreview::setListenTip(const QString &tip)
{
    m_listenTip = tip;
    refresh();
}

void SongPreview::play(qint64 fromMs)
{
    if (!m_output)
        m_output = std::make_unique<AudioOutput>(
            [shared = m_shared.get()](float *out, uint32_t frames) { shared->pull(out, frames); },
            m_backend);
    if (!m_output->ok()) {
        // Another try with the next click: a headset may be plugged in by then.
        m_output.reset();
        m_playing = false;
        m_time->setText(tr("No sound output"));
        return;
    }
    const montage::Options with = m_options();
    if (fromMs < 0)
        fromMs = with.songFromMs;
    m_shared->ask(m_song, fromMs, with);
    m_playing = true;
    m_output->start();
    m_timer->start();
    refresh();
    emit playingChanged();
}

void SongPreview::pause()
{
    if (!m_playing)
        return;
    m_playing = false;
    m_timer->stop();
    {
        const std::lock_guard lock(m_shared->mx);
        m_shared->playing = false;
        if (m_shared->ready == m_shared->asked && !m_shared->failed)
            m_pausedMs = m_shared->baseMs + m_shared->heard * 1000 / kRate;
    }
    m_output->stop();
    refresh();
    emit playingChanged();
}

void SongPreview::refresh()
{
    bool reading = false, failed = false, ended = false;
    qint64 at = -1, duration = m_bar->maximum();
    if (m_playing) {
        const std::lock_guard lock(m_shared->mx);
        reading = m_shared->ready != m_shared->asked;
        failed = !reading && m_shared->failed;
        if (!reading && !failed) {
            duration = m_shared->durationMs;
            at = m_shared->baseMs + m_shared->heard * 1000 / kRate;
            ended = m_shared->atEnd && m_shared->queue.empty();
        }
    }
    if (failed || ended) {
        pause();
        m_pausedMs = -1;
        if (failed)
            m_time->setText(tr("Can't be played"));
        return;
    }
    m_bar->setMaximum(int(duration));
    if (!m_bar->isSliderDown() && at >= 0)
        m_bar->setValue(int(at));
    const bool known = duration > 0;
    m_bar->setEnabled(known);
    m_here->setEnabled(known);
    m_button->setEnabled(!m_song.isEmpty());
    m_button->setText(m_playing ? tr("&Pause") : tr("L&isten"));
    m_button->setIcon(theme::icon(m_playing ? QStringLiteral("pause") : QStringLiteral("play"),
                                  theme::IconTone::Accent));
    m_button->setToolTip(m_playing ? QString()
                         : !m_listenTip.isEmpty()
                             ? m_listenTip
                             : tr("Hear the song from where the video starts. Pick another "
                                  "one while it plays to hear that."));
    m_time->setText(
        reading ? tr("Reading…")
        : known ? QStringLiteral("%1 / %2").arg(asTime(m_bar->sliderPosition()), asTime(duration))
                : QString());
}
