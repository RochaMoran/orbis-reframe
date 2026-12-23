#include "CreateVideoDialog.h"

#include "../core/MediaPool.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr int kPathRole = Qt::UserRole;
}

QString CreateVideoDialog::songsFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::MusicLocation) +
           QStringLiteral("/orbis-reframe");
}

CreateVideoDialog::CreateVideoDialog(const QStringList &clips, const QString &songsFolder,
                                     QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("createVideoDialog"));
    setWindowTitle(tr("Create video"));

    auto *hint = new QLabel(tr("Makes a short video from several clips, cut to a song, as a new "
                               "project you can change in every detail. Your clips and the project "
                               "that is open stay as they are."),
                            this);
    hint->setObjectName(QStringLiteral("dialogHint"));
    hint->setWordWrap(true);

    m_clips = new QListWidget(this);
    m_clips->setObjectName(QStringLiteral("montageClips"));
    m_clips->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_clips->setMinimumHeight(130);
    auto *add = new QPushButton(tr("&Add clips…"), this);
    add->setObjectName(QStringLiteral("montageAddClips"));
    add->setAutoDefault(false);
    auto *remove = new QPushButton(tr("&Remove"), this);
    remove->setObjectName(QStringLiteral("montageRemoveClips"));
    remove->setAutoDefault(false);
    remove->setEnabled(false);
    connect(add, &QPushButton::clicked, this, &CreateVideoDialog::pickClips);
    connect(remove, &QPushButton::clicked, this, [this] {
        qDeleteAll(m_clips->selectedItems());
        validate();
    });
    connect(m_clips, &QListWidget::itemSelectionChanged, this,
            [this, remove] { remove->setEnabled(!m_clips->selectedItems().isEmpty()); });
    auto *clipButtons = new QHBoxLayout;
    clipButtons->addWidget(add);
    clipButtons->addWidget(remove);
    clipButtons->addStretch(1);

    m_style = new QComboBox(this);
    m_style->setObjectName(QStringLiteral("montageStyle"));
    for (const montage::Style &s : montage::styles())
        m_style->addItem(s.name, s.id);
    m_styleHint = new QLabel(this);
    m_styleHint->setObjectName(QStringLiteral("dialogHint"));
    m_styleHint->setWordWrap(true);

    m_song = new QComboBox(this);
    m_song->setObjectName(QStringLiteral("montageSong"));
    m_song->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_song->setMinimumContentsLength(30);
    m_song->addItem(tr("No music"), QString());
    const QDir folder(songsFolder);
    for (const QString &name : folder.entryList(QDir::Files, QDir::Name | QDir::IgnoreCase))
        if (media::kindForPath(name) == MediaItem::Kind::Audio)
            m_song->addItem(QFileInfo(name).completeBaseName(), folder.absoluteFilePath(name));
    if (m_song->count() > 1)
        m_song->setCurrentIndex(1);
    m_song->setToolTip(tr("The songs in %1").arg(QDir::toNativeSeparators(songsFolder)));
    auto *browse = new QPushButton(tr("&Browse…"), this);
    browse->setObjectName(QStringLiteral("montageBrowseSong"));
    browse->setAutoDefault(false);
    connect(browse, &QPushButton::clicked, this, &CreateVideoDialog::pickSong);
    auto *songRow = new QHBoxLayout;
    songRow->addWidget(m_song, 1);
    songRow->addWidget(browse);

    m_length = new QComboBox(this);
    m_length->setObjectName(QStringLiteral("montageLength"));
    for (int s : {15, 30, 60, 90})
        m_length->addItem(tr("%1 seconds").arg(s), s * 1000);
    m_length->setCurrentIndex(1);
    m_shape = new QComboBox(this);
    m_shape->setObjectName(QStringLiteral("montageShape"));
    m_shape->addItem(tr("Vertical 9:16 (Reels, TikTok, Shorts)"),
                     int(OutputSettings::Aspect::Portrait9x16));
    m_shape->addItem(tr("Horizontal 16:9 (YouTube)"), int(OutputSettings::Aspect::Landscape16x9));
    m_shape->addItem(tr("Square 1:1"), int(OutputSettings::Aspect::Square1x1));
    m_facing = new QComboBox(this);
    m_facing->setObjectName(QStringLiteral("montageFacing"));
    m_facing->addItem(tr("Work it out from the motion"), int(montageproject::Facing::Auto));
    m_facing->addItem(tr("The front lens faces the road"), int(montageproject::Facing::Road));
    m_facing->addItem(tr("The front lens faces the rider"), int(montageproject::Facing::Rider));
    m_facing->setToolTip(tr("Which way is ahead in your 360° clips. If the road and the rider come "
                            "out swapped, set it here."));
    m_title = new QLineEdit(this);
    m_title->setObjectName(QStringLiteral("montageTitle"));
    m_title->setPlaceholderText(tr("e.g. SUNDAY RIDE"));
    m_endTitle = new QLineEdit(this);
    m_endTitle->setObjectName(QStringLiteral("montageEndTitle"));
    m_endTitle->setPlaceholderText(tr("e.g. @yourname"));

    m_words = new QPlainTextEdit(this);
    m_words->setObjectName(QStringLiteral("montageWords"));
    m_words->setPlaceholderText(tr("Paste the song's words, or open an .lrc or .srt file to have "
                                   "them come just as they are sung. Without times they come one "
                                   "a beat."));
    m_words->setMaximumHeight(90);
    m_words->setTabChangesFocus(true);
    auto *openWords = new QPushButton(tr("&Open…"), this);
    openWords->setObjectName(QStringLiteral("montageOpenWords"));
    openWords->setAutoDefault(false);
    connect(openWords, &QPushButton::clicked, this, &CreateVideoDialog::pickWords);
    connect(m_song, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::findWords);
    m_wordsRow = new QWidget(this);
    auto *wordsLayout = new QHBoxLayout(m_wordsRow);
    wordsLayout->setContentsMargins(0, 0, 0, 0);
    wordsLayout->addWidget(m_words, 1);
    wordsLayout->addWidget(openWords, 0, Qt::AlignTop);
    m_wordsLabel = new QLabel(tr("Lyri&cs"), this);
    m_wordsLabel->setBuddy(m_words);

    m_problem = new QLabel(this);
    m_problem->setObjectName(QStringLiteral("montageProblem"));
    m_problem->setWordWrap(true);
    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("&Create"));
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *form = new QFormLayout;
    form->addRow(tr("&Style"), m_style);
    form->addRow(QString(), m_styleHint);
    // A row whose field is a layout gets no buddy from addRow.
    auto *songLabel = new QLabel(tr("&Music"), this);
    songLabel->setBuddy(m_song);
    form->addRow(songLabel, songRow);
    form->addRow(tr("&Length"), m_length);
    form->addRow(tr("S&hape"), m_shape);
    form->addRow(tr("&Title"), m_title);
    form->addRow(tr("&End title"), m_endTitle);
    form->addRow(m_wordsLabel, m_wordsRow);
    form->addRow(tr("&Camera"), m_facing);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(hint);
    layout->addWidget(m_clips, 1);
    layout->addLayout(clipButtons);
    layout->addLayout(form);
    layout->addWidget(m_problem);
    layout->addWidget(m_buttons);
    setMinimumWidth(560);

    connect(m_style, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::styleChanged);
    styleChanged();
    findWords();
    addClips(clips);
    validate();
}

