#include "ClipPickList.h"

#include "DurationText.h"
#include "MediaText.h"
#include "MontageProject.h" // filmedAt
#include "Theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QListWidget>
#include <QLocale>
#include <QPainter>
#include <QPointer>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QThreadPool>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr QSize kPicture(128, 72);
constexpr int kPad = 6;
constexpr int kFoldersDown = 3;

enum Role {
    PathRole = Qt::UserRole,
    LengthRole,  // qint64 ms; invalid until the file is read
    DetailsRole, // "0:42 · 360° · 5.7K · 30 fps"
    FileRole,    // "14 Mar 2026 07:25 · 4.2 GB"
    PartsRole,   // QStringList: the later parts' files
    ErrorRole,
    ManualRole, // "Manual · 3 parts · 0:34"; empty: automatic
};

// The tick and the picture as any list draws them, then three lines: the
// name, what is in the file, and when it was filmed.
class RowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {0, std::max(kPicture.height(), 3 * QFontMetrics(option.font).height()) + 2 * kPad};
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        const QRect text = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget)
                               .adjusted(kPad, 0, -kPad, 0);
        opt.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, p, opt.widget);

        const theme::Colors &tc = theme::colors();
        const QFontMetrics fm(opt.font);
        const QString error = index.data(ErrorRole).toString();
        const bool taken = index.data(Qt::CheckStateRole).toInt() == Qt::Checked;
        p->save();
        p->setFont(opt.font);
        QRect line(text.left(), opt.rect.top() + (opt.rect.height() - 3 * fm.height()) / 2,
                   text.width(), fm.height());
        const auto draw = [&](const QString &s, const QColor &color, Qt::TextElideMode elide) {
            p->setPen(color);
            p->drawText(line, Qt::AlignLeft | Qt::AlignVCenter,
                        fm.elidedText(s, elide, line.width()));
            line.translate(0, fm.height());
        };
        draw(index.data(Qt::DisplayRole).toString(), taken ? tc.text : tc.textDim, Qt::ElideMiddle);
        if (error.isEmpty())
            draw(index.data(DetailsRole).toString(), tc.textDim, Qt::ElideRight);
        else
            draw(error, tc.error, Qt::ElideRight);
        if (const QString manual = index.data(ManualRole).toString(); !manual.isEmpty())
            draw(manual, tc.accent, Qt::ElideRight);
        else
            draw(index.data(FileRole).toString(), tc.textDim, Qt::ElideRight);
        p->restore();
    }
};

// `picture` in the row's frame, or `icon` in its middle while there is none.
QIcon framed(const QImage &picture, const QString &icon, qreal dpr)
{
    QPixmap out(kPicture * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(theme::colors().window);
    QPainter p(&out);
    const QRect frame(QPoint(0, 0), kPicture);
    if (!picture.isNull())
        p.drawImage(frame, picture);
    else {
        QRect at(0, 0, 24, 24);
        at.moveCenter(frame.center());
        theme::icon(icon).paint(&p, at);
    }
    p.end();
    // The same on a selected row: the style would tint it.
    QIcon shown(out);
    shown.addPixmap(out, QIcon::Selected);
    return shown;
}

void collect(const QString &folder, int down, QStringList &out)
{
    // A camera keeps its photos (.insp) among the videos.
    const auto isVideo = [](const QString &file) {
        return media::kindForPath(file) != MediaItem::Kind::Audio &&
               !file.endsWith(QLatin1String(".insp"), Qt::CaseInsensitive);
    };
    const QStringList files = media::filesInFolder(folder);
    std::copy_if(files.begin(), files.end(), std::back_inserter(out), isVideo);
    if (down <= 0)
        return;
    const auto folders = QDir(folder).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    for (const QFileInfo &f : folders)
        collect(f.absoluteFilePath(), down - 1, out);
}

} // namespace

QStringList ClipPickList::videosIn(const QString &folder)
{
    QStringList out;
    collect(folder, 0, out);
    if (out.isEmpty())
        collect(folder, kFoldersDown, out);
    return out;
}

ClipPickList::ClipPickList(ClipProbeFn probe, ThumbnailFn thumbnail, QWidget *parent)
    : QWidget(parent)
    , m_probe(std::move(probe))
    , m_thumbnail(std::move(thumbnail))
{
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("montageClips"));
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setUniformItemSizes(true);
    m_list->setIconSize(kPicture);
    m_list->setItemDelegate(new RowDelegate(m_list));
    m_list->setMinimumHeight(180);
    m_all = new QCheckBox(this);
    m_all->setObjectName(QStringLiteral("montageChooseAll"));
    m_all->setToolTip(tr("Tick every video, or none"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_all);
    layout->addWidget(m_list, 1);

    connect(m_all, &QCheckBox::clicked, this, [this] {
        bool every = true;
        for (int i = 0; i < m_list->count(); ++i)
            every = every && (m_list->item(i)->checkState() == Qt::Checked ||
                              !(m_list->item(i)->flags() & Qt::ItemIsUserCheckable));
        {
            const QSignalBlocker quiet(m_list);
            for (int i = 0; i < m_list->count(); ++i)
                if (QListWidgetItem *item = m_list->item(i);
                    item->flags() & Qt::ItemIsUserCheckable)
                    item->setCheckState(every ? Qt::Unchecked : Qt::Checked);
        }
        m_list->viewport()->update();
        updateSummary();
    });
    connect(m_list, &QListWidget::itemChanged, this, &ClipPickList::updateSummary);
    connect(m_list, &QListWidget::itemSelectionChanged, this, &ClipPickList::selectionChanged);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &ClipPickList::opened);
    updateSummary();
}

