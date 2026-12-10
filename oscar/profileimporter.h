/* Profile Importer Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file contains the ProfileImporter class which handles
 * importing profiles from file-based OSCAR (OSCAR_Data) to
 * the new SQL-based OSCAR 2.0 (OSCAR20_Data).
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PROFILEIMPORTER_H
#define PROFILEIMPORTER_H

#include <QString>
#include <QList>
#include <QObject>
#include <QElapsedTimer>

class Profile;
class Machine;
class ProgressDialog;

/*!
 * \class ProfileImporter
 * \brief Manages importing profiles from file-based OSCAR to database-based OSCAR 2.0
 *
 * This class orchestrates the complete import process:
 * 1. Validates source profile
 * 2. Copies profile folder structure
 * 3. Loads session data from .000 and .001 files
 * 4. Migrates metadata (machines.xml, journal, etc.)
 * 5. Calculates daily summaries
 * 6. Handles errors and rollback
 *
 * Usage:
 * \code
 * ProfileImporter importer;
 * connect(&importer, &ProfileImporter::progressChanged, progressDialog, &ProgressDialog::setProgress);
 * bool success = importer.importProfile(sourcePath, newProfileName, progressDialog);
 * \endcode
 */
class ProfileImporter : public QObject
{
    Q_OBJECT
    
public:
    ProfileImporter(QObject *parent = nullptr);
    ~ProfileImporter();
    
    /*!
     * \brief Import a profile from file-based OSCAR to database
     * \param sourcePath Path to source profile folder (e.g., ~/OSCAR_Data/Profiles/User)
     * \param newProfileName Name for the new profile in OSCAR 2.0
     * \param progress Optional progress dialog for user feedback
     * \return true if successful, false otherwise
     *
     * This orchestrates the complete import process and provides progress updates.
     */
    bool importProfile(const QString& sourcePath,
                      const QString& newProfileName,
                      ProgressDialog* progress = nullptr);
    
    /*!
     * \brief Get the last error message
     * \return Error message from last operation, or empty string
     */
    QString lastError() const { return m_lastError; }
    bool wasCancelled() const { return m_cancelled; }

    /*!
     * \brief Find the device a device folder of a file-based profile belongs to
     * \param machines   the devices of the profile being imported into
     * \param folderName name of the folder, without its path
     * \return the device, or nullptr if none matches
     *
     * OSCAR 1.7.1 names the folder "<loader>_<serial>", or "<loader>_<id in hex>" for a
     * device without a serial number, as oximeters and position sensors imported from
     * files usually are. That name is tried first. The looser tests after it are for
     * folders named some other way, and never match a device through an empty serial
     * number: an empty string is "contained" in every folder name, which used to send
     * the sessions of every device without a serial to one of them (GitLab #440).
     */
    static Machine* matchMachineFolder(const QList<Machine*>& machines, const QString& folderName);

    /*! \brief What a folder offered as the source of an import turns out to be */
    enum class SourceFolderKind {
        Oscar1Profile,      //!< An OSCAR 1.x profile folder (holds machines.xml): can be imported.
        Oscar2Data,         //!< An OSCAR 2 data folder, or a folder inside one.
        AboveOscar1Profile, //!< An OSCAR 1.x data or Profiles folder: the profiles are below it.
        Other               //!< Nothing recognised.
    };

    /*!
     * \brief Tell what kind of folder the user picked as the source of an import
     * \param path the folder picked
     * \return its kind; only SourceFolderKind::Oscar1Profile can be imported
     *
     * A folder with machines.xml is an OSCAR 1.x profile. Without it, the folder and the
     * two above it are looked at, nearest first, so the user can be told what they picked
     * (GitLab #479): oscar.db marks an OSCAR 2 data folder, whose profile folders are two
     * levels below it and never hold machines.xml; an OSCAR 1.x data folder, or its
     * Profiles folder, is one or two levels too high.
     */
    static SourceFolderKind classifySourceFolder(const QString& path);

public slots:
    /*! \brief Request cancellation of an in-progress import. Safe to call from a signal. */
    void cancel() { m_cancelled = true; }

signals:
    /*!
     * \brief Emitted when import progress changes
     * \param current Current progress value
     * \param total Maximum progress value
     * \param message Status message describing current operation
     */
    void progressChanged(int current, int total, const QString& message);
    
private:
    QString m_lastError;
    ProgressDialog* m_progress;
    bool m_cancelled;
    int m_totalSessions;
    int m_loadedSessions;
    QString m_lastEventFailFile;    // filename of the first session whose events failed to store
    QString m_lastEventFailDbError; // SQL error from that failure
    QElapsedTimer m_copyTimer;      // throttles progress updates during recursive file copy
    int m_copyFilesDone;            // files copied so far in current backup copy
    int m_copyFilesTotal;           // total files to copy (from pre-scan)
    
    // Phase 1: Copy folder structure
    bool copyProfileStructure(const QString& oldPath, const QString& newPath);
    bool copyJournalFolders(const QString& oldPath, const QString& newPath);
    bool copyDirectoryRecursively(const QString& sourcePath, const QString& destPath);
    int countFilesRecursively(const QString& path);
    
    // Phase 2: Load sessions from files
    bool loadSessionsFromFiles(Profile* profile, const QString& oldPath);
    bool loadMachineSessions(Machine* machine, const QString& oldMachinePath);
    
    // Phase 3: Migrate metadata
    bool migrateMetadata(Profile* profile, const QString& oldPath);
    bool migrateJournalFromSource(Profile* profile, const QString& sourcePath);
    
    // Phase 4: Calculate summaries
    bool calculateSummaries(Profile* profile);
    
    // Validation
    bool validateSourceProfile(const QString& path);
    
    // Rollback on failure
    bool rollbackImport(const QString& profilePath);
    
    // Helper to find machine by folder name; see matchMachineFolder()
    Machine* findMachineByFolderName(Profile* profile, const QString& folderName);

    // Read Sessions.info (primary) or Summaries.xml (fallback) from a 1.7.1 machine
    // folder and return a map of SessionID → enabled state (true = enabled).
    // Sessions.info is authoritative: 1.7.1 writes it on every exit; Summaries.xml
    // is only updated during SD card imports and can be stale.
    // Returns an empty map if neither file is found (all sessions treated as enabled).
    QHash<quint32, bool> readSummariesEnabledMap(const QString& machinePath);
    
    // Progress reporting helpers
    void reportProgress(int current, int total, const QString& message);

    // Migrate data from OSCAR 1.x data root (shared across all profiles)
    void copyLayoutSettings(const QString& sourceDataPath);
    bool migrateAppSettings(const QString& sourceDataPath);
};

#endif // PROFILEIMPORTER_H
