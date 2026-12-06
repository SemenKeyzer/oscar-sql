/* Profile Scan Unit Tests
 *
 * Tests Profiles::Scan(): the profile list comes from the database only, so a folder left
 * under Profiles without a database row is not loaded as a profile (#448).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PROFILESCANTESTS_H
#define PROFILESCANTESTS_H

#include "AutoTest.h"

class QCoreApplication;
class QTemporaryDir;

//! \brief Tests for Profiles::Scan() against a temporary data folder and an empty database.
class ProfileScanTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    //! \brief A leftover profile folder is not loaded when the database has no profiles.
    void testLeftoverFolderNotLoadedFromEmptyDatabase();

    void cleanupTestCase();

private:
    QCoreApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
};

DECLARE_TEST(ProfileScanTests)

#endif // PROFILESCANTESTS_H
