/* ComboStayOpenFilter — keeps a check-list QComboBox popup open while rows are switched.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details.
 *
 * The Graphs and Event Types pull-downs are QComboBoxes used as lists of on/off switches.
 * QComboBox closes its popup whenever a row is chosen, so switching several rows meant the
 * list closing and being re-opened each time. This filter handles the choice itself, so the
 * list stays open until the user clicks outside it or presses Esc. */

#pragma once

#include <QAbstractItemView>
#include <QComboBox>
#include <QKeyEvent>
#include <QMouseEvent>

/*! \class ComboStayOpenFilter
    \brief Event filter that reports a click or key press on a check row of a QComboBox popup
    as QComboBox::activated(row), without letting the combo box close the popup.

    Create it once the combo box's view is final (a later QComboBox::setView() drops it); the
    combo box owns it. It must be installed after the combo box's own popup filter, which
    QComboBox::view() has always installed by then, because the filter installed last sees
    an event first.

    A "check row" is an enabled row with a Qt::CheckStateRole value, the same rows
    ComboCheckDelegate draws a checkbox for. Other rows, such as the caption row at the top,
    are left to QComboBox, which closes the popup as usual.

    Slots connected to activated() run exactly as before, but the combo box's current index is
    not changed first, as it is when QComboBox itself reports the choice. */
class ComboStayOpenFilter : public QObject
{
public:
    explicit ComboStayOpenFilter(QComboBox *combo)
        : QObject(combo), m_combo(combo)
    {
        combo->view()->installEventFilter(this);
        combo->view()->viewport()->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        QAbstractItemView *view = m_combo->view();
        if (watched == view->viewport()) {
            return viewportEvent(view, event);
        }
        if (watched == view) {
            return viewEvent(view, event);
        }
        return false;
    }

private:
    //! \brief True for an enabled row that carries a check state
    static bool isCheckRow(const QModelIndex &index)
    {
        return index.isValid() && index.data(Qt::CheckStateRole).isValid()
               && (index.flags() & Qt::ItemIsEnabled);
    }

    /*! \brief Mouse events of the popup list.

        A row is switched by a left press and release on the same check row. The release is
        always kept from QComboBox (except on a non-check row), so a release that follows the
        press which opened the list, or one on empty space, neither switches nor closes. */
    bool viewportEvent(QAbstractItemView *view, QEvent *event)
    {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: {     // the second press of a quick pair of clicks
            auto *mouse = static_cast<QMouseEvent *>(event);
            const QModelIndex index = view->indexAt(mouse->position().toPoint());
            m_pressedRow = (mouse->button() == Qt::LeftButton && isCheckRow(index)) ? index.row() : -1;
            return false;                       // the view still highlights the row
        }
        case QEvent::MouseButtonRelease: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const QModelIndex index = view->indexAt(mouse->position().toPoint());
            const int pressedRow = m_pressedRow;
            m_pressedRow = -1;
            if (index.isValid() && !isCheckRow(index)) {
                return false;                   // caption row: QComboBox closes the popup
            }
            if (mouse->button() == Qt::LeftButton && index.isValid() && index.row() == pressedRow) {
                emit m_combo->activated(index.row());
            }
            return true;
        }
        default:
            return false;
        }
    }

    /*! \brief Key events of the popup list.

        QComboBox closes the popup on the ShortcutOverride event that precedes the key press,
        so Enter, Return and Space are claimed there and the row is switched on the key press
        that follows. F4 and Alt+Down, which QComboBox treats as "choose and close", only
        close. */
    bool viewEvent(QAbstractItemView *view, QEvent *event)
    {
        if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) {
            return false;
        }
        auto *key = static_cast<QKeyEvent *>(event);
        const bool isOverride = event->type() == QEvent::ShortcutOverride;

        switch (key->key()) {
        case Qt::Key_Enter:
        case Qt::Key_Return:
        case Qt::Key_Space: {
            const QModelIndex index = view->currentIndex();
            if (!isCheckRow(index)) {
                return false;
            }
            if (isOverride) {
                key->accept();                  // not a shortcut: send the key press to the list
            } else if (!key->isAutoRepeat()) {
                emit m_combo->activated(index.row());
            }
            return true;
        }
        case Qt::Key_Down:
            if (!(key->modifiers() & Qt::AltModifier)) {
                return false;
            }
            Q_FALLTHROUGH();
        case Qt::Key_F4:
            if (isOverride) {
                m_combo->hidePopup();
                key->accept();
                return true;
            }
            return false;
        default:
            return false;
        }
    }

    QComboBox *m_combo;         //!< The combo box whose popup is kept open
    int m_pressedRow = -1;      //!< Check row the left button went down on, or -1
};