void CreateVideoDialog::styleChanged()
{
    if (const montage::Style *s = montage::findStyle(m_style->currentData().toString())) {
        m_styleHint->setText(s->toolTip);
        m_wordsLabel->setVisible(s->sings);
        m_wordsRow->setVisible(s->sings);
        m_title->setPlaceholderText(s->yearTitle ? tr("The year, if left empty")
                                                 : tr("e.g. SUNDAY RIDE"));
    }
}

namespace {
QString textOf(const QString &path)
{
    // Lyrics are small; anything else picked by mistake isn't read whole.
    constexpr qint64 kMost = 1 << 20;
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(kMost)) : QString();
}
} // namespace

// The words kept next to the song under its name, unless some are there.
void CreateVideoDialog::findWords()
{
    const QFileInfo song(m_song->currentData().toString());
    if (song.filePath().isEmpty() || !m_words->toPlainText().trimmed().isEmpty())
        return;
    for (const char *end : {".lrc", ".srt", ".txt"})
        if (const QString text = textOf(song.absolutePath() + QLatin1Char('/') +
                                        song.completeBaseName() + QLatin1String(end));
            !text.isEmpty()) {
            m_words->setPlainText(text);
            return;
        }
}

void CreateVideoDialog::pickWords()
{
    const QString song = m_song->currentData().toString();
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Lyrics"), song.isEmpty() ? songsFolder() : QFileInfo(song).absolutePath(),
        tr("Lyrics (*.lrc *.srt *.txt)"));
    if (!path.isEmpty())
        m_words->setPlainText(textOf(path));
}

