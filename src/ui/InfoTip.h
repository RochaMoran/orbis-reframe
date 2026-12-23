#pragma once

#include "Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QString>
#include <QToolButton>
#include <QToolTip>

// The ⓘ beside a heading: what a part of the window is for, out of the way
// until it is asked for. Resting on it shows the text, and so does a click.
namespace infotip {

inline void setText(QToolButton *info, const QString &text)
{
    // (Rich text breaks into lines; plain text would run across the screen.)
    info->setToolTip(text.isEmpty() ? QString()
                                    : QStringLiteral("<p>%1</p>").arg(text.toHtmlEscaped()));
    info->setAccessibleDescription(text);
    info->setVisible(!text.isEmpty());
}

inline QToolButton *make(QWidget *parent, const QString &text)
{
    auto *info = new QToolButton(parent);
    info->setObjectName(QStringLiteral("infoTip"));
    info->setIcon(theme::icon(QStringLiteral("info")));
    info->setIconSize(QSize(14, 14));
    info->setAutoRaise(true);
    info->setFocusPolicy(Qt::NoFocus); // the editor's keys stay with the editor
    info->setAccessibleName(QStringLiteral("ⓘ"));
    QObject::connect(info, &QToolButton::clicked, info, [info] {
        QToolTip::showText(info->mapToGlobal(QPoint(0, info->height())), info->toolTip(), info);
    });
    setText(info, text);
    return info;
}

// A heading with its ⓘ right after it, as one row.
inline QWidget *headingRow(QLabel *heading, const QString &text, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 12, 0);
    layout->setSpacing(0);
    layout->addWidget(heading);
    layout->addWidget(make(row, text), 0, Qt::AlignVCenter);
    layout->addStretch(1);
    return row;
}

} // namespace infotip
