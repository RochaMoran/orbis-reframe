#include "CreateVideoDialog.h"

#include "DesignPreview.h"
#include "DoubleClickToAddList.h"
#include "DurationText.h"
#include "InfoTip.h"
#include "LyricsSyncDialog.h"
#include "SongPreview.h"
#include "Theme.h"
#include "TitleDesign.h"

#include "../core/MediaPool.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
// The window opens this big, or as big as the screen lets it.
constexpr QSize kOpening(1250, 760);
constexpr int kSideWidth = 335; // the videos' and the music's columns; the style takes the rest
constexpr QSize kStyleTile(130, 73);

// What the song filter shows.
enum class Songs {
    All,
    Free,
    Other
};

QString id(const char *text) { return QString::fromLatin1(text); }

// (Rich text breaks into lines; plain text would run across the screen.)
QString explained(const QString &name, const QString &what)
{
    return QStringLiteral("<p><b>%1</b><br>%2</p>").arg(name.toHtmlEscaped(), what.toHtmlEscaped());
}

// A list's entry with what it is, for when the pointer rests on it.
void addExplained(QComboBox *box, const QString &name, const QString &data, const QString &what)
{
    box->addItem(name, data);
    box->setItemData(box->count() - 1, explained(name, what), Qt::ToolTipRole);
}
// The box itself explains the entry it is on.
QLabel *headingOf(const QString &text, QWidget *parent)
{
    auto *heading = new QLabel(text, parent);
    heading->setObjectName(QStringLiteral("createVideoHeading"));
    return heading;
}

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
    auto *pick = new QPushButton(tr("Choose &parts…"), this);
    pick->setObjectName(QStringLiteral("montageParts"));
    pick->setAutoDefault(false);
    pick->setEnabled(false);
    pick->setToolTip(tr("Click a video first. Watch it and mark the parts to use, of any length, "
                        "or leave it to the style (double-click a video does the same)"));
    connect(pick, &QPushButton::clicked, this, &CreateVideoDialog::pickParts);
    connect(m_clips, &ClipPickList::opened, this, &CreateVideoDialog::pickParts);
    connect(m_clips, &ClipPickList::selectionChanged, this, [this, remove, pick] {
        remove->setEnabled(m_clips->hasSelection());
        pick->setEnabled(m_clips->current().has_value());
    });
    m_partsNote = new QLabel(this);
    m_partsNote->setObjectName(QStringLiteral("dialogHint"));
    m_partsNote->setWordWrap(true);
    connect(m_clips, &ClipPickList::chosenChanged, this, &CreateVideoDialog::showPartsNote);
    auto *clipButtons = new QHBoxLayout;
    clipButtons->addWidget(add);
    clipButtons->addWidget(addFolder);
    clipButtons->addWidget(remove);
    clipButtons->addStretch(1);
    clipButtons->addWidget(pick);

    m_group = new QComboBox(this);
    m_group->setObjectName(QStringLiteral("montageGroup"));
    m_group->setAccessibleName(tr("Kind of style"));
    m_group->setToolTip(tr("Which styles the list shows"));
    using Group = montage::Group;
    m_group->addItem(tr("All styles"), -1);
    m_group->addItem(tr("Action"), int(Group::Action));
    m_group->addItem(tr("Business and marketing"), int(Group::Business));
    m_group->addItem(tr("Trips and memories"), int(Group::Memories));
    m_group->addItem(tr("Parties and lights"), int(Group::Parties));
    m_group->addItem(tr("Text and lyrics"), int(Group::Words));
    m_group->addItem(tr("Training"), int(Group::Training));
    m_group->addItem(tr("Swimming"), int(Group::Water));

    // Each style by a picture: its name in its own text design and colours.
    m_style = new QListWidget(this);
    m_style->setObjectName(QStringLiteral("montageStyle"));
    m_style->setAccessibleName(tr("Style"));
    m_style->setViewMode(QListView::IconMode);
    m_style->setMovement(QListView::Static);
    m_style->setResizeMode(QListView::Adjust);
    m_style->setDragDropMode(QAbstractItemView::NoDragDrop);
    m_style->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_style->setItemDelegate(new TileDelegate(m_style));
    m_style->setSpacing(4);
    m_style->setIconSize(kStyleTile);
    m_style->setMinimumSize(2 * (kStyleTile.width() + 16) + 24, 200);
    for (const montage::Style &s : montage::styles()) {
        auto *item = new QListWidgetItem(
            DesignPreview::still(s.design, s.name, s.look, kStyleTile, devicePixelRatioF()), s.name,
            m_style);
        item->setData(Qt::UserRole, s.id);
        item->setToolTip(explained(s.name, s.toolTip));
    }
    m_style->setCurrentRow(0);
    m_styleHint = new QLabel(this);
    m_styleHint->setObjectName(QStringLiteral("dialogHint"));
    m_styleHint->setWordWrap(true);

    m_song = new QComboBox(this);
    m_song->setObjectName(QStringLiteral("montageSong"));
    m_song->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_song->setMinimumContentsLength(16);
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
    songRow->addWidget(m_song, 1);
    songRow->addWidget(browse);

    m_songFrom = new QLineEdit(this);
    m_songFrom->setObjectName(QStringLiteral("montageSongFrom"));
    m_songFrom->setPlaceholderText(tr("Automatic, or a time like 1:05"));
    m_songFrom->setToolTip(tr("Which part of the song the video starts with. Automatic picks a "
                              "place where the music gets going."));
    connect(m_songFrom, &QLineEdit::textChanged, this, &CreateVideoDialog::validate);

    m_listen = new SongPreview([this] { return request().options; }, this);
    connect(m_listen, &SongPreview::startPicked, this,
            [this](qint64 ms) { m_songFrom->setText(SongPreview::asTime(ms, true)); });
    connect(m_songFrom, &QLineEdit::textChanged, m_listen, &SongPreview::startChanged);

    m_length = new QComboBox(this);
    m_length->setObjectName(QStringLiteral("montageLength"));
    for (int s : {15, 20, 30, 45, 60, 75, 90})
        m_length->addItem(tr("%1 seconds").arg(s), s * 1000);
    for (int m : {2, 3})
        m_length->addItem(tr("%1 minutes").arg(m), m * 60000);
    m_length->setCurrentIndex(m_length->findData(30000));
    connect(m_length, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::showPartsNote);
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
    m_preview->setMinimumHeight(96);
    connect(m_design, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::showDesign);
    connect(m_title, &QLineEdit::textChanged, this, &CreateVideoDialog::showDesign);

    m_words = new QPlainTextEdit(this);
    m_words->setObjectName(QStringLiteral("montageWords"));
    m_words->setFixedHeight(84);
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

    m_syncRow = new QWidget(this);
    auto *syncLayout = new QHBoxLayout(m_syncRow);
    syncLayout->setContentsMargins(0, 0, 0, 0);
    m_syncNote = new QLabel(this);
    m_syncNote->setObjectName(QStringLiteral("dialogHint"));
    m_syncNote->setWordWrap(true);
    auto *sync = new QPushButton(tr("Match to the &song…"), this);
    sync->setObjectName(QStringLiteral("montageSyncWords"));
    sync->setAutoDefault(false);
    sync->setToolTip(tr("Play the song and mark where each line starts"));
    connect(sync, &QPushButton::clicked, this, &CreateVideoDialog::syncWords);
    syncLayout->addWidget(m_syncNote, 1);
    syncLayout->addWidget(sync, 0, Qt::AlignTop);
    connect(m_words, &QPlainTextEdit::textChanged, this, &CreateVideoDialog::showWordsNote);
    m_wordsLook = new QComboBox(this);
    m_wordsLook->setObjectName(QStringLiteral("montageWordsLook"));
    using Look = montage::Options::WordsLook;
    m_wordsLook->addItem(tr("The style's"), int(Look::Auto));
    m_wordsLook->addItem(tr("Small, a line near the foot"), int(Look::Small));
    m_wordsLook->addItem(tr("Large words"), int(Look::Large));

    m_problem = new QLabel(this);
    m_problem->setObjectName(QStringLiteral("montageProblem"));
    m_problem->setWordWrap(true);
    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("&Create"));
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Three parts side by side, in the order they are decided: the videos, the
    // style and its text, the music and how long. What a first video doesn't
    // need is under each part's "More options".
    const auto formOf = [this](QWidget *of) {
        auto *form = new QFormLayout(of);
        form->setContentsMargins(0, 0, 0, 0);
        form->setHorizontalSpacing(12);
        form->setVerticalSpacing(9);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        return form;
    };
    const auto column = [this] {
        auto *of = new QWidget(this);
        auto *c = new QVBoxLayout(of);
        c->setContentsMargins(0, 0, 0, 0);
        c->setSpacing(10);
        return c;
    };

    auto *videos = column();
    auto *videosHeading = new QHBoxLayout;
    videosHeading->addWidget(headingOf(tr("Videos"), this));
    videosHeading->addWidget(
        infotip::make(this, tr("Makes a short video from several clips, cut to a song, as a new "
                               "project you can change in every detail. Your clips and the project "
                               "that is open stay as they are.")));
    videosHeading->addStretch(1);
    videos->addLayout(videosHeading);
    videos->addWidget(m_clips, 1);
    videos->addWidget(m_partsNote);
    videos->addLayout(clipButtons);

    auto *style = column();
    auto *styleHeading = new QHBoxLayout;
    styleHeading->addWidget(headingOf(tr("Style"), this));
    styleHeading->addStretch(1);
    styleHeading->addWidget(m_group);
    style->addLayout(styleHeading);
    style->addWidget(m_style, 1);
    style->addWidget(m_styleHint);
    style->addWidget(m_preview);
    auto *text = new QWidget(this);
    m_textForm = formOf(text);
    m_textForm->addRow(tr("&Title"), m_title);
    m_textForm->addRow(m_wordsLabel, m_wordsRow);
    m_textForm->addRow(QString(), m_syncRow);
    m_moreText = moreButton(QStringLiteral("montageMoreText"));
    m_textForm->addRow(m_moreText);
    m_textForm->addRow(tr("&End title"), m_endTitle);
    m_textForm->addRow(tr("Text &design"), m_design);
    m_textForm->addRow(tr("Lyrics loo&k"), m_wordsLook);
    style->addWidget(text);

    auto *music = column();
    music->addWidget(headingOf(tr("Music"), this));
    music->addWidget(m_songFilter);
    music->addLayout(songRow);
    music->addWidget(m_listen);
    music->addSpacing(12);
    auto *length = new QWidget(this);
    m_lengthForm = formOf(length);
    m_lengthForm->addRow(tr("&Length"), m_length);
    m_lengthForm->addRow(tr("S&hape"), m_shape);
    m_moreLength = moreButton(QStringLiteral("montageMoreLength"));
    m_lengthForm->addRow(m_moreLength);
    m_lengthForm->addRow(tr("Song sta&rt"), m_songFrom);
    m_lengthForm->addRow(tr("&Camera"), m_facing);
    music->addWidget(length);
    music->addStretch(1);

    const auto rule = [this] {
        auto *line = new QFrame(this);
        line->setObjectName(QStringLiteral("createVideoRule"));
        line->setFixedWidth(1);
        return line;
    };
    auto *parts = new QHBoxLayout;
    parts->setSpacing(20);
    videos->parentWidget()->setFixedWidth(kSideWidth);
    music->parentWidget()->setFixedWidth(kSideWidth);
    parts->addWidget(videos->parentWidget());
    parts->addWidget(rule());
    parts->addWidget(style->parentWidget(), 1);
    parts->addWidget(rule());
    parts->addWidget(music->parentWidget());
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(m_problem, 1);
    bottom->addWidget(m_buttons);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(16);
    layout->addLayout(parts, 1);
    layout->addLayout(bottom);
    resize(kOpening.boundedTo(screen()->availableSize() * 0.9));

    connect(m_style, &QListWidget::currentRowChanged, this, &CreateVideoDialog::styleChanged);
    connect(m_group, &QComboBox::currentIndexChanged, this, &CreateVideoDialog::listStyles);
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

