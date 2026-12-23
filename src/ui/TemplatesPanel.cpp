#include "TemplatesPanel.h"

#include "TemplatePreview.h"

#include <QAction>
#include <QComboBox>
#include <QCursor>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

namespace {

constexpr int kIdRole = Qt::UserRole;
constexpr qint64 kPreviewGapMs = 600; // held at the end before it plays again

std::optional<TemplatePreview> previewOf(const QListWidgetItem *item)
{
    const QString id = item ? item->data(kIdRole).toString() : QString();
    if (const templates::Template *t = templates::find(id))
        return TemplatePreview(*t);
    if (const templates::Move *m = templates::findMove(id))
        return TemplatePreview(*m);
    return std::nullopt;
}

} // namespace

TemplatesPanel::TemplatesPanel(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("templatesPanel"));
    setAttribute(Qt::WA_StyledBackground);

    auto *videoHeading = new QLabel(tr("Create video"), this);
    videoHeading->setObjectName(QStringLiteral("sidebarPageTitle"));
    auto *videoHint = new QLabel(tr("Pick several clips and a song: a whole video cut to the "
                                    "music, as a new project."),
                                 this);
    videoHint->setObjectName(QStringLiteral("templatesHint"));
    videoHint->setWordWrap(true);
    auto *videoRow = new QWidget(this);
    auto *videoLayout = new QHBoxLayout(videoRow);
    videoLayout->setContentsMargins(12, 0, 12, 8);
    auto *create = new QPushButton(tr("Create video…"), videoRow);
    create->setObjectName(QStringLiteral("templatesCreateVideo"));
    m_again = new QPushButton(tr("Another version"), videoRow);
    m_again->setObjectName(QStringLiteral("templatesAnotherVersion"));
    m_again->setToolTip(tr("Make the last video again as another project, with other moments"));
    m_again->setEnabled(false);
    videoLayout->addWidget(create, 1);
    videoLayout->addWidget(m_again, 1);
    connect(create, &QPushButton::clicked, this, &TemplatesPanel::createVideoRequested);
    connect(m_again, &QPushButton::clicked, this, &TemplatesPanel::anotherVersionRequested);

    auto *heading = new QLabel(tr("Templates for one clip"), this);
    heading->setObjectName(QStringLiteral("sidebarPageTitle"));
    auto *hint = new QLabel(tr("Aim the view, then double-click a template to put it on the clip "
                               "at the playhead. It makes ordinary keyframes and settings you can "
                               "change; Undo takes all of it back."),
                            this);
    hint->setObjectName(QStringLiteral("templatesHint"));
    hint->setWordWrap(true);

    auto *paceRow = new QWidget(this);
    auto *paceLayout = new QHBoxLayout(paceRow);
    paceLayout->setContentsMargins(12, 0, 12, 8);
    auto *paceLabel = new QLabel(tr("Pace"), paceRow);
    m_pace = new QComboBox(paceRow);
    m_pace->setObjectName(QStringLiteral("templatePace"));
    m_pace->addItem(tr("Slow"), 1.6);
    m_pace->addItem(tr("Normal"), 1.0);
    m_pace->addItem(tr("Fast"), 0.65);
    m_pace->setCurrentIndex(1);
    m_pace->setToolTip(tr("How long the camera move of the next template you add takes."));
    paceLabel->setBuddy(m_pace);
    paceLayout->addWidget(paceLabel);
    paceLayout->addWidget(m_pace, 1);

    m_templates = new DoubleClickToAddList(this);
    m_templates->setObjectName(QStringLiteral("templateList"));
    for (const templates::Template &t : templates::all()) {
        auto *item = new QListWidgetItem(t.name, m_templates);
        item->setData(kIdRole, t.id);
        item->setToolTip(t.toolTip);
    }
    auto *movesHeading = new QLabel(tr("Camera moves"), this);
    movesHeading->setObjectName(QStringLiteral("sidebarPageTitle"));
    m_moves = new DoubleClickToAddList(this);
    m_moves->setObjectName(QStringLiteral("moveList"));
    for (const templates::Move &m : templates::moves()) {
        auto *item = new QListWidgetItem(m.name, m_moves);
        item->setData(kIdRole, m.id);
        item->setToolTip(m.toolTip);
    }

    m_previewTimer.setInterval(33);
    connect(&m_previewTimer, &QTimer::timeout, this, &TemplatesPanel::stepPreview);
    for (DoubleClickToAddList *l : {m_templates, m_moves}) {
        l->setViewMode(QListView::IconMode);
        l->setMovement(QListView::Static);
        l->setResizeMode(QListView::Adjust);
        l->setWrapping(true);
        l->setSpacing(6);
        l->setDragDropMode(QAbstractItemView::NoDragDrop);
        l->setSelectionMode(QAbstractItemView::SingleSelection);
        l->setFrameShape(QFrame::NoFrame);
        l->setIconSize(kTileSize);
        // Both groups in one scrolling page: each list as tall as its tiles.
        l->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        l->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        l->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        for (int i = 0; i < l->count(); ++i)
            if (const auto p = previewOf(l->item(i)))
                l->item(i)->setIcon(
                    QPixmap::fromImage(p->render(p->posterMs(), kTileSize, devicePixelRatioF())));
        l->setCurrentRow(0);

        const auto apply = [this, l] {
            if (const QListWidgetItem *item = l->currentItem())
                emit applyRequested(item->data(kIdRole).toString(),
                                    m_pace->currentData().toDouble());
        };
        connect(l, &QListWidget::itemDoubleClicked, this, [apply] { apply(); });
        connect(l, &DoubleClickToAddList::activationKeyPressed, this, apply);
        auto *action = new QAction(tr("&Apply to the clip at the playhead"), l);
        action->setObjectName(l == m_templates ? QStringLiteral("templateApplyAction")
                                               : QStringLiteral("moveApplyAction"));
        connect(action, &QAction::triggered, this, apply);
        l->addAction(action);
        l->setContextMenuPolicy(Qt::ActionsContextMenu);

        l->viewport()->setMouseTracking(true);
        l->viewport()->installEventFilter(this);
        connect(l, &QListWidget::itemEntered, this, &TemplatesPanel::preview);
    }

    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("templatesPage"));
    auto *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->setSpacing(0);
    pageLayout->addWidget(m_templates);
    pageLayout->addWidget(movesHeading);
    pageLayout->addWidget(m_moves);
    pageLayout->addStretch(1);
    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("templatesScroll"));
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setWidget(page);
    m_scroll->viewport()->installEventFilter(this);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(videoHeading);
    layout->addWidget(videoHint);
    layout->addWidget(videoRow);
    layout->addWidget(heading);
    layout->addWidget(hint);
    layout->addWidget(paceRow);
    layout->addWidget(m_scroll, 1);
}