ClipPickList::~ClipPickList() { *m_live = false; }

int ClipPickList::rowOf(const QString &path) const
{
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->data(PathRole).toString() == path)
            return i;
    return -1;
}

void ClipPickList::add(const QStringList &paths)
{
    QStringList parts;
    for (int i = 0; i < m_list->count(); ++i)
        parts << m_list->item(i)->data(PartsRole).toStringList();
    QStringList fresh;
    {
        const QSignalBlocker quiet(m_list);
        for (const QString &path : paths) {
            const auto kind = media::kindForPath(path);
            if (kind != MediaItem::Kind::Clip360 && kind != MediaItem::Kind::Video)
                continue;
            const QFileInfo info(path);
            const QString file = info.absoluteFilePath();
            if (rowOf(file) >= 0 || parts.contains(file))
                continue;
            auto *item = new QListWidgetItem(info.fileName(), m_list);
            item->setData(PathRole, file);
            item->setToolTip(QDir::toNativeSeparators(file));
            item->setCheckState(Qt::Checked);
            item->setData(DetailsRole, tr("Reading…"));
            item->setIcon(framed({},
                                 kind == MediaItem::Kind::Video ? QStringLiteral("film")
                                                                : QStringLiteral("clapperboard"),
                                 devicePixelRatioF()));
            fresh << file;
        }
    }
    updateSummary();
    for (const QString &file : fresh)
        read(file);
}

namespace {
// Two at a time: more only makes a memory card seek.
QThreadPool *readers()
{
    static QThreadPool *pool = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(2);
        return p;
    }();
    return pool;
}
} // namespace

// Every picture first: each takes a fraction of the time the facts of a long
// recording do, and it's what one chooses by. Then the facts, short files
// before long ones, so that most rows are filled in soon.
void ClipPickList::read(const QString &path)
{
    readPicture(path);
    const int size = int(std::min<qint64>(QFileInfo(path).size() >> 20, 1 << 30));
    const QPointer<ClipPickList> self(this);
    readers()->start(
        [self, live = m_live, path, probe = m_probe] {
            if (!*live)
                return;
            Row row;
            if (const auto item = probeMedia(path, &row.error, probe)) {
                row.item = *item;
                row.mode = mediaMode(*item);
            } else if (row.error.isEmpty()) {
                row.error = tr("can't be read");
            }
            QMetaObject::invokeMethod(
                qApp,
                [self, path, row] {
                    if (self)
                        self->showRead(path, row);
                },
                Qt::QueuedConnection);
        },
        -size);
}

void ClipPickList::readPicture(const QString &path)
{
    if (!m_thumbnail)
        return;
    MediaItem item;
    item.path = path;
    item.kind = media::kindForPath(path).value_or(MediaItem::Kind::Video);
    const QPointer<ClipPickList> self(this);
    readers()->start(
        [self, live = m_live, item, size = kPicture * devicePixelRatioF(),
         thumbnail = m_thumbnail] {
            if (!*live)
                return;
            const QImage picture = thumbnail(item, size);
            QMetaObject::invokeMethod(
                qApp,
                [self, path = item.path, picture] {
                    if (self)
                        self->showPicture(path, picture);
                },
                Qt::QueuedConnection);
        },
        1);
}

void ClipPickList::showRead(const QString &path, const Row &row)
{
    const int at = rowOf(path);
    if (at < 0)
        return; // removed meanwhile
    // A later file of a recording is read as the whole recording: one row,
    // under its first file's name.
    const QString whole = row.error.isEmpty() ? QFileInfo(row.item.path).absoluteFilePath() : path;
    if (whole != path && rowOf(whole) >= 0) {
        {
            const QSignalBlocker quiet(m_list);
            delete m_list->takeItem(at);
        }
        updateSummary();
        return;
    }
    QListWidgetItem *item = m_list->item(at);
    {
        const QSignalBlocker quiet(m_list);
        const QFileInfo info(whole);
        if (whole != path) {
            item->setText(info.fileName());
            item->setData(PathRole, whole);
            item->setToolTip(QDir::toNativeSeparators(whole));
            readPicture(whole);
        }
        qint64 bytes = info.size();
        QStringList about;
        if (!row.error.isEmpty()) {
            item->setData(ErrorRole, row.error);
            item->setCheckState(Qt::Unchecked);
            item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
        } else {
            const MediaItem &m = row.item;
            m_items.insert(whole, m);
            QStringList parts;
            for (const QString &file : m.partFiles()) {
                const QFileInfo part(file);
                parts << part.absoluteFilePath();
                bytes += part.size();
            }
            item->setData(LengthRole, m.durationMs);
            item->setData(PartsRole, parts);
            QStringList details{durationText(m.durationMs),
                                m.kind == MediaItem::Kind::Clip360 ? tr("360°") : tr("Flat video")};
            if (const QString format = formatText(m, row.mode); !format.isEmpty())
                details << format;
            item->setData(DetailsRole, details.join(QStringLiteral(" · ")));
            if (!parts.isEmpty())
                about << tr("%1 files").arg(parts.size() + 1);
            // The recording is in the list whole.
            for (const QString &part : parts)
                if (const int i = rowOf(part); i >= 0)
                    delete m_list->takeItem(i);
        }
        about.prepend(locale().formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat));
        about.prepend(
            locale().toString(montageproject::filmedAt(whole), QStringLiteral("d MMM yyyy HH:mm")));
        item->setData(FileRole, about.join(QStringLiteral(" · ")));
    }
    m_list->viewport()->update();
    updateSummary();
    emit selectionChanged(); // the one selected may be known only now
}

