#pragma once

#include "../core/MediaPool.h"
#include "../core/Montage.h"

#include <QDialog>
#include <QImage>

#include <functional>
#include <memory>

class ClipPartsBar;
class ClipPartsView;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

// Which of a clip Create video uses: whatever the style finds in it, or only
// the parts in the list. The parts are kept while it is the former, for
// changing one's mind.
struct ClipParts {
    bool manual = false;
    QList<montage::Source::Part> parts;

    bool used() const { return manual && !parts.isEmpty(); }
    qint64 lengthMs() const;
};

// Watching a clip and marking the parts of it to use, each from any moment to
// any other: with the buttons or I and O as it plays, or by typing the times
// into the list. In a 360 clip dragging the picture looks around, and a part is
// shown looking where one did at its start and its end; without having looked
// around, where the style does.
class ClipPartsDialog : public QDialog {
    Q_OBJECT

public:
    // The picture at a moment of the clip: a flat video's, or a 360 clip's
    // whole sphere (equirectangular, RGBA8888). Null: can't be read.
    using Frames = std::function<QImage(qint64 ms)>;
    // Opens the clip. Called, as what it returns, on a thread of the dialog's.
    using Open = std::function<Frames()>;

    ClipPartsDialog(const MediaItem &clip, const ClipParts &parts, Open open,
                    QWidget *parent = nullptr);
    ~ClipPartsDialog() override;

    ClipParts parts() const;
    // How the app reads one: from the camera's small preview file where there
    // is one, which plays smoothly even off a memory card.
    static Open reader(const MediaItem &clip);

    // "1:05.5" in ms, also "65.5" and "1:02:03"; -1 when it isn't a time.
    static qint64 timeOf(const QString &text);

    // Goes to a moment of the clip.
    void goTo(qint64 ms);
    qint64 positionMs() const { return m_atMs; }

private:
    struct Shared;
    void play(bool on);
    void markStart();
    void markEnd();
    void addPart(const montage::Source::Part &part);
    void removePart();
    montage::Source::Part::Look look() const;
    void lookAt(const montage::Source::Part::Look &look);
    void edited(QTreeWidgetItem *row, int column);
    void showRow(QTreeWidgetItem *row, const montage::Source::Part &part);
    void showPicture();
    void refresh();

    const qint64 m_durationMs;
    qint64 m_atMs = 0;
    qint64 m_startMs = -1; // marked, its end not yet
    montage::Source::Part::Look m_startLook;
    const bool m_sphere;
    bool m_turned = false; // looked around
    bool m_playing = false;
    QString m_note; // what was wrong with the last mark
    std::unique_ptr<Shared> m_shared;
    ClipPartsView *m_view = nullptr;
    ClipPartsBar *m_bar = nullptr;
    QLabel *m_time = nullptr;
    QLabel *m_summary = nullptr;
    QPushButton *m_play = nullptr;
    QComboBox *m_speed = nullptr;
    QPushButton *m_start = nullptr;
    QPushButton *m_end = nullptr;
    QPushButton *m_remove = nullptr;
    QRadioButton *m_auto = nullptr;
    QRadioButton *m_manual = nullptr;
    QTreeWidget *m_list = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};