void TemplatesPanel::setVersionAvailable(bool on) { m_again->setEnabled(on); }

void TemplatesPanel::fitLists()
{
    const int width = m_scroll->viewport()->width();
    for (DoubleClickToAddList *l : {m_templates, m_moves}) {
        l->setFixedWidth(width);
        l->doItemsLayout();
        int bottom = 0;
        for (int i = 0; i < l->count(); ++i)
            bottom = std::max(bottom, l->visualItemRect(l->item(i)).bottom());
        l->setFixedHeight(bottom + l->spacing() + 2 * l->frameWidth() + 1);
    }
}

bool TemplatesPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (m_scroll && watched == m_scroll->viewport() && event->type() == QEvent::Resize)
        fitLists();
    // A Leave can come while the pointer is still on the tile (TitlesPanel).
    if (event->type() == QEvent::Leave && m_previewItem && !pointerOnPreview())
        preview(nullptr);
    return QWidget::eventFilter(watched, event);
}

bool TemplatesPanel::pointerOnPreview() const
{
    if (!m_previewItem || !isVisible())
        return false;
    const QListWidget *l = m_previewItem->listWidget();
    return l->itemAt(l->viewport()->mapFromGlobal(QCursor::pos())) == m_previewItem;
}

void TemplatesPanel::preview(QListWidgetItem *item)
{
    if (item == m_previewItem)
        return;
    if (const auto p = previewOf(m_previewItem)) // back to rest
        m_previewItem->setIcon(
            QPixmap::fromImage(p->render(p->posterMs(), kTileSize, devicePixelRatioF())));
    m_previewItem = item;
    if (!m_previewItem) {
        m_previewTimer.stop();
        return;
    }
    m_previewClock.start();
    m_previewTimer.start();
}

void TemplatesPanel::stepPreview()
{
    const auto p = previewOf(m_previewItem);
    if (!p || !pointerOnPreview()) {
        preview(nullptr);
        return;
    }
    const qint64 ms = m_previewClock.elapsed() % (p->lengthMs() + kPreviewGapMs);
    m_previewItem->setIcon(
        QPixmap::fromImage(p->render(std::min(ms, p->lengthMs()), kTileSize, devicePixelRatioF())));
}