std::optional<MediaItem> ClipPickList::current() const
{
    const QList<QListWidgetItem *> selected = m_list->selectedItems();
    if (selected.size() != 1)
        return std::nullopt;
    const auto it = m_items.constFind(selected.first()->data(PathRole).toString());
    return it == m_items.constEnd() ? std::nullopt : std::optional(*it);
}

ClipParts ClipPickList::partsOf(const QString &path) const
{
    return m_parts.value(QFileInfo(path).absoluteFilePath());
}

void ClipPickList::setParts(const QString &path, const ClipParts &parts)
{
    const QString file = QFileInfo(path).absoluteFilePath();
    m_parts.insert(file, parts);
    if (const int at = rowOf(file); at >= 0) {
        const QSignalBlocker quiet(m_list);
        m_list->item(at)->setData(ManualRole, parts.used()
                                                  ? tr("Manual · parts: %1 · %2")
                                                        .arg(parts.parts.size())
                                                        .arg(durationText(parts.lengthMs()))
                                                  : QString());
    }
    m_list->viewport()->update();
    updateSummary();
}

ClipPickList::Usable ClipPickList::usable() const
{
    Usable out;
    out.manual = true;
    for (int i = 0; i < m_list->count(); ++i) {
        const QListWidgetItem *item = m_list->item(i);
        if (item->checkState() != Qt::Checked)
            continue;
        const ClipParts parts = partsOf(item->data(PathRole).toString());
        out.lengthMs += parts.used() ? parts.lengthMs() : item->data(LengthRole).toLongLong();
        out.manual = out.manual && parts.used();
    }
    return out;
}

void ClipPickList::showPicture(const QString &path, const QImage &picture)
{
    const int at = rowOf(path);
    if (at < 0 || picture.isNull())
        return;
    const QSignalBlocker quiet(m_list);
    m_list->item(at)->setIcon(framed(picture, {}, devicePixelRatioF()));
    m_list->viewport()->update();
}

QStringList ClipPickList::paths() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); ++i)
        out << m_list->item(i)->data(PathRole).toString();
    return out;
}

QStringList ClipPickList::chosen() const
{
    QStringList out;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked)
            out << m_list->item(i)->data(PathRole).toString();
    return out;
}

void ClipPickList::setChosen(const QStringList &paths)
{
    add(paths);
    QStringList files;
    for (const QString &path : paths)
        files << QFileInfo(path).absoluteFilePath();
    {
        const QSignalBlocker quiet(m_list);
        for (int i = 0; i < m_list->count(); ++i)
            if (QListWidgetItem *item = m_list->item(i); item->flags() & Qt::ItemIsUserCheckable)
                item->setCheckState(
                    files.contains(item->data(PathRole).toString()) ? Qt::Checked : Qt::Unchecked);
    }
    m_list->viewport()->update();
    updateSummary();
}

void ClipPickList::removeSelected()
{
    {
        const QSignalBlocker quiet(m_list);
        qDeleteAll(m_list->selectedItems());
    }
    updateSummary();
    emit selectionChanged();
}

bool ClipPickList::hasSelection() const { return !m_list->selectedItems().isEmpty(); }

void ClipPickList::updateSummary()
{
    int taken = 0;
    const qint64 length = usable().lengthMs;
    bool reading = false;
    for (int i = 0; i < m_list->count(); ++i) {
        const QListWidgetItem *item = m_list->item(i);
        if (item->checkState() != Qt::Checked)
            continue;
        ++taken;
        reading = reading || !item->data(LengthRole).isValid();
    }
    const int all = m_list->count();
    m_all->setEnabled(all > 0);
    m_all->setCheckState(taken == 0     ? Qt::Unchecked
                         : taken == all ? Qt::Checked
                                        : Qt::PartiallyChecked);
    m_all->setText(
        all == 0 ? tr("No videos yet")
        : reading
            ? tr("%1 of %2 videos chosen · reading…").arg(taken).arg(all)
            : tr("%1 of %2 videos chosen · %3").arg(taken).arg(all).arg(durationText(length)));
    emit chosenChanged();
}
