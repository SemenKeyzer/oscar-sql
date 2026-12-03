/* StayOpenMenu — a menu that stays open when a tick is clicked.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#pragma once

#include <QCheckBox>
#include <QMenu>
#include <QMouseEvent>
#include <QWidgetAction>

//! Several ticks can be set in one go; a plain item, or a click outside, closes the menu as usual.
class StayOpenMenu : public QMenu
{
public:
    using QMenu::QMenu;

    //! A tick box row's clicks reach \a menu's triggered() without QAction::trigger(): after that
    //! Qt hides the menu whenever the action is a widget action.
    static void reportClicks(QCheckBox *box, QWidgetAction *row, QMenu *menu)
    {
        connect(box, &QCheckBox::clicked, menu, [menu, row]() { emit menu->triggered(row); });
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressed = event->button() == Qt::LeftButton;
        QMenu::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const bool pressedHere = m_pressed;   // not the button that opened the menu, let go over an item
        m_pressed = false;
        QAction *action = actionAt(event->position().toPoint());
        if (!pressedHere || event->button() != Qt::LeftButton || !action || !action->isEnabled()
            || !action->isCheckable() || action->menu()) {
            QMenu::mouseReleaseEvent(event);
            return;
        }
        // A row's tick box takes clicks only on itself: beside it the click comes here.
        auto *row = qobject_cast<QWidgetAction *>(action);
        auto *box = row ? qobject_cast<QCheckBox *>(row->defaultWidget()) : nullptr;
        if (box) box->click();
        else action->trigger();
        event->accept();
    }

private:
    bool m_pressed = false;
};
