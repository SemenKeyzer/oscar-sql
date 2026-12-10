/* Backup Package Unit Tests
 *
 * Tests that a profile backup is written to a temporary ".part" file beside the
 * destination and renamed only when complete, and that Cancel takes effect while the
 * package is being written.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef BACKUPPACKAGETESTS_H
#define BACKUPPACKAGETESTS_H

#include "AutoTest.h"

class QCoreApplication;
class QTemporaryDir;

//! \brief Tests for writing the backup package, against a temporary database.
class BackupPackageTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    //! \brief A finished backup replaces a file of the same name and leaves no .part file
    void testFinishedBackupReplacesExistingFile();
    //! \brief Cancel just before packaging stops the backup; an existing file is kept
    void testCancelBeforePackagingKeepsExistingFile();
    //! \brief Cancel while the SD card data is being packaged stops the backup, keeps an
    //!        existing file of the same name, and removes the .part file
    void testCancelWhilePackagingKeepsExistingFile();
    //! \brief A backup with personal information blanked restores, and gives back unchanged
    //!        a preference that holds a backslash and a line break
    void testPrivacyBackupKeepsBackslashAndLineBreak();

    void cleanupTestCase();

private:
    /*!
     * \brief Back up the test profile to \p name in the temporary folder
     * \param name      File name of the package
     * \param cancelAt  Progress percentage at which Cancel is requested; -1 for none
     * \param sdData    Include the profile's SD card data
     * \param error     Set to the backup's error message
     * \return true if the backup finished
     */
    bool runBackup(const QString &name, int cancelAt, bool sdData, QString *error);

    QCoreApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
    qint64 m_profileId = 0;            //!< The test profile's database id
};

DECLARE_TEST(BackupPackageTests)

#endif // BACKUPPACKAGETESTS_H
