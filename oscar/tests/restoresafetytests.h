/* Restore Safety Unit Tests
 *
 * Restores packages made by ProfileBackup, some of them altered the way a damaged or crafted
 * package could be: profile names that are not a single portable folder name are refused, the
 * profile's data folder is rebuilt locally, every row goes to the restored profile and to the
 * file's own table, an unreadable line refuses the package, and missing SD card data is
 * reported. One test restores a package made by a released OSCAR build, named by the
 * OSCAR_RESTORE_PACKAGE environment variable, and is skipped when it is unset (such packages
 * hold someone's health data and are not committed). Based on merge request !144.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef RESTORESAFETYTESTS_H
#define RESTORESAFETYTESTS_H

#include "AutoTest.h"

#include <functional>

class QCoreApplication;
class QTemporaryDir;

class RestoreSafetyTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void testProfileNameProblem_data();
    void testProfileNameProblem();
    void testRestoreRejectsUnsafeProfileName();
    void testRestoreRebuildsDataFolder();
    void testRestoreRefusesOtherTable();
    void testRestoreForcesProfileId();
    void testRestoreRefusesUnreadableLine();
    void testMissingSDDataReported();
    void testRestoreReleasedPackage();
    void cleanupTestCase();

private:
    //! A backup package of the test profile, written to the folder \a subdir.
    QString makePackage(const QString &subdir);

    /*! \brief A copy of \a package changed by \a edit, which gets the extracted folder.
        The database checksum is dropped from the manifest, as a crafted package would. */
    QString alteredPackage(const QString &package, const QString &subdir,
                           const std::function<void(const QString &dir)> &edit);

    //! Restores \a package under \a name with the Rename resolution.
    bool restoreAs(const QString &package, const QString &name, QString *error = nullptr,
                   QString *warning = nullptr, qint64 *profileId = nullptr);

    QCoreApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
    qint64 m_profileId = 0;
    qint64 m_otherProfileId = 0;
};

DECLARE_TEST(RestoreSafetyTests)

#endif // RESTORESAFETYTESTS_H
