#include "SettingsPanel.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include "InfoTip.h"
#include "Theme.h"

SettingsPanel::SettingsPanel(const QString &title, QWidget *parent)
    : QWidget(parent)
    , m_title(title)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // The header: the whole row is the button; the scope label sits on it.
    m_header = new QToolButton(this);
    m_header->setProperty("settingsPart", "header");
    m_header->setText(title);
    m_header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_header->setIconSize(QSize(14, 14));
    m_header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_header->setFocusPolicy(Qt::NoFocus); // the editor's keys stay with the editor
    m_header->setAccessibleName(title);
    connect(m_header, &QToolButton::clicked, this, [this] {
        if (!m_collapsible)
            return;
        setExpanded(!m_expanded);
        emit expandedToggled(m_expanded);
    });
    m_scope = new QLabel(m_header);
    m_scope->setObjectName(QStringLiteral("settingsPanelScope"));
    m_scope->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_scope->hide();
    auto *headerLayout = new QHBoxLayout(m_header);
    headerLayout->setContentsMargins(0, 0, 10, 0);
    headerLayout->setSpacing(4);
    headerLayout->addStretch(1);
    headerLayout->addWidget(m_scope, 0, Qt::AlignVCenter);
    m_info = infotip::make(m_header, QString());
    headerLayout->addWidget(m_info, 0, Qt::AlignVCenter);
    outer->addWidget(m_header);

    m_body = new QWidget(this);
    m_body->setObjectName(QStringLiteral("settingsPanelBody"));
    auto *bodyLayout = new QVBoxLayout(m_body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    m_instead = new QLabel(m_body);
    m_instead->setObjectName(QStringLiteral("settingsPanelHint"));
    m_instead->setWordWrap(true);
    m_instead->setVisible(false);
    bodyLayout->addWidget(m_instead);

    auto *formWidget = new QWidget(m_body);
    m_formWidget = formWidget;
    formWidget->setObjectName(QStringLiteral("settingsPanelForm"));
    m_form = new QFormLayout(formWidget);
    m_form->setContentsMargins(16, 4, 16, 18);
    m_form->setHorizontalSpacing(12);
    m_form->setVerticalSpacing(9);
    m_form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    bodyLayout->addWidget(formWidget);
    outer->addWidget(m_body);

    updateHeader();
}

void SettingsPanel::setScope(const QString &scope)
{
    m_scope->setText(scope);
    m_scope->setVisible(!scope.isEmpty());
    updateHeader();
}

QString SettingsPanel::scope() const { return m_scope->text(); }

void SettingsPanel::setTitle(const QString &title)
{
    m_title = title;
    m_header->setText(title);
    m_header->setAccessibleName(title);
}

void SettingsPanel::setCollapsible(bool collapsible)
{
    m_collapsible = collapsible;
    if (!collapsible)
        setExpanded(true);
    updateHeader();
}

void SettingsPanel::setExpanded(bool expanded)
{
    m_expanded = expanded;
    m_body->setVisible(expanded);
    updateHeader();
}

void SettingsPanel::nameParts()
{
    m_header->setObjectName(objectName() + QStringLiteral("Header"));
    if (m_more)
        m_more->setObjectName(objectName() + QStringLiteral("More"));
    updateMore(); // the panel has added its rows by now
}

void SettingsPanel::setHint(const QString &text)
{
    infotip::setText(m_info, text);
    m_emptyText.clear();
    updateBody();
}

void SettingsPanel::setEmpty(const QString &text)
{
    infotip::setText(m_info, QString());
    m_emptyText = text;
    updateBody();
}

void SettingsPanel::updateBody()
{
    const QString &instead = m_whyNot.isEmpty() ? m_emptyText : m_whyNot;
    m_instead->setText(instead);
    m_instead->setVisible(!instead.isEmpty());
    m_formWidget->setVisible(instead.isEmpty());
}

void SettingsPanel::addMoreOptions()
{
    m_more = new QToolButton(m_formWidget);
    m_more->setProperty("settingsPart", "more");
    m_more->setText(tr("More options"));
    m_more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_more->setIconSize(QSize(12, 12));
    m_more->setFocusPolicy(Qt::NoFocus);
    connect(m_more, &QToolButton::clicked, this, [this] {
        setMoreShown(!m_moreShown);
        emit moreToggled(m_moreShown);
    });
    m_form->addRow(m_more);
}

void SettingsPanel::setMoreShown(bool shown)
{
    m_moreShown = shown;
    updateMore();
}

void SettingsPanel::setRowShown(QWidget *field, bool shown)
{
    if (shown)
        m_hiddenRows.remove(field);
    else
        m_hiddenRows.insert(field);
    m_form->setRowVisible(field, shown);
    updateMore();
}

void SettingsPanel::updateMore()
{
    if (!m_more)
        return;
    int row = 0;
    QFormLayout::ItemRole role;
    m_form->getWidgetPosition(m_more, &row, &role);
    bool any = false;
    for (int i = row + 1; i < m_form->rowCount(); ++i) {
        const QLayoutItem *item = m_form->itemAt(i, QFormLayout::FieldRole);
        if (!item)
            item = m_form->itemAt(i, QFormLayout::SpanningRole);
        if (!item || !item->widget())
            continue;
        const bool applies = !m_hiddenRows.contains(item->widget());
        any = any || applies;
        m_form->setRowVisible(i, applies && m_moreShown);
    }
    m_form->setRowVisible(row, any);
    m_more->setIcon(theme::icon(m_moreShown ? QStringLiteral("chevron-down")
                                            : QStringLiteral("chevron-right")));
}

void SettingsPanel::setBodyEnabled(bool enabled) { m_body->setEnabled(enabled); }

void SettingsPanel::setNotApplicable(const QString &reason)
{
    m_whyNot = reason;
    updateBody();
}

void SettingsPanel::updateHeader()
{
    if (m_collapsible) {
        m_header->setIcon(theme::icon(m_expanded ? QStringLiteral("chevron-down")
                                                 : QStringLiteral("chevron-right")));
    } else {
        // A blank icon: the title stays where the other sections' titles are
        // (a tool button with no icon centres its text).
        QPixmap blank(m_header->iconSize());
        blank.fill(Qt::transparent);
        m_header->setIcon(QIcon(blank));
    }
    m_header->setCursor(m_collapsible ? Qt::PointingHandCursor : Qt::ArrowCursor);
    m_header->setProperty("collapsible", m_collapsible);
    QString tip = m_collapsible ? (m_expanded ? tr("Click to close this section")
                                              : tr("Click to open this section"))
                                : QString();
    if (!m_scope->text().isEmpty())
        tip = tr("Applies to: %1").arg(m_scope->text()) +
              (tip.isEmpty() ? QString() : QStringLiteral("\n") + tip);
    m_header->setToolTip(tip);
}

QScrollArea *makeSettingsPage(const QString &objectName, const QList<SettingsPanel *> &sections,
                              QWidget *parent)
{
    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("settingsPageContent"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    for (SettingsPanel *s : sections) {
        s->nameParts();
        s->setProperty("settingsPart", "section");
        layout->addWidget(s);
    }
    layout->addStretch(1);
    if (sections.size() == 1)
        sections.front()->setCollapsible(false);

    auto *page = new QScrollArea(parent);
    page->setObjectName(objectName);
    page->setWidgetResizable(true);
    page->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    page->setFrameShape(QFrame::NoFrame);
    page->setWidget(content);
    return page;
}
