/* QuickAccessBar — the commands used most, on the tab row.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef QUICKACCESSBAR_H
#define QUICKACCESSBAR_H

#include <QHash>
#include <QStringList>
#include <QWidget>

class QAction;
class QHBoxLayout;
class QMenu;
class QToolButton;

//! A row of text buttons with a gear whose menu says which of them are shown, like Word's Quick
//! Access Toolbar. Each runs a command of the main menu; the choice is kept by whoever owns the bar.
class QuickAccessBar : public QWidget
{
    Q_OBJECT
  public:
    explicit QuickAccessBar(QWidget *parent = nullptr);

    //! A button named \a title running \a action, enabled as the action is.
    void addCommand(const QString &id, const QString &title, QAction *action);
    //! A button named \a title opening \a menu.
    void addCommand(const QString &id, const QString &title, QMenu *menu);

    void setChosen(const QStringList &ids);
    //! The commands shown, in the panel's order.
    QStringList chosen() const;
    QToolButton *button(const QString &id) const { return m_buttons.value(id); }
    //! The gear's menu: a tick per command; the owner may add its own items at the end.
    QMenu *settingsMenu() const { return m_settings; }

    static QStringList defaultCommands();

  signals:
    void chosenChanged(const QStringList &ids);

  private:
    QToolButton *addButton(const QString &id, const QString &title);

    QHBoxLayout *m_row;
    QMenu *m_settings;
    QStringList m_order;
    QHash<QString, QToolButton *> m_buttons;
    QHash<QString, QAction *> m_ticks;
};

#endif // QUICKACCESSBAR_H
