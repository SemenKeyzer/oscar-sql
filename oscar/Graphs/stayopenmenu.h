/* StayOpenMenu - a menu of tick boxes that stays open while they are ticked.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details.
 *
 * A graph's right-click menu has sub-menus of tick boxes (Plots, CPAP Overlays, Oximeter
 * Overlays, Dotted Lines). QMenu closes the whole menu each time a row is ticked, so ticking
 * several meant opening the menu again for each one. This menu keeps itself open, as the
 * Daily page's Graphs and Event Types drop-downs do (see combostayopen.h). Based on merge
 * request !151. */

#pragma once

#include <QCheckBox>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QWidgetAction>

/*! \class StayOpenMenu
    \brief QMenu that stays open when a checkable row is ticked, by mouse or by Enter.

    A row is either a plain checkable QAction or a QWidgetAction whose default widget is a
    QCheckBox (as gGraphView::populateMenu() builds them). Either way the menu's triggered()
    signal reports the row once per tick, as before. A plain item, a sub-menu, a click outside
    the menu and Esc close it as usual. */
class StayOpenMenu : public QMenu
{
public:
    using QMenu::QMenu;

    /*! \brief Reports clicks on \a box, the tick box of \a row, through \a menu's triggered().

        Use this in place of connecting the box's clicked() to the row's trigger(): QMenu hides
        itself whenever a QWidgetAction triggers (QMenuPrivate::_q_actionTriggered), however it
        was triggered. The row's checked state follows the box through the caller's own
        toggled() connection. */
    static void reportClicks(QCheckBox *box, QWidgetAction *row, QMenu *menu)
    {
        connect(box, &QCheckBox::clicked, menu, [menu, row]() { emit menu->triggered(row); });
    }

protected:
    //! \brief Remembers whether the left button went down inside this menu
    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressed = event->button() == Qt::LeftButton;
        QMenu::mousePressEvent(event);
    }

    /*! \brief A left click on a checkable row ticks it and keeps the menu open.

        This sees clicks on a row outside its tick box; the box takes clicks on itself. A
        release without a press here (the right button that opened the menu, let go over a
        row) is left to QMenu, as is any other row. */
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const bool pressedHere = m_pressed;
        m_pressed = false;
        QAction *action = actionAt(event->position().toPoint());
        if (!pressedHere || event->button() != Qt::LeftButton || !tick(action)) {
            QMenu::mouseReleaseEvent(event);
            return;
        }
        event->accept();
    }

    //! \brief Enter or Return on a highlighted checkable row ticks it and keeps the menu open
    void keyPressEvent(QKeyEvent *event) override
    {
        const bool enter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
        if (enter && !event->isAutoRepeat() && tick(activeAction())) {
            event->accept();
            return;
        }
        QMenu::keyPressEvent(event);
    }

private:
    /*! \brief Ticks or unticks \a action if it is an enabled checkable row; returns whether it
        did. A tick-box row is clicked through its box, so its clicked() reaches the caller as
        before; a plain row is triggered, which toggles it and reaches triggered() without
        closing the menu (QMenu hides only for a widget action there). */
    bool tick(QAction *action)
    {
        if (!action || !action->isEnabled() || !action->isCheckable() || action->menu()) {
            return false;
        }
        auto *row = qobject_cast<QWidgetAction *>(action);
        if (QCheckBox *box = row ? qobject_cast<QCheckBox *>(row->defaultWidget()) : nullptr) {
            box->click();
        } else if (row) {
            return false;           // a row with some other widget: QMenu's own handling
        } else {
            action->trigger();
        }
        return true;
    }

    bool m_pressed = false;     //!< The left button went down inside this menu
};