// The styles of the kind picked. One left out is no longer the one picked.
void CreateVideoDialog::listStyles()
{
    const int group = m_group->currentData().toInt();
    int first = -1;
    for (int i = 0; i < m_style->count(); ++i) {
        const montage::Style *s =
            montage::findStyle(m_style->item(i)->data(Qt::UserRole).toString());
        const bool shown = group < 0 || (s && int(s->group) == group);
        m_style->setRowHidden(i, !shown);
        if (shown && first < 0)
            first = i;
    }
    if (m_style->currentRow() < 0 || m_style->isRowHidden(m_style->currentRow()))
        m_style->setCurrentRow(first);
    m_style->scrollToItem(m_style->currentItem());
}

void CreateVideoDialog::styleChanged()
{
    if (const montage::Style *s = montage::findStyle(styleId())) {
        m_styleHint->setText(s->toolTip);
        const bool lines = s->words == montage::Style::Words::Lines;
        const bool rush = s->words == montage::Style::Words::Rush;
        const bool routine = s->order == montage::Style::Order::Routine;
        m_wordsLabel->setText(routine ? tr("Rou&tine") : lines ? tr("Te&xt") : tr("Lyri&cs"));
        m_words->setPlaceholderText(
            routine ? tr("One line for each exercise, in the order of the clips above:\n"
                         "Squat 4x12\nBench press 4x10\nDeadlift 3x8")
            : !s->wordsHint.isEmpty() ? s->wordsHint
            : lines                   ? tr("One line for each place this style shows text.")
            : rush ? tr("Words to show between the shots, one at a time, after the title's.")
                   : tr("Paste the song's words, then match them to the song so that they come "
                        "as they are sung. An .lrc or .srt file has the times already."));
        m_wordsLook->setItemText(0, s->wordsLead ? tr("The style's: large words")
                                                 : tr("The style's: small"));
        m_title->setPlaceholderText(!s->titleHint.isEmpty() ? s->titleHint
                                    : s->yearTitle          ? tr("The year, if left empty")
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
    showMore();
}

QString CreateVideoDialog::styleId() const
{
    const QListWidgetItem *item = m_style->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

QToolButton *CreateVideoDialog::moreButton(const QString &name)
{
    auto *more = new QToolButton(this);
    more->setObjectName(name);
    more->setProperty("settingsPart", "more");
    more->setText(tr("More options"));
    more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    more->setIconSize(QSize(12, 12));
    connect(more, &QToolButton::clicked, this, [this, more] {
        more->setProperty("open", !more->property("open").toBool());
        showMore();
    });
    return more;
}

// The rows that show: the usual ones, and the others where "More options" is
// open. The words also for a style that is about them.
void CreateVideoDialog::showMore()
{
    const auto isOpen = [](QToolButton *more) {
        const bool open = more->property("open").toBool();
        more->setIcon(
            theme::icon(open ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right")));
        return open;
    };
    const bool text = isOpen(m_moreText), length = isOpen(m_moreLength);
    const montage::Style *s = montage::findStyle(styleId());
    m_textForm->setRowVisible(m_wordsRow, text || (s && s->words != montage::Style::Words::Single));
    m_textForm->setRowVisible(m_endTitle, text);
    m_textForm->setRowVisible(m_design, text);
    m_textForm->setRowVisible(m_wordsLook, text && sings());
    showWordsNote();
    m_lengthForm->setRowVisible(m_songFrom, length);
    m_lengthForm->setRowVisible(m_facing, length);
}

void CreateVideoDialog::showDesign()
{
    QString design = m_design->currentData().toString();
    if (const montage::Style *s = montage::findStyle(styleId()); s && design.isEmpty())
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

bool CreateVideoDialog::sings() const
{
    using Words = montage::Style::Words;
    const montage::Style *s = montage::findStyle(styleId());
    return s && s->words != Words::Lines && s->words != Words::Rush;
}

void CreateVideoDialog::showWordsNote()
{
    const lyrics::Lyrics words = lyrics::parse(m_words->toPlainText());
    m_syncNote->setText(words.timed ? tr("These lyrics have their times.")
                                    : tr("These lyrics have no times yet, so they won't match "
                                         "what is sung."));
    m_textForm->setRowVisible(m_syncRow, sings() && !words.words.isEmpty() &&
                                             !m_song->currentData().toString().isEmpty() &&
                                             m_textForm->isRowVisible(m_wordsRow));
}

void CreateVideoDialog::syncWords()
{
    m_listen->stop();
    const QString song = m_song->currentData().toString();
    const QString before = m_words->toPlainText();
    LyricsSyncDialog dlg(song, before, request().options, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QString timed = dlg.words();
    m_words->setPlainText(timed);
    // For the next video to this song (findWords). A file that says something
    // else is the user's own and stays.
    const QFileInfo at(song);
    const QString path =
        at.absolutePath() + QLatin1Char('/') + at.completeBaseName() + QStringLiteral(".lrc");
    if (QFileInfo::exists(path) && textOf(path).trimmed() != before.trimmed())
        return;
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(timed.toUtf8());
        file.commit();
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
    showWordsNote();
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

void CreateVideoDialog::pickParts()
{
    const std::optional<MediaItem> clip = m_clips->current();
    if (!clip)
        return;
    m_listen->stop();
    ClipPartsDialog dialog(*clip, m_clips->partsOf(clip->path), ClipPartsDialog::reader(*clip),
                           this);
    if (dialog.exec() == QDialog::Accepted)
        m_clips->setParts(clip->path, dialog.parts());
}

// What becomes of the parts picked by hand, where the length chosen doesn't
// suit them.
void CreateVideoDialog::showPartsNote()
{
    if (!m_length)
        return; // still being made
    qint64 whole = 0;
    for (const QString &file : m_clips->chosen())
        if (const ClipParts parts = m_clips->partsOf(file); parts.used())
            for (const montage::Source::Part &p : parts.parts)
                whole += p.whole ? p.toMs - p.fromMs : 0;
    const qint64 length = m_length->currentData().toLongLong();
    const ClipPickList::Usable usable = m_clips->usable();
    QString note;
    if (whole > length)
        note = tr("The parts to use whole last %1, more than the video: choose a longer video, or "
                  "some will be cut.")
                   .arg(durationText(whole));
    else if (usable.manual && usable.lengthMs > 0 && usable.lengthMs < length)
        note = tr("The parts you marked last %1, less than the video: some will be seen twice.")
                   .arg(durationText(usable.lengthMs));
    m_partsNote->setText(note);
    m_partsNote->setVisible(!note.isEmpty());
}

void CreateVideoDialog::validate()
{
    const QString problem =
        m_clips->paths().isEmpty()    ? tr("Add the clips to make the video from.")
        : m_clips->chosen().isEmpty() ? tr("Tick the clips to make the video from.")
        : !songFromMs() ? tr("Write the song start as minutes and seconds, like 1:05, or leave it "
                             "empty.")
                        : QString();
    if (!songFromMs() && !m_moreLength->property("open").toBool()) {
        m_moreLength->setProperty("open", true);
        showMore();
    }
    m_problem->setText(problem);
    m_problem->setVisible(!problem.isEmpty());
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(problem.isEmpty());
}

montageproject::Request CreateVideoDialog::request() const
{
    montageproject::Request r;
    r.files = m_clips->chosen();
    for (const QString &file : r.files)
        if (const ClipParts parts = m_clips->partsOf(file); parts.used())
            r.parts.insert(file, parts.parts);
    r.song = m_song->currentData().toString();
    r.facing = montageproject::Facing(m_facing->currentData().toInt());
    r.output.aspect = OutputSettings::Aspect(m_shape->currentData().toInt());
    const OutputSettings::Size size =
        OutputSettings::presets(r.output.aspect)[OutputSettings::defaultPresetIndex()];
    r.output.width = size.w;
    r.output.height = size.h;
    r.options.style = styleId();
    r.options.lengthMs = m_length->currentData().toInt();
    r.options.songFromMs = songFromMs().value_or(-1);
    r.options.title = m_title->text();
    r.options.endTitle = m_endTitle->text();
    r.options.design = m_design->currentData().toString();
    r.options.wordsLook = montage::Options::WordsLook(m_wordsLook->currentData().toInt());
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
    for (auto it = r.parts.begin(); it != r.parts.end(); ++it)
        m_clips->setParts(it.key(), {true, it.value()});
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
    m_group->setCurrentIndex(0);
    for (int i = 0; i < m_style->count(); ++i)
        if (m_style->item(i)->data(Qt::UserRole).toString() == r.options.style)
            m_style->setCurrentRow(i);
    pick(m_length, int(r.options.lengthMs));
    m_title->setText(r.options.title);
    m_endTitle->setText(r.options.endTitle);
    pick(m_design, r.options.design);
    pick(m_wordsLook, int(r.options.wordsLook));
    m_words->setPlainText(r.words);
    // Nothing that was set stays out of sight.
    if (!r.options.endTitle.isEmpty() || !r.options.design.isEmpty() || !r.words.isEmpty() ||
        r.options.wordsLook != montage::Options::WordsLook::Auto)
        m_moreText->setProperty("open", true);
    if (r.options.songFromMs >= 0 || r.facing != montageproject::Facing::Auto)
        m_moreLength->setProperty("open", true);
    showMore();
}