void CreateVideoDialog::addClips(const QStringList &paths)
{
    for (const QString &path : paths) {
        const auto kind = media::kindForPath(path);
        if (kind != MediaItem::Kind::Clip360 && kind != MediaItem::Kind::Video)
            continue;
        const QString file = QFileInfo(path).absoluteFilePath();
        bool have = false;
        for (int i = 0; i < m_clips->count(); ++i)
            have = have || m_clips->item(i)->data(kPathRole).toString() == file;
        if (have)
            continue;
        auto *item = new QListWidgetItem(QFileInfo(file).fileName(), m_clips);
        item->setData(kPathRole, file);
        item->setToolTip(QDir::toNativeSeparators(file));
    }
    validate();
}

void CreateVideoDialog::pickClips()
{
    const QString from =
        m_clips->count() > 0
            ? QFileInfo(m_clips->item(m_clips->count() - 1)->data(kPathRole).toString())
                  .absolutePath()
            : QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    addClips(QFileDialog::getOpenFileNames(
        this, tr("Add clips"), from,
        tr("Videos (%1)")
            .arg(media::fileGlobs(media::extensions(MediaItem::Kind::Clip360) +
                                  media::extensions(MediaItem::Kind::Video)))));
}

void CreateVideoDialog::pickSong()
{
    const QString now = m_song->currentData().toString();
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Music"), now.isEmpty() ? songsFolder() : QFileInfo(now).absolutePath(),
        tr("Audio files (%1)").arg(media::fileGlobs(media::extensions(MediaItem::Kind::Audio))));
    if (!path.isEmpty())
        selectSong(path);
}

void CreateVideoDialog::selectSong(const QString &path)
{
    int i = m_song->findData(path);
    if (i < 0) {
        m_song->addItem(QFileInfo(path).completeBaseName(), path);
        i = m_song->count() - 1;
    }
    m_song->setCurrentIndex(i);
}

void CreateVideoDialog::validate()
{
    const bool any = m_clips->count() > 0;
    m_problem->setText(any ? QString() : tr("Add the clips to make the video from."));
    m_problem->setVisible(!any);
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(any);
}

montageproject::Request CreateVideoDialog::request() const
{
    montageproject::Request r;
    for (int i = 0; i < m_clips->count(); ++i)
        r.files << m_clips->item(i)->data(kPathRole).toString();
    r.song = m_song->currentData().toString();
    r.facing = montageproject::Facing(m_facing->currentData().toInt());
    r.output.aspect = OutputSettings::Aspect(m_shape->currentData().toInt());
    const OutputSettings::Size size =
        OutputSettings::presets(r.output.aspect)[OutputSettings::defaultPresetIndex()];
    r.output.width = size.w;
    r.output.height = size.h;
    r.options.style = m_style->currentData().toString();
    r.options.lengthMs = m_length->currentData().toInt();
    r.options.title = m_title->text();
    r.options.endTitle = m_endTitle->text();
    r.words = m_words->toPlainText();
    r.options.words = lyrics::parse(r.words);
    return r;
}

void CreateVideoDialog::setRequest(const montageproject::Request &r)
{
    const auto pick = [](QComboBox *box, const QVariant &data) {
        if (const int i = box->findData(data); i >= 0)
            box->setCurrentIndex(i);
    };
    addClips(r.files);
    if (r.song.isEmpty())
        m_song->setCurrentIndex(0);
    else if (QFileInfo::exists(r.song))
        selectSong(r.song);
    pick(m_facing, int(r.facing));
    pick(m_shape, int(r.output.aspect));
    pick(m_style, r.options.style);
    pick(m_length, int(r.options.lengthMs));
    m_title->setText(r.options.title);
    m_endTitle->setText(r.options.endTitle);
    m_words->setPlainText(r.words);
}
