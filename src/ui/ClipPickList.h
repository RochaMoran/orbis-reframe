#pragma once

#include <QHash>
#include <QImage>
#include <QStringList>
#include <QWidget>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

#include "ClipPartsDialog.h" // ClipParts
#include "MediaProbe.h"      // ClipProbeFn

class QCheckBox;
class QListWidget;
class QListWidgetItem;

// Videos to choose from: each with its picture, length, format, date and
// size, and a tick for the ones taken. The files are read on worker threads,
// so a whole card's worth can be listed at once; a row fills in as its file
// is read. A file that can't be read says why and can't be ticked.
class ClipPickList : public QWidget {
    Q_OBJECT

public:
    using ThumbnailFn = std::function<QImage(const MediaItem &, const QSize &)>;

    // `probe` as probeMedia takes it; `thumbnail` (worker threads) makes a
    // file's picture, empty: none are shown.
    ClipPickList(ClipProbeFn probe, ThumbnailFn thumbnail, QWidget *parent = nullptr);
    ~ClipPickList() override;

    // Lists the videos among `paths`, ticked. Files already there, and later
    // parts of a recording that is there whole, are left out.
    void add(const QStringList &paths);
    // The videos in `folder`; when it has none itself, those in the folders
    // up to three below it (a camera's card keeps them in DCIM/Camera01).
    static QStringList videosIn(const QString &folder);

    QStringList paths() const;  // every file listed
    QStringList chosen() const; // the ticked ones, in the list's order
    // Ticks these and no others; ones not listed are added.
    void setChosen(const QStringList &paths);

    void removeSelected();
    bool hasSelection() const;

    // The one video selected, once it is read; null: none, or several.
    std::optional<MediaItem> current() const;
    // Which parts of a listed video are used.
    ClipParts partsOf(const QString &path) const;
    void setParts(const QString &path, const ClipParts &parts);
    // Of the ticked ones, how long what may be used of them is, and whether
    // all of it was picked by hand.
    struct Usable {
        qint64 lengthMs = 0;
        bool manual = false;
    };
    Usable usable() const;

signals:
    void chosenChanged();
    void selectionChanged();
    // A video was double-clicked.
    void opened();

private:
    struct Row {
        MediaItem item;
        QString mode;
        QString error;
    };

    int rowOf(const QString &path) const;
    void read(const QString &path);
    void readPicture(const QString &path);
    void showRead(const QString &path, const Row &row);
    void showPicture(const QString &path, const QImage &picture);
    void updateSummary();

    ClipProbeFn m_probe;
    ThumbnailFn m_thumbnail;
    QListWidget *m_list = nullptr;
    QCheckBox *m_all = nullptr;
    QHash<QString, MediaItem> m_items; // by path, as they were read
    QHash<QString, ClipParts> m_parts;
    // Cleared when the list goes: reads still waiting are skipped then.
    std::shared_ptr<std::atomic<bool>> m_live = std::make_shared<std::atomic<bool>>(true);
};
