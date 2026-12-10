/* Share Package Unit Tests
 *
 * Tests what a privacy backup and a share package leave out or replace: folder paths, the
 * profile name, device serial numbers and the journal; that a share restores; and the Share
 * dialog's two tick boxes and its warning. Based on the test in merge request !142.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef SHAREPACKAGETESTS_H
#define SHAREPACKAGETESTS_H

#include "AutoTest.h"

class QApplication;
class QTemporaryDir;

//! \brief Tests for the privacy scope of backup and share packages, against a temporary database.
class SharePackageTests : public QObject
{
    Q_OBJECT

  public:
    //! \brief What a package is made with.
    struct Options {
        bool privacy = false;         //!< ProfileBackup::setPrivacyMode
        bool neutralName = false;     //!< ProfileBackup::setNeutralProfileName
        bool replaceSerials = false;  //!< ProfileBackup::setReplaceSerials
        bool excludeJournal = false;  //!< ProfileBackup::setExcludeJournal
    };

  private slots:
    void initTestCase();

    //! \brief An ordinary backup holds the name, serials, journal and paths (the baseline)
    void testOrdinaryBackupKeepsEverything();
    //! \brief A privacy backup leaves out folder paths and the UserName preference, and
    //!        keeps the profile name, the serials and the journal
    void testPrivacyBackupLeavesOutPathsOnly();
    //! \brief A share names the profile "p<id>" in the SQL and in the manifest
    void testShareUsesNeutralProfileName();
    //! \brief Replaced serials are nowhere in the package, each device has a stand-in
    void testShareReplacesSerials();
    //! \brief Only a property that is the serial is replaced, not text that contains it
    void testOnlyTheSerialPropertyIsReplaced();
    //! \brief Two packages of the same profile get different stand-ins
    void testSerialStandInsDifferPerPackage();
    //! \brief With serials kept, the package holds them, and the last-card preference
    void testShareKeepsSerialsWhenAsked();
    //! \brief The journal is in a share unless it is excluded; the manifest counts follow
    void testShareExcludesJournalOnlyWhenAsked();
    //! \brief A privacy package keeps a backslash and a line break in a preference
    void testPrivacyPackageKeepsBackslashAndLineBreak();
    //! \brief The Share dialog's tick boxes: serials replaced by default, journal included
    void testShareDialogDefaults();
    //! \brief The warning names the journal only while it is included
    void testWarningNamesJournalOnlyWhenIncluded();
    //! \brief A share with replaced serials and no journal restores as profile "p<id>"
    void testShareRestores();

    void cleanupTestCase();

  private:
    /*!
     * \brief Make a package of the test profile and extract it
     * \param options  What the package is made with
     * \param name     Folder under the temporary folder for the package and its contents
     * \return the folder the package was extracted to; empty if the backup failed
     */
    QString makePackage(const Options &options, const QString &name);

    QApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
    qint64 m_profileId = 0;            //!< The test profile's database id
    int m_machines = 0;                //!< Its devices
    int m_journals = 0;                //!< Its devices that are journals
    int m_serials = 0;                 //!< Its devices that have a serial number
    int m_journalSerials = 0;          //!< Its journals that have a serial number
};

DECLARE_TEST(SharePackageTests)

#endif // SHAREPACKAGETESTS_H
