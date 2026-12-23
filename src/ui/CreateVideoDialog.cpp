#include "CreateVideoDialog.h"

#include "DesignPreview.h"
#include "SongPreview.h"
#include "TitleDesign.h"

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
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
// The window opens this big, or as big as the screen lets it.
constexpr QSize kOpening(680, 940);

// What the song filter shows.
enum class Songs {
    All,
    Free,
    Other
};

QString id(const char *text) { return QString::fromLatin1(text); }

// A list's entry with what it is, for when the pointer rests on it.
void addExplained(QComboBox *box, const QString &name, const QString &data, const QString &what)
{
    box->addItem(name, data);
    // (Rich text breaks into lines; plain text would run across the screen.)
    box->setItemData(
        box->count() - 1,
        QStringLiteral("<p><b>%1</b><br>%2</p>").arg(name.toHtmlEscaped(), what.toHtmlEscaped()),
        Qt::ToolTipRole);
}
// The box itself explains the entry it is on.
void explainCurrent(QComboBox *box, const QString &otherwise = {})
{
    const QString what = box->currentData(Qt::ToolTipRole).toString();
    box->setToolTip(what.isEmpty() ? otherwise : what);
}
} // namespace

QString CreateVideoDialog::songsFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::MusicLocation) +
           QStringLiteral("/orbis-reframe");
}

