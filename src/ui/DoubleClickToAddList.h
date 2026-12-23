#pragma once

#include <QKeyEvent>
#include <QListWidget>
#include <QStyledItemDelegate>

// Draws a list's tiles with their picture as it is when they are selected: Qt
// tints it with the selection's colour, and the pictures are there to be
// compared.
class TileDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (option->icon.isNull() || !(option->state & QStyle::State_Selected))
            return;
        const QPixmap picture = option->icon.pixmap(
            option->decorationSize, option->widget ? option->widget->devicePixelRatioF() : 1.0);
        option->icon.addPixmap(picture, QIcon::Selected);
    }
};

// A list of things to add to the edit -- a title, a gauge, a transition, an
// effect -- where adding is the deliberate gesture: a double-click on a tile,
// or Return / Enter on the current one. Not Qt's activation (itemActivated):
// a desktop set to open files and folders on a single click reports a click as
// an activation, and then a click meant to select would add something. Only
// the panels' add actions answer that; a click here selects.
class DoubleClickToAddList : public QListWidget {
    Q_OBJECT

public:
    explicit DoubleClickToAddList(QWidget *parent = nullptr)
        : QListWidget(parent)
    {
        setItemDelegate(new TileDelegate(this));
        setWordWrap(true); // a long name goes on under its tile, not past it
    }

    // Return, or the keypad's Enter, with no other modifier: the key that adds.
    // The keypad's key always carries Qt::KeypadModifier, so that one is
    // ignored.
    static bool isActivationKey(const QKeyEvent *e)
    {
        return (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) &&
               (e->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    }

signals:
    // Return or Enter, with an item current.
    void activationKeyPressed();

protected:
    void keyPressEvent(QKeyEvent *e) override
    {
        if (isActivationKey(e) && currentItem()) {
            emit activationKeyPressed();
            e->accept();
            return;
        }
        QListWidget::keyPressEvent(e);
    }
};
