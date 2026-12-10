/* Preferences Search Header
 *
 * Finds a setting in the Preferences dialog by what it is called or what its tooltip says,
 * and the search field with its list of results shown above the dialog's tabs.
 * Based on merge request !110.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PREFERENCESSEARCH_H
#define PREFERENCESSEARCH_H

#include <QColor>
#include <QList>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QString>
#include <QWidget>

class QLineEdit;
class QListWidget;
class QTabWidget;

//! Finds a setting in the Preferences dialog by what it is called or what its tooltip says.
namespace PreferencesSearch {

//! One place a search can lead to: a setting's widget, or a row of a channel list.
struct Entry {
    int tab = -1;
    QString tabTitle;
    QString text;               //!< what the setting is called, as shown
    QString tooltip;
    QPointer<QWidget> widget;   //!< the setting, or the item view holding the row
    QPointer<QWidget> page;     //!< the tab's page, to tell a hidden setting from a shown one
    bool viewRow = false;       //!< text names a row of the item view in widget
    QPersistentModelIndex row;  //!< that row, when viewRow is set
};

//! Everything in \a tabs a search can find: the texts of buttons and labels, group titles,
//! tooltips, and the rows of item views.
QList<Entry> index(QTabWidget *tabs);
//! \a text as searched: case and accelerators dropped, HTML stripped, "ё" read as "е".
QString normalized(const QString &text);
//! The entries matching \a query (two characters or more, every word of it): matches in what
//! a setting is called first, then in tooltips; hidden settings left out; at most \a limit.
QList<Entry> find(const QList<Entry> &entries, const QString &query, int limit = 20);
//! "Tab › setting", for the list of results.
QString label(const Entry &entry);
//! How long a revealed setting stays highlighted, in milliseconds.
constexpr int HighlightMs = 5000;
//! Shows \a entry: switches to its tab, scrolls to it and highlights it for \a flashMs
//! milliseconds, or selects its row.
void reveal(QTabWidget *tabs, const Entry &entry, int flashMs = HighlightMs);
//! Where the cursor goes for \a entry: the setting itself, or for a label or group (which can't
//! take it) the label's buddy or the next field in the tab order on the same page; nullptr if
//! none, or if the setting is disabled. Call after reveal(), so the setting's tab is shown.
QWidget *cursorTarget(const Entry &entry);
//! The background a revealed setting gets while it is highlighted.
QColor highlightColor();

} // namespace PreferencesSearch

/*! \class PreferencesSearchBox
    \brief The search field above the Preferences tabs, and the list of what it found.

    Typing two characters or more lists the matching settings; picking one with the mouse or
    the arrow keys shows it (PreferencesSearch::reveal). Enter, in the field (first or chosen
    match) or the list (its current row), shows the setting and puts the cursor on it
    (PreferencesSearch::cursorTarget); it never changes a setting or closes the dialog while
    something is typed. With the field empty Enter is left to the dialog. Escape clears the
    field first, and is left to the dialog when the field is empty. */
class PreferencesSearchBox : public QWidget
{
    Q_OBJECT
  public:
    //! A search over the pages of \a tabs.
    explicit PreferencesSearchBox(QTabWidget *tabs, QWidget *parent = nullptr);

    QLineEdit *field() const { return m_field; }
    QListWidget *results() const { return m_results; }

  protected:
    //! Enter, Down and Escape in the field and the list.
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    //! Lists the settings matching \a text.
    void search(const QString &text);
    //! Shows the setting at \a row of the list.
    void choose(int row);
    //! Shows the setting at \a row of the list and puts the cursor on it.
    void go(int row);

    QTabWidget *m_tabs;
    QLineEdit *m_field;
    QListWidget *m_results;
    QList<PreferencesSearch::Entry> m_found;
};

#endif // PREFERENCESSEARCH_H