CreateVideoDialog::CreateVideoDialog(const QStringList &clips, const QString &songsFolder,
                                     ClipProbeFn probe, ClipPickList::ThumbnailFn thumbnail,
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

    m_clips = new ClipPickList(std::move(probe), std::move(thumbnail), this);
    auto *add = new QPushButton(tr("&Add clips…"), this);
    add->setObjectName(QStringLiteral("montageAddClips"));
    add->setAutoDefault(false);
    auto *addFolder = new QPushButton(tr("Add &folder…"), this);
    addFolder->setObjectName(QStringLiteral("montageAddFolder"));
    addFolder->setAutoDefault(false);
    addFolder->setToolTip(tr("Every video in a folder, or on a camera's card"));
    auto *remove = new QPushButton(tr("&Remove"), this);
    remove->setObjectName(QStringLiteral("montageRemoveClips"));
    remove->setAutoDefault(false);
    remove->setEnabled(false);
    connect(add, &QPushButton::clicked, this, &CreateVideoDialog::pickClips);
    connect(addFolder, &QPushButton::clicked, this, &CreateVideoDialog::pickFolder);
    connect(remove, &QPushButton::clicked, m_clips, &ClipPickList::removeSelected);
    connect(m_clips, &ClipPickList::selectionChanged, this,
            [this, remove] { remove->setEnabled(m_clips->hasSelection()); });
    auto *clipButtons = new QHBoxLayout;
    clipButtons->addWidget(add);
    clipButtons->addWidget(addFolder);
    clipButtons->addWidget(remove);
    clipButtons->addStretch(1);

    m_style = new QComboBox(this);
    m_style->setObjectName(QStringLiteral("montageStyle"));
    for (const montage::Style &s : montage::styles())
        addExplained(m_style, s.name, s.id, s.toolTip);
    m_styleHint = new QLabel(this);
    m_styleHint->setObjectName(QStringLiteral("dialogHint"));
    m_styleHint->setWordWrap(true);

    m_song = new QComboBox(this);
    m_song->setObjectName(QStringLiteral("montageSong"));
    m_song->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_song->setMinimumContentsLength(30);
    m_song->setToolTip(tr("The songs in %1").arg(QDir::toNativeSeparators(songsFolder)));
    for (const QString &path : {songsFolder, songsFolder + QLatin1Char('/') + id(kFreeFolder)}) {
        const QDir folder(path);
        for (const QString &name : folder.entryList(QDir::Files, QDir::Name | QDir::IgnoreCase))
            if (media::kindForPath(name) == MediaItem::Kind::Audio)
                m_songs << folder.absoluteFilePath(name);
    }
    m_songFilter = new QComboBox(this);
    m_songFilter->setObjectName(QStringLiteral("montageSongFilter"));
    m_songFilter->addItem(tr("All songs"), int(Songs::All));
    m_songFilter->addItem(tr("Copyright-free"), int(Songs::Free));
    m_songFilter->addItem(tr("With copyright"), int(Songs::Other));
    m_songFilter->setToolTip(
        tr("Which songs the list shows. Copyright-free are the ones in the folder \"%1\" and "
           "those with NCS or \"no copyright\" in their file name; every other song counts as "
           "with copyright.")
            .arg(id(kFreeFolder)));
    auto *browse = new QPushButton(tr("&Browse…"), this);
    browse->setObjectName(QStringLiteral("montageBrowseSong"));
    browse->setAutoDefault(false);
    connect(browse, &QPushButton::clicked, this, &CreateVideoDialog::pickSong);
    auto *songRow = new QHBoxLayout;
    songRow->addWidget(m_songFilter);
    songRow->addWidget(m_song, 1);
    songRow->addWidget(browse);

    m_songFrom = new QLineEdit(this);
    m_songFrom->setObjectName(QStringLiteral("montageSongFrom"));
    m_songFrom->setPlaceholderText(tr("Automatic, or a time in the song like 1:05"));
    m_songFrom->setToolTip(tr("Which part of the song the video starts with. Automatic picks a "
                              "place where the music gets going."));
    connect(m_songFrom, &QLineEdit::textChanged, this, &CreateVideoDialog::validate);

    m_listen = new SongPreview([this] { return request().options; }, this);
    connect(m_listen, &SongPreview::startPicked, this,
            [this](qint64 ms) { m_songFrom->setText(SongPreview::asTime(ms, true)); });
    connect(m_songFrom, &QLineEdit::textChanged, m_listen, &SongPreview::startChanged);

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

    m_design = new QComboBox(this);
    m_design->setObjectName(QStringLiteral("montageDesign"));
    m_design->addItem(QString(), QString()); // the style's: styleChanged()
    for (const montage::Cutout &c : montage::cutouts())
        addExplained(m_design, c.name, c.id, c.toolTip);
    for (const titledesign::Info &d : titledesign::all())
        addExplained(m_design, d.name, d.id, d.toolTip);
    addExplained(m_design, tr("Plain"), id(montage::kPlainDesign),
                 tr("An ordinary heading, without a design."));
    m_preview = new DesignPreview(this);
    connect(m_design, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::showDesign);
    connect(m_title, &QLineEdit::textChanged, this, &CreateVideoDialog::showDesign);

    m_words = new QPlainTextEdit(this);
    m_words->setObjectName(QStringLiteral("montageWords"));
    m_words->setMaximumHeight(90);
    m_words->setTabChangesFocus(true);
    auto *openWords = new QPushButton(tr("&Open…"), this);
    openWords->setObjectName(QStringLiteral("montageOpenWords"));
    openWords->setAutoDefault(false);
    connect(openWords, &QPushButton::clicked, this, &CreateVideoDialog::pickWords);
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
    form->addRow(QString(), m_listen);
    form->addRow(tr("Song sta&rt"), m_songFrom);
    form->addRow(tr("&Length"), m_length);
    form->addRow(tr("S&hape"), m_shape);
    form->addRow(tr("&Title"), m_title);
    form->addRow(tr("&End title"), m_endTitle);
    form->addRow(tr("Text &design"), m_design);
    form->addRow(QString(), m_preview);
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
    resize(kOpening.boundedTo(screen()->availableSize() * 0.9));

    connect(m_style, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::styleChanged);
    styleChanged();
    listSongs();
    if (m_song->count() > 1)
        m_song->setCurrentIndex(1);
    songChanged();
    connect(m_song, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::songChanged);
    connect(m_songFilter, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::listSongs);
    connect(m_clips, &ClipPickList::chosenChanged, this, &CreateVideoDialog::validate);
    m_clips->add(clips);
    validate();
}

