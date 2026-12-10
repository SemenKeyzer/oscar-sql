/* Profile Selector Header
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PROFILESELECTOR_H
#define PROFILESELECTOR_H

#include <QWidget>
#include <QStandardItemModel>
#include <QSortFilterProxyModel>

#include "SleepLib/profiles.h"

namespace Ui {
class ProfileSelector;
}

class MySortFilterProxyModel2:public QSortFilterProxyModel
{
    Q_OBJECT
  public:
    MySortFilterProxyModel2(QObject *parent = 0);

    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

    //! Role used to store the "lastname, firstname" sort key for the name column,
    //! independent of the locale-specific display format.
    static const int NameSortRole = Qt::UserRole + 3;

    void setDateColumn(int column) {
        dateColumn = column;
    }

    void setDateFormat(const QString &format) {
        dateFormat = format;
    }

    void setNameColumn(int column) {
        nameColumn = column;
    }

  protected:
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        // Name column: sort by the locale-independent "lastname, firstname" key
        if (left.column() == nameColumn) {
            QString leftKey  = sourceModel()->data(left,  NameSortRole).toString();
            QString rightKey = sourceModel()->data(right, NameSortRole).toString();
            return leftKey.compare(rightKey, Qt::CaseInsensitive) < 0;
        }

        // Date column: parse and compare as QDate
        if (left.column() == dateColumn) {
            QString leftString = sourceModel()->data(left).toString();
            QString rightString = sourceModel()->data(right).toString();

            QDate leftDate = QDate::fromString(leftString, dateFormat);
            QDate rightDate = QDate::fromString(rightString, dateFormat);

            if (leftDate.isValid() && rightDate.isValid()) {
                return leftDate < rightDate;
            }
        }

        // For all other columns, use default case-insensitive comparison
        return QSortFilterProxyModel::lessThan(left, right);
  }

  private:
    int dateColumn = 4;
    int nameColumn = 5;
    QString dateFormat = QLocale::system().dateFormat(QLocale::ShortFormat);
};

class ProfileSelector : public QWidget
{
    Q_OBJECT
#ifdef UNITTEST_MODE
    friend class ProfileSelectorTests;
#endif

public:
    explicit ProfileSelector(QWidget *parent = 0);
    ~ProfileSelector();

    void updateProfileList();
    Profile *SelectProfile(QString profname);
    //! @brief Makes the named profile's row the current one in the list, which also shows its
    //!        details in the info panel. Does nothing when no row has that name.
    void selectRow(const QString &name);
    //! @brief Marks the named profile's row as the open one (bold, with an "Open" tag) and
    //!        clears the mark from every other row. An empty name only clears: no profile is open.
    void updateProfileHighlight(QString name);

    /// Returns the username of the currently highlighted (single-clicked) profile,
    /// or an empty string if nothing is selected.
    QString selectedProfileName() const;

    /*! @brief Makes sure the named profile is loaded, so that it can be opened or edited.

        A profile that is in the database but whose folder is missing is not loaded when
        OSCAR starts (Profiles::Load()). The folder only holds the backup copies of SD cards
        made during import, so OSCAR can carry on with an empty one, but the user may still
        have the old folder somewhere. This looks for the folder again and, if it is still
        missing, asks whether to create an empty one. It shows the question and any error
        message itself. Never call it in batch mode.

        @param name The profile's name, as listed.
        @return true if the profile is in Profiles::profiles on return; false if the user
                cancelled or the profile could not be loaded. */
    bool ensureProfileLoaded(const QString &name);

protected:
    //! @brief Re-applies the theme when the system's light/dark palette changes.
    void changeEvent(QEvent *event) override;

private slots:
    void on_profileView_doubleClicked(const QModelIndex &index);

    //! @brief Shows the profile list's right-click menu: New, Open, Edit and Close.
    //!        The row under the pointer is selected first and the menu acts on it.
    //! @param pos Pointer position, in the list's viewport coordinates
    void on_profileView_customContextMenuRequested(const QPoint &pos);

    void on_profileFilter_textChanged(const QString &arg1);

    void on_buttonOpenProfile_clicked();

    void on_buttonEditProfile_clicked();

    void on_buttonNewProfile_clicked();

    void on_buttonDestroyProfile_clicked();

    void on_diskSpaceInfo_linkActivated(const QString &link);

    void on_selectionChanged(const QModelIndex &current, const QModelIndex &previous);

    void on_resetFilterButton_clicked();

private:
    //! @brief Applies the theme's colours (page background and stylesheet) from the current
    //!        application palette, if they changed since the last call.
    void applyTheme();

    //! @brief Builds the disk usage table of the named profile: the size of its card backups
    //!        ("missing" when its folder does not exist) and the size of the database, which
    //!        is always given. Works for a profile that is not loaded.
    QString getProfileDiskInfo(const QString &name);
    //! @brief Sets the disk usage label for the named profile from the current show/hide
    //!        state: the "show" link alone, or the "hide" link followed by the usage table.
    void updateDiskSpaceInfo(const QString &name);
    QString formatSize(qint64 size);
    //! @brief Returns the user's full name formatted according to the current locale's conventions.
    //! Translators may override the format string "%1, %2" (last, first) to "%2 %1" (first last).
    QString formattedName(const QString &lastName, const QString &firstName);
    //! @brief Returns a locale-independent "lastname, firstname" sort key for the name column.
    static QString nameSortKey(const QString &lastName, const QString &firstName);

    //! @brief Records a user column sort in sortHistory and saves the history to app preferences.
    void onSortIndicatorChanged(int column, Qt::SortOrder order);
    //! @brief Loads sortHistory from app preferences (falls back to the older single-column keys).
    void loadSortHistory();
    //! @brief Re-applies sortHistory to the view, oldest first, starting from source order.
    void applySortHistory();

    Ui::ProfileSelector *ui;
    QStandardItemModel *model;
    MySortFilterProxyModel2 *proxy;

    //! Column sorts the user has applied, oldest first, at most one entry per column.
    //! The proxy's sort is stable, so replaying these in order reproduces the multi-level
    //! order the user built up by clicking headers (last entry = primary key).
    QList<QPair<int, Qt::SortOrder>> sortHistory;
    //! True while applySortHistory() drives the header, so those changes are not recorded.
    bool restoringSort = false;

    bool showDiskUsage;
    //! Name of the profile the information panel shows; empty when it shows none. Not
    //! always the current row: updateProfileHighlight() fills the panel for the open profile.
    QString m_panelProfile;

    //! Palette colours the current stylesheet was built from (see applyTheme()).
    QString m_themeKey;
};

#endif // PROFILESELECTOR_H
