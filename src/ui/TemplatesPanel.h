#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include "DoubleClickToAddList.h"

class QComboBox;
class QPushButton;
class QScrollArea;

// The left sidebar's Templates tab: whole templates, and the camera moves they
// are made from, as tiles that play while the mouse is over them. A
// double-click (Enter) puts one on the clip at the playhead.
class TemplatesPanel : public QWidget {
    Q_OBJECT

public:
    explicit TemplatesPanel(QWidget *parent = nullptr);

    // Whether a video was made that Another version can make again.
    void setVersionAvailable(bool on);

signals:
    // Apply the template or move `id` names (templates::), its move's length
    // times `lengthFactor` (the Pace picked).
    void applyRequested(const QString &id, double lengthFactor);
    // Create video…, and the last one made again with other moments.
    void createVideoRequested();
    void anotherVersionRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    static constexpr QSize kTileSize{128, 72};
    // Play `item`'s tile (null: none), the one playing before back at rest.
    void preview(QListWidgetItem *item);
    void stepPreview();
    bool pointerOnPreview() const;
    // Each list as tall as its tiles, in the page's width.
    void fitLists();

    QPushButton *m_again = nullptr;
    QComboBox *m_pace = nullptr;
    DoubleClickToAddList *m_templates = nullptr;
    DoubleClickToAddList *m_moves = nullptr;
    QScrollArea *m_scroll = nullptr;
    QListWidgetItem *m_previewItem = nullptr;
    QTimer m_previewTimer;
    QElapsedTimer m_previewClock;
};