void CreateVideoDialog::styleChanged()
{
    if (const montage::Style *s = montage::findStyle(m_style->currentData().toString())) {
        m_styleHint->setText(s->toolTip);
        explainCurrent(m_style);
        const bool lines = s->words == montage::Style::Words::Lines;
        const bool rush = s->words == montage::Style::Words::Rush;
        m_wordsLabel->setText(lines ? tr("Te&xt") : tr("Lyri&cs"));
        m_words->setPlaceholderText(
            lines  ? tr("One line for each place this style shows text.")
            : rush ? tr("Words to show between the shots, one at a time, after the title's.")
                   : tr("Paste the song's words, or open an .lrc or .srt file to have them come "
                        "just as they are sung. Without times they come one a beat."));
        m_title->setPlaceholderText(s->yearTitle ? tr("The year, if left empty")
                                                 : tr("e.g. SUNDAY RIDE"));
        const titledesign::Info *d = titledesign::find(s->design);
        const montage::Cutout *c = montage::findCutout(s->design);
        const QString name = d ? d->name : c ? c->name : QString();
        m_design->setItemText(0,
                              name.isEmpty() ? tr("The style's") : tr("The style's: %1").arg(name));
        const QString what = d ? d->toolTip : c ? c->toolTip : QString();
        m_design->setItemData(
            0,
            QStringLiteral("<p>%1</p>")
                .arg((tr("The one that suits the style.") + QLatin1Char(' ') + what)
                         .toHtmlEscaped()),
            Qt::ToolTipRole);
    }
    showDesign();
}

void CreateVideoDialog::showDesign()
{
    QString design = m_design->currentData().toString();
    if (const montage::Style *s = montage::findStyle(m_style->currentData().toString());
        s && design.isEmpty())
        design = s->design;
    const QString text = m_title->text().trimmed();
    explainCurrent(m_design);
    m_preview->setTitle(design, text.isEmpty() ? tr("SUNDAY RIDE") : text);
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

// Where the clips added last are, for the next.
QString CreateVideoDialog::clipsFolder() const
{
    const QStringList have = m_clips->paths();
    return have.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)
                          : QFileInfo(have.last()).absolutePath();
}

void CreateVideoDialog::pickClips()
{
    m_clips->add(QFileDialog::getOpenFileNames(
        this, tr("Add clips"), clipsFolder(),
        tr("Videos (%1)")
            .arg(media::fileGlobs(media::extensions(MediaItem::Kind::Clip360) +
                                  media::extensions(MediaItem::Kind::Video)))));
}

void CreateVideoDialog::pickFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Add folder"), clipsFolder());
    if (folder.isEmpty())
        return;
    const QStringList videos = ClipPickList::videosIn(folder);
    if (videos.isEmpty())
        QMessageBox::information(
            this, tr("Add folder"),
            tr("There are no videos in:\n%1").arg(QDir::toNativeSeparators(folder)));
    m_clips->add(videos);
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
    if (!m_songs.contains(path)) {
        m_songs << path;
        listSongs();
    }
    if (m_song->findData(path) < 0)
        m_songFilter->setCurrentIndex(m_songFilter->findData(int(Songs::All)));
    m_song->setCurrentIndex(m_song->findData(path));
}

bool CreateVideoDialog::isFreeSong(const QString &path)
{
    static const QRegularExpression says(
        QStringLiteral(
            R"((?<![A-Za-z])NCS(?![A-Za-z])|no[ _-]?copyright|copyright[ _-]?free|royalty[ _-]?free)"),
        QRegularExpression::CaseInsensitiveOption);
    const QFileInfo file(path);
    return file.dir().dirName() == id(kFreeFolder) || says.match(file.fileName()).hasMatch();
}

