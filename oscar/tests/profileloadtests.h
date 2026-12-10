/* Profile Load Unit Tests
 *
 * Tests Profiles::Load(): loading one profile by name, including a profile that is in the
 * database but whose data folder is missing (GitLab #495).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PROFILELOADTESTS_H
#define PROFILELOADTESTS_H

#include "AutoTest.h"

class Profile;
class QCoreApplication;
class QTemporaryDir;

//! \brief Tests for Profiles::Load() against a temporary data folder and database.
class ProfileLoadTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void testMissingFolderIsReported();
    void testCreateFolderOnRequest();
    void testFolderCopiedInIsFound();
    void testAlreadyLoadedIsUntouched();
    void testUnknownName();
    void testScanStillLoadsAndMarks();
    void testNamelessRowIsRefused();    // last: it removes the whole Profiles directory

    void cleanupTestCase();

private:
    //! \brief Creates a profile with its data folder under the temporary Profiles folder.
    Profile *createProfile(const QString &name);

    //! \brief Full path of the data folder a profile called \p name would have.
    QString folderOf(const QString &name) const;

    //! \brief Full path of the temporary Profiles folder.
    QString profilesDir() const;

    //! \brief Takes the profile called \p name out of Profiles::profiles and deletes it,
    //!        leaving its database row and its folder as they are.
    void unload(const QString &name);

    //! \brief unload() for every loaded profile.
    void unloadAll();

    //! \brief The status column of the row called \p name ("active", "missing").
    QString statusOf(const QString &name) const;

    QCoreApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
};

DECLARE_TEST(ProfileLoadTests)

#endif // PROFILELOADTESTS_H
