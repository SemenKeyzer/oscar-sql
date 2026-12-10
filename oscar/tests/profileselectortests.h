/* Profile Selector Unit Tests
 *
 * Tests the Profiles page (ProfileSelector) for a profile that is in the database but has no
 * data folder: its information panel, the disk usage link, and the question asked before an
 * empty folder is created (GitLab #495).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PROFILESELECTORTESTS_H
#define PROFILESELECTORTESTS_H

#include "AutoTest.h"

class Profile;
class ProfileSelector;
class QApplication;
class QTemporaryDir;
class QTimer;

//! \brief Tests for ProfileSelector against a temporary data folder and database.
class ProfileSelectorTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    void testPanelForProfileWithoutFolder();
    void testDiskUsageLinkSurvivesRowWithoutFolder();
    void testDiskUsageOfLoadedProfile();
    void testPromptCancelChangesNothing();
    void testPromptCreateLoadsProfile();
    void testFolderCopiedInNeedsNoPrompt();
    void testDiskUsageOfHighlightedProfile();
    void testNamelessRowMessage();      // last: it removes the whole Profiles directory

    void cleanupTestCase();

private:
    //! \brief What answerPrompt() saw of the question, for the test to check afterwards.
    struct Prompt {
        bool shown = false;         //!< A message box came up
        int boxes = 0;              //!< How many came up; the fields below are the first one's
        QString title;
        QString text;               //!< Main text and informative text together
        bool cancelIsDefault = false;   //!< The default button is the standard Cancel button
    };

    //! \brief Creates a profile whose user is called "Last<name>", "First<name>", saved to
    //!        the database, with its data folder under the temporary Profiles folder.
    Profile *createProfile(const QString &name);

    //! \brief Creates a profile as createProfile() does, then leaves it the way it is when
    //!        only oscar.db was copied: not loaded, no data folder, marked "missing".
    //! \return false if that state could not be set up; the caller must QVERIFY it.
    bool createProfileWithoutFolder(const QString &name);

    //! \brief Full path of the data folder a profile called \p name would have.
    QString folderOf(const QString &name) const;

    //! \brief The status column of the row called \p name ("active", "missing").
    QString statusOf(const QString &name) const;

    //! \brief Arranges for the next message box to be recorded in \p prompt and answered:
    //!        with the button whose text is \p buttonText, or with its escape button when
    //!        \p buttonText is empty. Any further box (an error message, say) is counted
    //!        and dismissed, so an unexpected one fails the test and cannot hang it.
    //!        Call just before the code that shows the box; cleanup() stops the watch.
    void answerPrompt(Prompt *prompt, const QString &buttonText);

    QApplication *m_app = nullptr;
    QTimer *m_promptTimer = nullptr;    //!< Polls for the message box; see answerPrompt()
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
};

DECLARE_TEST(ProfileSelectorTests)

#endif // PROFILESELECTORTESTS_H