void CreateVideoDialog::listSongs()
{
    const QString now = m_song->currentData().toString();
    const Songs filter = Songs(m_songFilter->currentData().toInt());
    {
        const QSignalBlocker quiet(m_song);
        m_song->clear();
        m_song->addItem(tr("No music"), QString());
        for (const QString &path : std::as_const(m_songs)) {
            const bool free = isFreeSong(path);
            if (filter != Songs::All && free != (filter == Songs::Free))
                continue;
            const QString name = QFileInfo(path).completeBaseName();
            m_song->addItem(free ? tr("%1 (copyright-free)").arg(name) : name, path);
            // The whole name: long ones are cut short in the list.
            m_song->setItemData(m_song->count() - 1, QFileInfo(path).fileName(), Qt::ToolTipRole);
        }
        const int kept = m_song->findData(now);
        m_song->setCurrentIndex(kept >= 0 ? kept : m_song->count() > 1 ? 1 : 0);
    }
    if (m_song->currentData().toString() != now)
        songChanged();
}

void CreateVideoDialog::songChanged()
{
    findWords();
    m_listen->setSong(m_song->currentData().toString());
    // A time in one song means nothing in another.
    m_songFrom->clear();
    m_songFrom->setEnabled(!m_song->currentData().toString().isEmpty());
}

std::optional<qint64> CreateVideoDialog::songFromMs() const
{
    const QString text = m_songFrom->text().trimmed();
    if (text.isEmpty())
        return -1;
    static const QRegularExpression time(
        QStringLiteral(R"(^(?:(\d{1,3}):)?(\d{1,4}(?:[.,]\d+)?)$)"));
    const QRegularExpressionMatch m = time.match(text);
    const double seconds = m.captured(2).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
    if (!m.hasMatch() || (m.hasCaptured(1) && seconds >= 60.0))
        return std::nullopt;
    return std::llround((m.captured(1).toInt() * 60 + seconds) * 1000.0);
}

void CreateVideoDialog::validate()
{
    const QString problem =
        m_clips->paths().isEmpty()    ? tr("Add the clips to make the video from.")
        : m_clips->chosen().isEmpty() ? tr("Tick the clips to make the video from.")
        : !songFromMs() ? tr("Write the song start as minutes and seconds, like 1:05, or leave it "
                             "empty.")
                        : QString();
    m_problem->setText(problem);
    m_problem->setVisible(!problem.isEmpty());
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(problem.isEmpty());
}

montageproject::Request CreateVideoDialog::request() const
{
    montageproject::Request r;
    r.files = m_clips->chosen();
    r.song = m_song->currentData().toString();
    r.facing = montageproject::Facing(m_facing->currentData().toInt());
    r.output.aspect = OutputSettings::Aspect(m_shape->currentData().toInt());
    const OutputSettings::Size size =
        OutputSettings::presets(r.output.aspect)[OutputSettings::defaultPresetIndex()];
    r.output.width = size.w;
    r.output.height = size.h;
    r.options.style = m_style->currentData().toString();
    r.options.lengthMs = m_length->currentData().toInt();
    r.options.songFromMs = songFromMs().value_or(-1);
    r.options.title = m_title->text();
    r.options.endTitle = m_endTitle->text();
    r.options.design = m_design->currentData().toString();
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
    m_clips->setChosen(r.files);
    if (r.song.isEmpty())
        m_song->setCurrentIndex(0);
    else if (QFileInfo::exists(r.song))
        selectSong(r.song);
    m_songFrom->clear();
    if (const qint64 ms = r.options.songFromMs;
        ms >= 0 && m_song->currentData().toString() == r.song) {
        const double s = double(ms % 60000) / 1000.0;
        m_songFrom->setText(QStringLiteral("%1:%2%3")
                                .arg(ms / 60000)
                                .arg(s < 10.0 ? QStringLiteral("0") : QString())
                                .arg(s));
    }
    pick(m_facing, int(r.facing));
    pick(m_shape, int(r.output.aspect));
    pick(m_style, r.options.style);
    pick(m_length, int(r.options.lengthMs));
    m_title->setText(r.options.title);
    m_endTitle->setText(r.options.endTitle);
    pick(m_design, r.options.design);
    m_words->setPlainText(r.words);
}
