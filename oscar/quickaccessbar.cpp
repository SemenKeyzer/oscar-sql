/* QuickAccessBar — the commands used most, on the tab row.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "quickaccessbar.h"

#include <QAction>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QToolButton>

#include "Graphs/stayopenmenu.h"

QuickAccessBar::QuickAccessBar(QWidget *parent)
    : QWidget(parent), m_row(new QHBoxLayout(this)), m_settings(new StayOpenMenu(this))
{
    setObjectName(QStringLiteral("quickAccessBar"));
    m_row->setContentsMargins(0, 0, 4, 0);
    m_row->setSpacing(2);

    auto *gear = new QToolButton(this);
    gear->setObjectName(QStringLiteral("quickAccessSettings"));
    gear->setText(QStringLiteral("⚙"));
    gear->setToolTip(tr("Choose the commands shown here"));
    gear->setAutoRaise(true);
    gear->setPopupMode(QToolButton::InstantPopup);
    gear->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
    gear->setMenu(m_settings);
    m_row->addWidget(gear);
}

QStringList QuickAccessBar::defaultCommands()
{
    return { QStringLiteral("purge"), QStringLiteral("screenshot"), QStringLiteral("pdfReport") };
}

QToolButton *QuickAccessBar::addButton(const QString &id, const QString &title)
{
    auto *button = new QToolButton(this);
    button->setObjectName(QStringLiteral("quickAccess_") + id);
    button->setText(title);
    button->setAutoRaise(true);
    button->setToolTip(title);
    m_row->insertWidget(m_row->count() - 1, button);   // the gear stays last
    m_order << id;
    m_buttons.insert(id, button);

    QAction *tick = m_settings->addAction(title);
    tick->setCheckable(true);
    tick->setChecked(true);
    m_ticks.insert(id, tick);
    connect(tick, &QAction::toggled, this, [this, button](bool on) {
        button->setVisible(on);
        emit chosenChanged(chosen());
    });
    return button;
}

void QuickAccessBar::addCommand(const QString &id, const QString &title, QAction *action)
{
    QToolButton *button = addButton(id, title);
    button->setEnabled(action->isEnabled());
    connect(button, &QToolButton::clicked, action, &QAction::trigger);
    connect(action, &QAction::changed, button, [button, action]() { button->setEnabled(action->isEnabled()); });
}

void QuickAccessBar::addCommand(const QString &id, const QString &title, QMenu *menu)
{
    QToolButton *button = addButton(id, title);
    button->setMenu(menu);
    button->setPopupMode(QToolButton::InstantPopup);
}

void QuickAccessBar::setChosen(const QStringList &ids)
{
    for (const QString &id : m_order) {
        const bool on = ids.contains(id);
        const QSignalBlocker block(m_ticks.value(id));
        m_ticks.value(id)->setChecked(on);
        m_buttons.value(id)->setVisible(on);
    }
}

QStringList QuickAccessBar::chosen() const
{
    QStringList ids;
    for (const QString &id : m_order) {
        if (m_ticks.value(id)->isChecked()) ids << id;
    }
    return ids;
}
