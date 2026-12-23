#pragma once

#include <QList>
#include <QSet>
#include <QString>
#include <QWidget>

class QFormLayout;
class QLabel;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

// One section of a settings tab in the right sidebar (SettingsSidebar): a
// header row -- the title, and on its right what the section applies to
// ("This clip", "Keys at the playhead") and an ⓘ with what it is for -- over a
// body with a form. Clicking the header collapses the body to the header row and
// back. Subclasses add rows via form().
//
// What is used most comes first in the form; a panel puts the rest below a "More
// options" button (addMoreOptions()), closed until it is asked for.
//
// Object names: the section's own (given by the subclass), <name>Header for
// the header button and <name>More for the "More options" button.
class SettingsPanel : public QWidget {
    Q_OBJECT

public:
    explicit SettingsPanel(const QString &title, QWidget *parent = nullptr);

    QString title() const { return m_title; }
    void setTitle(const QString &title);

    // What the section's settings apply to, shown at the header's right.
    void setScope(const QString &scope);
    QString scope() const;

    // A section that can't collapse (the only one on its tab) shows no
    // chevron and ignores clicks on its header.
    void setCollapsible(bool collapsible);
    bool isCollapsible() const { return m_collapsible; }
    void setExpanded(bool expanded);
    bool isExpanded() const { return m_expanded; }

    // Names the header and the "More options" button after the section; call
    // after setObjectName.
    void nameParts();
    // The section doesn't apply to what it shows (e.g. stabilization on a
    // flat video): `reason` replaces its controls. Empty = it
    // applies again.
    void setNotApplicable(const QString &reason);
    bool isApplicable() const { return m_whyNot.isEmpty(); }

    // Whether the rows under "More options" show.
    void setMoreShown(bool shown);

signals:
    // The user opened or closed the section (not emitted by setExpanded).
    void expandedToggled(bool expanded);
    // The user opened or closed "More options" (not emitted by setMoreShown).
    void moreToggled(bool shown);

protected:
    // Add controls here: form()->addRow(tr("Quality"), combo);
    QFormLayout *form() const { return m_form; }

    // Everything added to the form after this is under "More options".
    void addMoreOptions();
    // Shows or hides the row of `field`, a widget added to the form. Instead
    // of the form's own setRowVisible, which knows nothing of More options.
    void setRowShown(QWidget *field, bool shown);

    // What the section is for, behind the ⓘ in its header; empty: no ⓘ. The
    // controls show (again, after setEmpty).
    void setHint(const QString &text);
    // Nothing is selected for the section to be about: `text`, what to
    // select, in place of the controls.
    void setEmpty(const QString &text);

    // Greys out the body (no clip to show); the header stays live, so the
    // section can still be opened or closed.
    void setBodyEnabled(bool enabled);

private:
    void updateHeader();
    void updateBody();
    void updateMore();

    QString m_title;
    QToolButton *m_header = nullptr;
    QLabel *m_scope = nullptr;
    QWidget *m_body = nullptr;
    QToolButton *m_info = nullptr;
    QLabel *m_instead = nullptr; // in place of the form: m_whyNot, else m_emptyText
    QString m_whyNot;
    QString m_emptyText;
    QToolButton *m_more = nullptr;
    bool m_moreShown = false;
    QSet<QWidget *> m_hiddenRows; // fields whose row setRowShown hid
    QWidget *m_formWidget = nullptr;
    QFormLayout *m_form = nullptr;
    bool m_collapsible = true;
    bool m_expanded = true;
};

// A settings tab's page: `sections` top to bottom in a vertical scroll area
// (the tab scrolls when they don't fit), named `objectName`.
QScrollArea *makeSettingsPage(const QString &objectName, const QList<SettingsPanel *> &sections,
                              QWidget *parent = nullptr);
