#include "LyricsSyncDialog.h"

#include "SongPreview.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>

#include <algorithm>

LyricsSyncDialog::LyricsSyncDialog(const QString &song, const QString &words,
                                   const montage::Options &options, QWidget *parent,
                                   AudioOutput::Backend backend)
    : QDialog(parent)
    , m_lines(lyrics::linesOf(words))
{
    setObjectName(QStringLiteral("lyricsSyncDialog"));
    setWindowTitle(tr("Match the lyrics to the song"));
    auto *how = new QLabel(tr("1. Click the first line you will hear.\n"
                              "2. Press Space to play the song, from where the video starts.\n"
                              "3. Press Space again each time a line starts.\n"
                              "Only the lines heard in the video need a time."),
                           this);
    how->setObjectName(QStringLiteral("dialogHint"));
    how->setWordWrap(true);

    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("lyricsSyncLines"));
    for (int i = 0; i < m_lines.size(); ++i) {
        m_list->addItem(QString());
        showLine(i);
    }
    m_list->setCurrentRow(m_lines.isEmpty() ? -1 : 0);

    m_song = new SongPreview([options] { return options; }, this, backend);
    m_song->setStartButton(false);
    m_song->setSong(song);

    m_now = new QPushButton(this);
    m_now->setObjectName(QStringLiteral("lyricsSyncNow"));
    m_now->setAutoDefault(false);
    m_now->setMinimumHeight(44);
    m_back = new QPushButton(tr("&Back one line"), this);
    m_back->setObjectName(QStringLiteral("lyricsSyncBack"));
    m_back->setAutoDefault(false);
    m_back->setToolTip(tr("Takes the last line's time away and plays from a little before it "
                          "(Backspace)"));
    connect(m_now, &QPushButton::clicked, this, &LyricsSyncDialog::press);
    connect(m_back, &QPushButton::clicked, this, &LyricsSyncDialog::undo);
    connect(m_song, &SongPreview::playingChanged, this, &LyricsSyncDialog::refresh);
    connect(m_list, &QListWidget::currentRowChanged, this, &LyricsSyncDialog::refresh);
    // Whatever has the focus: the eyes are on the words.
    connect(new QShortcut(Qt::Key_Space, this), &QShortcut::activated, this,
            &LyricsSyncDialog::press);
    connect(new QShortcut(Qt::Key_Backspace, this), &QShortcut::activated, this,
            &LyricsSyncDialog::undo);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    m_ok->setText(tr("&Use these times"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *row = new QHBoxLayout;
    row->addWidget(m_now, 1);
    row->addWidget(m_back);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(12);
    layout->addWidget(how);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_song);
    layout->addLayout(row);
    layout->addWidget(buttons);
    resize(560, 640);
    refresh();
}

QString LyricsSyncDialog::words() const { return lyrics::withTimes(m_lines); }

void LyricsSyncDialog::press()
{
    if (!m_song->isPlaying()) {
        m_song->listen();
        return;
    }
    const qint64 at = m_song->positionMs();
    const int row = m_list->currentRow();
    if (at < 0 || row < 0)
        return; // still reading the song
    m_lines[row].ms = std::max(0.0, double(at) - kReactionMs);
    m_pressed << row;
    showLine(row);
    if (row + 1 < m_lines.size()) {
        m_list->setCurrentRow(row + 1);
        // What comes next stays in sight.
        m_list->scrollToItem(m_list->item(std::min<int>(row + 4, int(m_lines.size()) - 1)));
    }
    refresh();
}

void LyricsSyncDialog::undo()
{
    if (m_pressed.isEmpty())
        return;
    const int row = m_pressed.takeLast();
    const double was = m_lines[row].ms;
    m_lines[row].ms = -1.0;
    showLine(row);
    m_list->setCurrentRow(row);
    if (was >= 0.0)
        m_song->listenFrom(std::max<qint64>(0, qint64(was) - 3000));
    refresh();
}

void LyricsSyncDialog::showLine(int row)
{
    const lyrics::Line &l = m_lines[row];
    const QString text = l.text.isEmpty() ? QStringLiteral("♪") : l.text;
    m_list->item(row)->setText(QStringLiteral("%1   %2").arg(
        l.ms >= 0.0 ? SongPreview::asTime(qint64(l.ms), true).leftJustified(6)
                    : QStringLiteral("–").leftJustified(6),
        text));
}

void LyricsSyncDialog::refresh()
{
    m_now->setText(m_song->isPlaying() ? tr("This line starts now (Space)")
                                       : tr("Play the song (Space)"));
    m_now->setEnabled(!m_lines.isEmpty());
    m_back->setEnabled(!m_pressed.isEmpty());
    m_ok->setEnabled(std::any_of(m_lines.begin(), m_lines.end(),
                                 [](const lyrics::Line &l) { return l.ms >= 0.0; }));
}
