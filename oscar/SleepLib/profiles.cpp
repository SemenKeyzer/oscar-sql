/* SleepLib Profiles Implementation
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#define TEST_MACROS_ENABLEDoff
//#define DBDEBUG

#include "test_macros.h"

#include <QString>
#include <QDateTime>
#include <QSet>
#include <QDir>
#include <QMessageBox>
#include <QDebug>
#include <QProcess>
#include <QByteArray>
#include <QHostInfo>
#include <QApplication>
#include <QSettings>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

#include "preferences.h"
#include "profiles.h"
#include "machine.h"
#include "machine_common.h"
#include "journal.h"

#include "machine_loader.h"

#include "mainwindow.h"
#include "translation.h"
#include "version.h"
#include "performance_timer.h"

// Database integration
#include "../database/profile_repository.h"
#include "../database/machine_repository.h"
#include "../database/database_manager.h"
#include "../database/user_info_repository.h"
#include "../database/doctor_info_repository.h"
#include "../database/preferences_repository.h"
#include "calcs.h"
#include "../database/channel_repository.h"
#include "../database/channel_options_repository.h"
#include "channel_overrides.h"
#include "channel_store.h"
#include "../database/daily_summary_repository.h"
#include "../database/device_time_correction_repository.h"
#include "../database/event_data_repository.h"
#include "../database/respiratory_events_repository.h"
#include "../database/session_repository.h"
#include "../database/session_summaries_repository.h"
#include "../database/session_channels_repository.h"
#include "loader_plugins/bmc_loader.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>

extern MainWindow *mainwin;
extern bool openOk;
Preferences *p_pref;
Preferences *p_layout;
Profile *p_profile;

Profile::Profile(QString path, bool open)
  : is_first_day(true),
    m_opened(false),
    m_dataFormatError(false),
    m_database_id(0)
{
    p_name = STR_GEN_Profile;

    if (path.isEmpty()) {
        p_path = GetAppData();
    } else {
        p_path = path;
    }

    (*this)[STR_GEN_DataFolder] = p_path;
    path = path.replace("\\", "/");

    if (!p_path.endsWith("/")) {
        p_path += "/";
    }

    p_filename = p_path + p_name + STR_ext_XML;
    m_machlist.clear();

    if (open) {
        Open(p_filename);
    }

    Set(STR_GEN_DataFolder, QString("{home}/Profiles/{UserName}"));

    // Reset import warnings when running a new version of OSCAR
    init(STR_PREF_VersionString, getVersion().toString());
    Version prefVersion = Version((*this)[STR_PREF_VersionString].toString());
    if (prefVersion != getVersion()) {
        qDebug() << "  Resetting import warnings: version" << prefVersion << "to" << getVersion();
        Set(STR_PREF_VersionString, getVersion().toString());
        this->Erase(STR_IS_WarnOnUntestedMachine);
        this->Erase(STR_IS_WarnOnUnexpectedData);
    }

    doctor = new DoctorInfo(this);
    user = new UserInfo(this);
    cpap = new CPAPSettings(this);
    oxi = new OxiSettings(this);
    analysis = new AnalysisSettings(this);
    appearance = new AppearanceSettings(this);
    session = new SessionSettings(this);
    general = new UserSettings(this);

    if (open) {
        // IMPORTANT: Set username from path BEFORE loading from database
        // loadExtendedDataFromDatabase() looks up by username, so this must be set first
        QFileInfo pathInfo(p_path);
        QString username = pathInfo.dir().dirName();
        user->setUserName(username);

        OpenMachines();

        // A folder with Profile.xml is an OSCAR 1.x profile, opened as the source of an import
        // (ProfileImporter, MigrationManager) so its preferences can be copied into the
        // database. Open() above has read them from the XML. The database must not be read
        // here: a row with this name is the import's destination, or another profile, and its
        // values would replace the 1.x ones. OSCAR 2 profile folders have no Profile.xml.
        QString profileXmlPath = p_path + "Profile.xml";
        bool hasProfileXml = QFile::exists(profileXmlPath);

        if (hasProfileXml) {
            qDebug() << "Profile::Profile(): OSCAR 1.x profile, preferences read from Profile.xml";
        } else {
            // No Profile.xml, so this is a database-only profile
            ProfileRepository profileRepo;
            ProfileData profileData = profileRepo.findByUsername(user->userName());
            if (profileData.id > 0) {
                // Profile is in database, load extended data from it
                loadExtendedDataFromDatabase();
            } else {
                qDebug() << "Profile::Profile() - Profile not in database, using defaults";
            }
        }

        m_opened=true;
    }
}

Profile::~Profile()
{
    if (m_opened) {
        removeLock();
    }

    // delete device objects...
    for (auto & mach : m_machlist) {
        delete mach;
    }

    for (auto & day : daylist) {
        delete day;
    }

    delete user;
    delete doctor;
    delete cpap;
    delete oxi;
    delete analysis;
    delete appearance;
    delete session;
    delete general;
}

bool Profile::Save(QString filename)
{
    Q_UNUSED(filename)
    if (m_opened) {
        // IMPORTANT: Save profile to database FIRST so machines can reference it
        ProfileRepository profileRepo;
        ProfileData profileData = profileRepo.findByUsername(user->userName());
        
        if (profileData.id == 0) {
            // Create profile record first
            ProfileData newProfile;
            newProfile.username = user->userName();
            newProfile.dataFolder = QString("%PROFDIR%/") + user->userName();
            
            qint64 profileId = profileRepo.create(newProfile);
            if (profileId > 0) {
                qDebug() << "Profile::Save() - Created profile in database with ID" << profileId;
            } else {
                qWarning() << "Profile::Save() - Failed to create profile in database";
            }
        }
        
        // Now save to database (XML files commented out - data is in database)
        // bool xmlSuccess = Preferences::Save(filename);  // Disabled - profile.xml not needed
        bool machinesSuccess = StoreMachines();
        bool xmlSuccess = true;  // Return success since database save is what matters
        
        // IMPORTANT: Save each machine's session data
        for (Machine* m : m_machlist) {
            m->Save();  // This will save sessions to database
        }
        
        // Save extended data to database
        if (saveExtendedDataToDatabase()) {
            // A 1.x profile folder is never saved: import sources are only read, OSCAR 2
            // refuses a 1.x data folder (#201), and Profiles::Scan() loads only profiles listed
            // in the database (#448). A Profile.xml found here is therefore a stray copy in an
            // OSCAR 2 profile folder (left by in-place use before #201, or copied by hand). It
            // makes the constructor read the XML instead of the database, so remove it once
            // its values are in the database.
            QString profileXmlPath = p_path + "Profile.xml";
            if (QFile::exists(profileXmlPath)) {
                if (QFile::remove(profileXmlPath)) {
                    qDebug() << "Profile::Save() - Removed stray Profile.xml";
                } else {
                    qWarning() << "Profile::Save() - Failed to remove stray Profile.xml";
                }
            }
        }
        
        return xmlSuccess && machinesSuccess;
    } else return false;
}

void Profile::setFolder(const QString &path)
{
    // Same form as the constructor leaves: a trailing separator on the folder
    p_path = path;
    if (!p_path.endsWith("/")) {
        p_path += "/";
    }
    p_filename = p_path + p_name + STR_ext_XML;
}

bool Profile::removeLock()
{
    QString filename=p_path+"/lockfile";
    QFile file(filename);
    return file.remove();
}

QString Profile::checkLock()
{

    QString filename=p_path+"/lockfile";
    QFile file(filename);

    if (!file.exists())
        return QString();

    openOk = file.open(QFile::ReadOnly);
    QString lockhost = file.readLine(1024).trimmed();
    return lockhost;
}

// Properties for machines.xml:
const QString STR_PROP_Brand = "brand";
const QString STR_PROP_Model = "model";
const QString STR_PROP_Series = "series";
const QString STR_PROP_ModelNumber = "modelnumber";
const QString STR_PROP_SubModel = "submodel";
const QString STR_PROP_Serial = "serial";
const QString STR_PROP_DataVersion = "dataversion";
const QString STR_PROP_LastImported = "lastimported";
const QString STR_PROP_PurgeDate = "purgedate";

void Profile::addLock()
{
    QFile lockfile(p_path+"lockfile");
    openOk = lockfile.open(QFile::WriteOnly);
    QByteArray ba;
    ba.append(QHostInfo::localHostName().toUtf8());
    lockfile.write(ba);
    lockfile.close();
}

bool Profile::OpenMachines()
{
    if (m_machlist.size() > 0) {
        qCritical() << "Skipping redundant call to Profile::OpenMachines";
        return true;
    }

    // IMPORTANT: Set profile database ID FIRST, before loading machines
    // This ensures fresh imports can access profile ID even when no machines exist yet
    if (m_database_id == 0) {
        ProfileRepository profileRepo;
        QFileInfo pathInfo(p_path);
        QString username = pathInfo.dir().dirName();
        ProfileData profileData = profileRepo.findByUsername(username);
        if (profileData.id > 0) {
            m_database_id = profileData.id;
        } else {
            qDebug() << "Profile::OpenMachines(): Profile" << username << "not in database yet";
        }
    }

    // Try database first
    if (loadMachinesFromDatabase()) {
        return true;
    }

    // Unable to read machines (maybe there aren't any?)
    qWarning() << "Profile::OpenMachines(): Could not read machines from database (might be fresh profile)";
    return false; // loadMachinesFromXML();
}

bool Profile::loadMachinesFromDatabase()
{
    ProfileRepository profileRepo;
    MachineRepository machineRepo;

    // Extract username from path
    QFileInfo pathInfo(p_path);
    QString username = pathInfo.dir().dirName();

    // Find this profile in database
    ProfileData profileData = profileRepo.findByUsername(username);
    if (profileData.id == 0) {
        qDebug() << "Profile::loadMachinesFromDatabase(): Profile" << username << "not in database";
        return false;  // Profile not in database yet
    }
    
    // Set this profile's database ID
    m_database_id = profileData.id;

    // Get all machines for this profile
    QList<MachineData> machines = machineRepo.findByProfile(profileData.id);
    if (machines.isEmpty()) {
        qDebug() << "Profile::loadMachinesFromDatabase(): No machines in database for this profile";
        return false;  // No machines in database
    }


    // Create Machine objects from database
    for (const MachineData& data : machines) {
        MachineInfo info;
        info.type = (MachineType)data.machineType;
        info.loadername = data.loaderName;
        info.brand = data.brand;
        info.model = data.model;
        info.series = data.series;
        info.serial = data.serialNumber;
        info.modelnumber = data.modelNumber;
        info.lastimported = QDateTime::fromString(data.lastImported, Qt::ISODate);
        info.purgeDate = QDate::fromString(data.purgeDate, Qt::ISODate);
        info.version = data.dataVersion;
        
//        qDebug() << "Profile::loadMachinesFromDatabase(): Loading machine" << data.brand << data.model << "serial" << data.serialNumber

        // Parse properties from JSON
        if (!data.properties.isEmpty()) {
            QJsonDocument doc = QJsonDocument::fromJson(data.properties.toUtf8());
            if (doc.isObject()) {
                QJsonObject props = doc.object();
                for (auto it = props.begin(); it != props.end(); ++it) {
                    // toVariant() first: toString() gives "" for a number such as
                    // capabilities, which a later Machine::storeProperties() would then
                    // write back over the stored value (GitLab #420).
                    info.properties[it.key()] = it.value().toVariant().toString();
                }
            }
        }

        // Create machine
        Machine* m = CreateMachine(info, data.machineId);
        if (m) {
            // Set the database ID so sessions can reference it
            m->setDatabaseId(data.id);
            
            // IMPORTANT: If database has version 0, get correct version from loader
            int correctVersion = data.dataVersion;
            if (correctVersion == 0) {
                MachineLoader* loader = GetLoader(data.loaderName);
                if (loader) {
                    if (loader->Version() != correctVersion) { // Some loaders have their version number set to 0!
                        correctVersion = loader->Version();
                        qDebug() << "Profile::loadMachinesFromDatabase(): Database has version 0 for" << data.loaderName
                                << ", updating to loader version" << correctVersion;
                    
                        // Update database with correct version
                        MachineData updatedData = data;
                        updatedData.dataVersion = correctVersion;
                        machineRepo.update(updatedData);
                    }
                }
            }
            
            // Ensure in-memory version matches what it should be
            if (m->version() != correctVersion) {
                qDebug() << "Profile::loadMachinesFromDatabase(): Correcting machine version from" << m->version() << "to" << correctVersion;
                m->info.version = correctVersion;
            }
            
            if (!data.properties.isEmpty()) {
                // Properties already set via info.properties
            }
        }
    }

    return !m_machlist.isEmpty();
}
/***
bool Profile::loadMachinesFromXML()
{
    if (m_machlist.size() > 0) {
        qCritical() << "Skipping redundant call to Profile::OpenMachines";
        return true;
    }

    QString filename = p_path+"machines.xml";
    QFile file(filename);
    if (!file.open(QFile::ReadOnly)) {
        qWarning() << "Could not open" << filename.toLocal8Bit().data() << "for reading, error code" << file.error() << file.errorString();
        return false;
    }

    QDomDocument doc("machines.xml");

    if (!doc.setContent(&file)) {
        qWarning() << "Invalid XML Content in" << filename.toLocal8Bit().data();
        return false;
    }
    file.close();
    QDomElement root = doc.firstChild().toElement();

    if (root.tagName().toLower() != "machines") {
        qWarning() << "No Machines Tag in machines.xml";
        return false;
    }

    QDomElement elem = root.firstChildElement();

    while (!elem.isNull()) {
        QString pKey = elem.tagName();

        if (pKey.toLower() != "machine") {
            qWarning() << "Profile::OpenMachines() pKey!=\"machine\"";
            elem = elem.nextSiblingElement();
            continue;
        }

        int m_id;
        bool ok;
        m_id = elem.attribute("id", "").toInt(&ok);
        int mt;
        mt = elem.attribute("type", "").toInt(&ok);
        MachineType m_type = (MachineType)mt;

        QString m_class = elem.attribute("class", "");

        MachineInfo info;

        info.type = m_type;
        info.loadername = m_class;

        QHash<QString, QString> prop;

        QDomElement e = elem.firstChildElement();

        for (; !e.isNull(); e = e.nextSiblingElement()) {
            QString pKey = e.tagName();
            QString key = pKey.toLower();
            if (key == STR_PROP_Brand) {
                info.brand = e.text();
            } else if (key == STR_PROP_Model) {
                info.model = e.text();
            } else if (key == STR_PROP_ModelNumber) {
                info.modelnumber = e.text();
            } else if (key == STR_PROP_Serial) {
                info.serial = e.text();
            } else if (key == STR_PROP_Series) {
                info.series = e.text();
            } else if (key == STR_PROP_DataVersion) {
                info.version = e.text().toInt();
            } else if (key == STR_PROP_LastImported) {
                info.lastimported = QDateTime::fromString(e.text(), Qt::ISODate);
            } else if (key == STR_PROP_PurgeDate) {
                info.purgeDate = QDate::fromString(e.text(), Qt::ISODate);
            } else if (key == "properties") {
                QDomElement pe = e.firstChildElement();
                for (; !pe.isNull(); pe = pe.nextSiblingElement()) {
                    prop[pe.tagName()] = pe.text();
                }
            } else {
                // skip any old rubbish
                if ((key == "backuppath") || (key == "path") || (key == "submodel")) continue;

                prop[pKey] = e.text();
            }
        }

        Machine *m = nullptr;

        // Create device needs a profile passed to it..

        m = CreateMachine(info, m_id);

        if (m) m->info.properties = prop;

        elem = elem.nextSiblingElement();
    }

    return true;
}
***/

bool Profile::StoreMachines()
{
    // bool xmlSuccess = storeMachinesToXML();    // Disabled - machines.xml not needed (data in database)
    bool dbSuccess = storeMachinesToDatabase(); // Save to database
    bool xmlSuccess = true;  // Return success since database save is what matters

    return xmlSuccess && dbSuccess;  // Success if database works
}

bool Profile::storeMachinesToDatabase()
{
    ProfileRepository profileRepo;
    MachineRepository machineRepo;

    // Get or create profile record
    ProfileData profileData = profileRepo.findByUsername(user->userName());
    qint64 profileId = profileData.id;

    if (profileId == 0) {
        // Create profile record
        ProfileData newProfile;
        newProfile.username = user->userName();
        newProfile.dataFolder = QString("%PROFDIR%/") + user->userName();
        profileId = profileRepo.create(newProfile);

        if (profileId < 0) {
            qWarning() << "Profile::storeMachinesToDatabase: Failed to create database profile";
            return false;
        }
    }

    // Update/insert each machine
    for (Machine* m : m_machlist) {
        // A machine with a database ID already has its row (Machine::SaveToDatabase). Only its
        // properties may still need storing: some loaders (ResMed, Intellipap) write them into
        // info.properties directly, and this runs after every import (GitLab #420).
        if (m->getDatabaseId() > 0) {
            m->storeProperties();
            continue;
        }
        
        // Check if machine exists in database
        MachineData existing = machineRepo.findByProfileAndMachineId(profileId, m->id());

        MachineData machineData;
        machineData.profileId = profileId;
        machineData.machineId = m->id();
        machineData.loaderName = m->loaderName();
        machineData.machineType = m->type();
        machineData.brand = m->brand();
        machineData.model = m->model();
        machineData.series = m->series();
        machineData.serialNumber = m->serial();
        machineData.modelNumber = m->modelnumber();
        machineData.lastImported = m->lastImported().toString(Qt::ISODate);
        machineData.purgeDate = m->purgeDate().toString(Qt::ISODate);
        
        // Get current loader version if machine version is 0 (uninitialized)
        int machineVersion = m->version();
        if (machineVersion == 0) {
            MachineLoader* loader = GetLoader(m->loaderName());
            if (loader) {
                machineVersion = loader->Version();
                qDebug() << "Profile::storeMachinesToDatabase: Setting" << m->loaderName() << "version from loader:" << machineVersion;
                // IMPORTANT: Also update the machine object's version to prevent rebuild prompts
                m->info.version = machineVersion;
            }
        }
        machineData.dataVersion = machineVersion;

        // Convert properties to JSON
        if (!m->info.properties.isEmpty()) {
            QJsonObject propsJson;
            for (auto it = m->info.properties.begin(); it != m->info.properties.end(); ++it) {
                propsJson[it.key()] = it.value();
            }
            QJsonDocument doc(propsJson);
            machineData.properties = QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
        }

        if (existing.id > 0) {
            // Update existing
            machineData.id = existing.id;
            machineRepo.update(machineData);
            // IMPORTANT: Set the database ID so the machine knows it's already in DB
            m->setDatabaseId(existing.id);
            // update() leaves the properties column alone; merge them in separately.
            m->storeProperties();
        } else {
            // Insert new
            qint64 newId = machineRepo.create(machineData);
            if (newId > 0) {
                m->setDatabaseId(newId);
            }
        }
    }

    return true;
}
/***
bool Profile::storeMachinesToXML()
{
    QDomDocument doc("Machines");

    QDomElement mach = doc.createElement("machines");

    for (int i=0; i<m_machlist.size(); ++i) {
        Machine *m = m_machlist[i];

        QDomElement me = doc.createElement("machine");
        me.setAttribute("id", (int)m->id());
        me.setAttribute("type", (int)m->type());
        me.setAttribute("class", m->loaderName());

        QDomElement pe = doc.createElement("properties");
        me.appendChild(pe);

        for (QHash<QString, QString>::iterator j = m->info.properties.begin(); j != m->info.properties.end(); j++) {
            QDomElement pp = doc.createElement(j.key());
            pp.appendChild(doc.createTextNode(j.value()));
            pe.appendChild(pp);
        }

        QDomElement mp = doc.createElement(STR_PROP_Brand);
        mp.appendChild(doc.createTextNode(m->brand()));
        me.appendChild(mp);

        mp = doc.createElement(STR_PROP_Model);
        mp.appendChild(doc.createTextNode(m->model()));
        me.appendChild(mp);

        mp = doc.createElement(STR_PROP_ModelNumber);
        mp.appendChild(doc.createTextNode(m->modelnumber()));
        me.appendChild(mp);

        mp = doc.createElement(STR_PROP_Serial);
        mp.appendChild(doc.createTextNode(m->serial()));
        me.appendChild(mp);

        mp = doc.createElement(STR_PROP_Series);
        mp.appendChild(doc.createTextNode(m->series()));
        me.appendChild(mp);

        mp = doc.createElement(STR_PROP_DataVersion);
        mp.appendChild(doc.createTextNode(QString::number(m->version())));
        me.appendChild(mp);

        mp = doc.createElement(STR_PROP_LastImported);
        mp.appendChild(doc.createTextNode(m->lastImported().toString(Qt::ISODate)));
        me.appendChild(mp);

        mp = doc.createElement(STR_PROP_PurgeDate);
        mp.appendChild(doc.createTextNode(m->purgeDate().toString(Qt::ISODate)));
        me.appendChild(mp);

        mach.appendChild(me);
    }

    doc.appendChild(mach);

    QString filename = p_path+"machines.xml";
    QFile file(filename);
    if (!file.open(QFile::WriteOnly)) {
        qWarning() << "Could not open" << filename << "for writing, error code" << file.error() << file.errorString();
        return false;
    }

    file.write(doc.toByteArray());
    return true;
}
***/
qint64 Profile::diskSpaceSummaries()
{
    qint64 size = 0;
    for (auto & mach : m_machlist) {
        size += mach->diskSpaceSummaries();
    }
    return size;
}
qint64 Profile::diskSpaceEvents()
{
    qint64 size = 0;
    for (auto & mach : m_machlist) {
        size += mach->diskSpaceEvents();
    }
    return size;
}
qint64 Profile::diskSpaceBackups()
{
    qint64 size = 0;
    for (auto & mach : m_machlist) {
        size += mach->diskSpaceBackups();
    }
    return size;
}
qint64 Profile::diskSpace()
{
    return (diskSpaceSummaries()+diskSpaceEvents()+diskSpaceBackups());
}

void Profile::forceResmedPrefs()
{
        session->setBackupCardData(true);
        session->setDaySplitTime(QTime(12,0,0));
        session->setIgnoreShortSessions(0);
        session->setCombineCloseSessions(0);
        session->setLockSummarySessions(true);
        general->setPrefCalcPercentile(95.0);    // 95%
        general->setPrefCalcMiddle(0);           // Median (50%)
        general->setPrefCalcMax(1);              // 99.9th percentile max
}

#if defined(Q_OS_WIN)
class Environment
{
public:
    Environment();

    QStringList path();
    QString searchInDirectory(const QStringList & execs, QString directory);
    QString searchInPath(const QString &executable, const QStringList & additionalDirs = QStringList());

    QProcessEnvironment env;
};
Environment::Environment()
{
    env = QProcessEnvironment::systemEnvironment();
}

QStringList Environment::path()
{
    return env.value(QLatin1String("PATH"), "").split(';');
}

QString Environment::searchInDirectory(const QStringList & execs, QString directory)
{
    const QChar slash = QLatin1Char('/');

    if (directory.isEmpty())
        return QString();

    if (!directory.endsWith(slash))
        directory += slash;

    for (auto & exec : execs) {
        QFileInfo fi(directory + exec);
        if (fi.exists() && fi.isFile() && fi.isExecutable())
            return fi.absoluteFilePath();
    }
    return QString();
}

QString Environment::searchInPath(const QString &executable, const QStringList & additionalDirs)
{
    if (executable.isEmpty()) return QString();

    QString exec = QDir::cleanPath(executable);
    QFileInfo fi(exec);

    QStringList execs(exec);

    if (fi.suffix().isEmpty()) {
        QStringList extensions = env.value(QLatin1String("PATHEXT")).split(QLatin1Char(';'));

        foreach (const QString &ext, extensions) {
            QString tmp = executable + ext.toLower();
            if (fi.isAbsolute()) {
                if (QFile::exists(tmp))
                    return tmp;
            } else {
                execs << tmp;
            }
        }
    }

    if (fi.isAbsolute())
        return exec;

    QSet<QString> alreadyChecked;
    foreach (const QString &dir, additionalDirs) {
        if (alreadyChecked.contains(dir))
            continue;
        alreadyChecked.insert(dir);
        QString tmp = searchInDirectory(execs, dir);
        if (!tmp.isEmpty())
            return tmp;
    }

    if (executable.indexOf(QLatin1Char('/')) != -1)
        return QString();

    for (auto & p : path()) {
        if (alreadyChecked.contains(p))
            continue;
        alreadyChecked.insert(p);
        QString tmp = searchInDirectory(execs, QDir::fromNativeSeparators(p));
        if (!tmp.isEmpty())
            return tmp;
    }
    return QString();
}
#endif

// Borrowed from QtCreator (http://stackoverflow.com/questions/3490336/how-to-reveal-in-finder-or-show-in-explorer-with-qt)
void showInGraphicalShell(const QString & pathIn)
{

    // Mac, Windows support folder or file.
#if defined(Q_OS_WIN)
    QWidget * parent = NULL;
    Environment env;
    const QString explorer = env.searchInPath(QLatin1String("explorer.exe"));
    if (explorer.isEmpty()) {
        QMessageBox::warning(parent,
                             QObject::tr("Launching Windows Explorer failed"),
                             QObject::tr("Could not find explorer.exe in path to launch Windows Explorer."));
        return;
    }
    QString param;
    //if (!QFileInfo(pathIn).isDir())
        param = QLatin1String("/select,");
    param += QDir::toNativeSeparators(pathIn);
    QProcess::startDetached(explorer, QStringList(param));
#elif defined(Q_OS_MAC)
   // Q_UNUSED(parent)
    QStringList scriptArgs;
    scriptArgs << QLatin1String("-e")
               << QString::fromLatin1("tell application \"Finder\" to reveal POSIX file \"%1\"")
                                     .arg(pathIn);
    QProcess::execute(QLatin1String("/usr/bin/osascript"), scriptArgs);
    scriptArgs.clear();
    scriptArgs << QLatin1String("-e")
               << QLatin1String("tell application \"Finder\" to activate");
    QProcess::execute("/usr/bin/osascript", scriptArgs);
#else
    Q_UNUSED(pathIn);
    // we cannot select a file here, because no file browser really supports it...
    /*
    const QFileInfo fileInfo(pathIn);
    const QString folder = fileInfo.absoluteFilePath();
    const QString app = Utils::UnixUtils::fileBrowser(Core::ICore::instance()->settings());
    QProcess browserProc;
    const QString browserArgs = Utils::UnixUtils::substituteFileBrowserParameters(app, folder);
    if (debug)
        qDebug() <<  browserArgs;
    bool success = browserProc.startDetached(browserArgs);
    const QString error = QString::fromLocal8Bit(browserProc.readAllStandardError());
    success = success && error.isEmpty();
    if (!success) {
        QMessageBox::warning(NULL,STR_MessageBox_Error, tr("Could not find the file browser for your system, you will have to find your profile directory yourself.")+"\n\n"+error, QMessageBox::Ok);
    }*/
#endif
}

int dirCount(QString path)
{
    QDir dir(path);

    QStringList list = dir.entryList(QDir::NoDotAndDotDot | QDir::Files | QDir::Dirs);
    return list.size();
}

void Profile::DataFormatError(Machine *m)
{
    if (mainwin && mainwin->isBatchMode()) {
        MachineLoader *loader = lookupLoader(m);
        qCritical().noquote() << QString("Profile::DataFormatError: Machine '%1 %2' (serial %3) requires a database upgrade "
                                         "(data version %4 < loader version %5). Run OSCAR interactively to upgrade.")
                                     .arg(m->brand(), m->model(), m->serial())
                                     .arg(m->version())
                                     .arg(loader ? loader->Version() : 0);
        m_dataFormatError = true;
        return;
    }

    QString msg;

    msg = "<font size=+1>"+QObject::tr("OSCAR %1 needs to upgrade its database for %2 %3 %4").
            arg(getVersion().displayString()).
            arg(m->brand()).arg(m->model()).arg(m->serial())
            + "</font><br/><br/>";

    bool backups = false;
    if (p_profile->session->backupCardData()) {
        QString bpath = m->getBackupPath();
        int cnt = dirCount(bpath);
        if (cnt > 0) backups = true;
    }

    if (backups) {
        msg = msg + QObject::tr("<b>OSCAR maintains a backup of your devices data card that it uses for this purpose.</b>")+ "<br/><br/>";
        msg = msg + QObject::tr("<i>Your old device data should be regenerated provided this backup feature has not been disabled in preferences during a previous data import.</i>") + "<br/><br/>";
        // Some loaders can tell what their backup cannot restore in full; say so before
        // the purge. Empty for every loader that has nothing to add.
        MachineLoader * lossLoader = lookupLoader(m);
        const QString lossWarning = lossLoader ? lossLoader->rebuildLossWarning(m) : QString();
        qDebug() << "Profile::DataFormatError:" << m->loaderName() << "backup loss warning:"
                 << (lossWarning.isEmpty() ? QStringLiteral("none") : lossWarning);
        if (!lossWarning.isEmpty()) {
            msg = msg + lossWarning.toHtmlEscaped() + "<br/><br/>";
        }
        backups = true;
    } else {
        msg = msg + "<font size=+1>"+STR_MessageBox_Warning+":</font> "+QObject::tr("OSCAR does not yet have any automatic card backups stored for this device.") + "<br/><br/>";
        msg = msg + QObject::tr("This means you will need to import this device data again afterwards from your own backups or data card.") + "<br/><br/>";
    }

    msg += "<font size=+1>"+QObject::tr("Important:")+"</font> "+QObject::tr("Once you upgrade, you <font size=+1>cannot</font> use this profile with the previous version anymore.")+"<br/><br/>"+
            QObject::tr("If you are concerned, click No to exit, and backup your profile manually, before starting OSCAR again.")+ "<br/><br/>";
    msg = msg + "<font size=+1>"+QObject::tr("Are you ready to upgrade, so you can run the new version of OSCAR?")+"</font>";


    QMessageBox * question = new QMessageBox(QMessageBox::Warning, QObject::tr("Device Database Changes"), msg, QMessageBox::Yes | QMessageBox::No);
    question->setDefaultButton(QMessageBox::Yes);

    QFont font("Sans Serif", 11, QFont::Normal);

    question->setFont(font);

    if (question->exec() == QMessageBox::Yes) {
        if (!m->Purge(3478216)) {
            // Purge failed.. probably a permissions error.. let the user deal with it.
            QMessageBox::critical(nullptr, STR_MessageBox_Error,
                                  QObject::tr("Sorry, the purge operation failed, which means this version of OSCAR can't start.")+"\n\n"+
                                  QObject::tr("The device data folder needs to be removed manually.")+"\n\n"+
                                  QObject::tr("This folder currently resides at the following location:")+"\n\n"+
                                  QDir::toNativeSeparators(Get(p_preferences[STR_GEN_DataFolder].toString())), QMessageBox::Ok);
            QApplication::exit(-1);
        }
        // Note: I deliberately haven't added a Profile help for this
        if (backups) {
            MachineLoader * loader = lookupLoader(m);
            int c = mainwin->importCPAP(ImportPath(m->getBackupPath(), loader),
                                        QObject::tr("Rebuilding from %1 Backup").arg(m->brand()));
            if (c >= 0) {
                // Make sure the updated version gets saved, even if there were no sessions to import.
                mainwin->finishCPAPImport();
            }
        } else {
            if (!p_profile->session->backupCardData()) {
                // Automatic backups not available for Intellipap users yet, so don't taunt them..
                if (m->loaderName() != STR_MACH_Intellipap) {
                    if (QMessageBox::question(nullptr, STR_MessageBox_Question, QObject::tr("Would you like to switch on automatic backups, so next time a new version of OSCAR needs to do so, it can rebuild from these?"),
                                              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)) {
                        p_profile->session->setBackupCardData(true);
                    }
                }
            }
            QMessageBox::information(nullptr, STR_MessageBox_Information,
                                     QObject::tr("OSCAR will now start the import wizard so you can reinstall your %1 data.").arg(m->brand())
                                     ,QMessageBox::Ok, QMessageBox::Ok);
            mainwin->startImportDialog();
        }
        p_profile->Save();
        delete question;

    } else {
        delete question;
        m_dataFormatError = true;
        // User chose not to upgrade now — exit cleanly so no integrity check on restart.
        DatabaseManager::markCleanShutdown(DatabaseManager::instance().databasePath());
        QApplication::exit(0);
        return;
    }


    return;
}

void Profile::UnloadMachineData()
{
    for (auto & mach : m_machlist) {
        // Sessions in Days will be deleted by Day::~Day() below.
        // Sessions only in sessionlist (short/ignored sessions that AddSession()
        // kept for duplicate-import prevention but never added to a Day) must be
        // deleted here because sessionlist.clear() does not delete the pointers.
        QSet<Session*> sessionsInDays;
        for (auto & day : mach->day) {
            for (auto it = day->begin(); it != day->end(); ++it) {
                sessionsInDays.insert(*it);
            }
        }
        for (auto & sess : mach->sessionlist) {
            if (!sessionsInDays.contains(sess)) {
                delete sess;
            }
        }

        mach->sessionlist.clear();
        mach->day.clear();
    }

    for (auto & day : daylist) {
        delete day;
    }
    daylist.clear();

    removeLock();
}
//! \brief Whether a day produces a daily_summaries row. Mirrors calculateDailySummaries():
//!        only CPAP, oximetry, sleep-stage and position days do.
static bool isSummaryEligible(Day *day)
{
    return day && (day->hasEnabledSessions(MT_CPAP) ||
                   day->hasEnabledSessions(MT_OXIMETER) ||
                   day->hasEnabledSessions(MT_SLEEPSTAGE) ||
                   day->hasEnabledSessions(MT_POSITION));
}

void Profile::LoadMachineData(ProgressDialog *progress)
{
    addLock();

    // IMPORTANT: Ensure profile is in database BEFORE loading machines
    // This is required because Machine::SaveToDatabase() needs a valid profile ID
    ProfileRepository profileRepo;
    QString name = user->userName();
    ProfileData profileData = profileRepo.findByUsername(name);
    
    if (profileData.id == 0) {
        // Profile not in database yet, create it now
        qDebug() << "Profile::LoadMachineData() - Profile" << name << "not in database, creating it";
        
        ProfileData newProfile;
        newProfile.username = name;
        newProfile.dataFolder = QString("%PROFDIR%/") + name;
        newProfile.status = "active";
        
        qint64 profileId = profileRepo.create(newProfile);
        if (profileId > 0) {
            qDebug() << "Profile::LoadMachineData() - Created profile in database with ID" << profileId;
        } else {
            qWarning() << "Profile::LoadMachineData() - Failed to create profile" << name << "in database";
        }
    } else {
        qDebug() << "Profile::LoadMachineData() - Profile" << name << "already in database with ID" << profileData.id;
    }

    for (auto & mach : m_machlist) {
        // IMPORTANT: Save machine to database BEFORE Load() so sessions can reference it
        if (mach->getDatabaseId() == 0) {
            if (!mach->SaveToDatabase()) {
                qWarning() << "Profile::LoadMachineData() - Failed to save machine"
                          << mach->loaderName() << mach->serial() << "to database";
            } else {
                qDebug() << "Profile::LoadMachineData() - Saved machine" << mach->loaderName()
                        << mach->serial() << "to database with ID" << mach->getDatabaseId();
            }
        }
        
        // Load corrections before sessions so AddSession buckets by corrected time.
        if (Machine::isCorrectableType(mach->type()) && mach->getDatabaseId() > 0)
            Machine::reloadCorrectionsFromDb(mach);

        MachineLoader *loader = lookupLoader(mach);

        if (loader) {
            if (mach->version() < loader->Version()) {
                qDebug() << "LoadMachineData" << mach->loaderName() << "data format error, machine version" << mach->version() << "loader version" << loader->Version();
                if (progress) progress->hide();
                DataFormatError(mach);
                if (m_dataFormatError) {
                    return;
                }
                if (progress) progress->show();
            } else {
                try {
                    mach->Load(progress);
                } catch (OldDBVersion& e) {
                    qDebug() << "LoadMachineData" << mach->loaderName() << "load failure, machine version" << mach->version() << "loader version" << loader->Version();
                    Q_UNUSED(e)
                    if (progress) progress->hide();
                    DataFormatError(mach);
                    if (m_dataFormatError) {
                        return;
                    }
                    if (progress) progress->show();
                }
            }
        } else {
            mach->Load(progress);
        }
    }
    progress->setMessage(QObject::tr("Loading Channel Information"));
    loadChannels();
    
    // Check if journal data needs to be migrated from .000 files to database
    if (Journal::NeedsMigration(this)) {
        qDebug() << "Profile::LoadMachineData() - Journal data needs migration";
        progress->setMessage(QObject::tr("Migrating Journal Data to Database"));
        Journal::MigrateToDatabase(this);
    }
    
    // Calculate daily summaries for existing profile data if not already populated
    // This ensures the daily_summaries table has data when loading existing profiles
    // See: Session::StoreToDatabase() and Machine::finishAddingSessions()
    DailySummaryRepository summaryRepo;
    profileData = profileRepo.findByUsername(user->userName());
    
    if (profileData.id > 0) {
        // Check if we have any daily summaries for this profile
        int existingCount = summaryRepo.countDays(profileData.id, QDate(2000, 1, 1), QDate(2100, 12, 31));

        if (existingCount == 0) {
            qDebug() << "Profile::LoadMachineData() - No daily summaries found, calculating from existing data...";
            progress->setMessage(QObject::tr("Calculating Daily Summaries"));
            calculateDailySummaries();
        } else {
            // The table is populated but may be incomplete. The import-time summary
            // pass (finishAddingSessions() and the post-import call) skips the days
            // added by the most recent import — their freshly-imported in-memory Day
            // state does not yield a summary — while a clean reload from the database
            // computes them fine. Because this path historically only rebuilt when the
            // table was completely empty, those tail gaps were never repaired and
            // surfaced as a too-early "last day" in the CSV Export Wizard (issue #239).
            //
            // Reconcile now: fill any in-memory day that has summary-eligible data but
            // no daily_summaries row. The common (healthy) case is cheap — an in-memory
            // scan of daylist; the heavier database read and per-day recalculation run
            // only when a gap is actually detected.
            //
            // "Summary-eligible" (isSummaryEligible()) mirrors calculateDailySummaries():
            // only CPAP, oximetry, sleep-stage and position days ever produce a row. Days
            // with only enabled Journal (or other non-eligible) sessions are ignored so
            // they cannot make the count perpetually mismatch and re-trigger this scan on
            // every load.
            int expected = 0;
            for (auto it = daylist.begin(), end = daylist.end(); it != end; ++it) {
                if (isSummaryEligible(it.value())) expected++;
            }

            if (expected > existingCount) {
                qDebug() << "Profile::LoadMachineData() - daily_summaries incomplete: have"
                         << existingCount << "expected" << expected << "- reconciling gaps...";
                progress->setMessage(QObject::tr("Calculating Daily Summaries"));

                QSet<QString> haveSummary;
                const QList<DailySummaryData> rows = summaryRepo.findByProfile(profileData.id);
                for (const DailySummaryData &ds : rows) haveSummary.insert(ds.date);

                int filled = 0;
                for (auto it = daylist.begin(), end = daylist.end(); it != end; ++it) {
                    Day *day = it.value();
                    if (!isSummaryEligible(day)) continue;
                    if (haveSummary.contains(it.key().toString(Qt::ISODate))) continue;
                    if (summaryRepo.calculateAndStoreFromDay(day, profileData.id)) filled++;
                }
                qDebug() << "Profile::LoadMachineData() - Reconciled" << filled << "missing daily summaries";
            } else {
                qDebug() << "Profile::LoadMachineData() - Found" << existingCount << "existing daily summaries";
            }
        }

        // Rebuild of the respiratory_events rows when what they hold has changed (see
        // kRespiratoryEventRowsVersion: event times #461, event_type #464, SpO2 drop depth
        // #470); retried only if it failed. It comes before the #335 repair, which then finds
        // nothing left to do, because every row has just been rebuilt.
        if ((*this)[STR_PREF_RespiratoryEventRowsVersion].toInt() < kRespiratoryEventRowsVersion
                && repairRespiratoryEventTimes(profileData.id, progress)) {
            Set(STR_PREF_RespiratoryEventRowsVersion, kRespiratoryEventRowsVersion);
        }

        // One-time repair of rows duplicated before #335 was fixed. The flag is only set once
        // no affected sessions remain, so a failed or partial repair is retried next load.
        if (!(*this)[STR_PREF_RespiratoryEventsRepaired].toBool()
                && repairRespiratoryEvents(profileData.id, progress)) {
            Set(STR_PREF_RespiratoryEventsRepaired, true);
        }

        // One-time repair of BMC sessions stretched before #342 was fixed; retried only if it failed.
        if (!(*this)[STR_PREF_BmcSessionEndsRepaired].toBool()
                && repairBmcSessionEnds(profileData.id, progress)) {
            Set(STR_PREF_BmcSessionEndsRepaired, true);
        }

        // One-time rewrite of the summary tables' leak and percentile columns, which the
        // two tables used to fill differently (#212); retried only if it failed. It follows
        // the BMC repair, which re-saves sessions and so rewrites their summary rows.
        if (!(*this)[STR_PREF_SummaryStatisticsRepaired].toBool()
                && repairSummaryStatistics(profileData.id, progress)) {
            Set(STR_PREF_SummaryStatisticsRepaired, true);
        }

        // One-time rewrite of summary-only sessions' event counts in session_channels, which
        // were stored as whole numbers (0.28 events as 0); retried only if it failed. It
        // follows the #212 repair, which also rewrites daily summaries.
        if (!(*this)[STR_PREF_SessionChannelCountsRepaired].toBool()
                && repairSessionChannelCounts(profileData.id, progress)) {
            Set(STR_PREF_SessionChannelCountsRepaired, true);
        }

        // One-time switch to the rolling SpO2 baseline. A profile with a fixed baseline set keeps
        // it; the stored flags are recalculated either way, as earlier ones lack the drop depth.
        if (!(*this)[STR_PREF_SpO2BaselineMigrated].toBool()) {
            const int manual = oxi->baseSpO2Option();
            if ((manual >= 85) && (manual <= 99)) {
                oxi->setSpO2BaselineMethod(SBM_Manual);
                oxi->setSpO2ManualBaseline(manual);
            }
            if (recalculateOximetryEvents(progress)) {
                Set(STR_PREF_SpO2BaselineMigrated, true);
            }
        }
    } else {
        qWarning() << "Profile::LoadMachineData() - Cannot check daily summaries, profile not in database";
    }

    migrateLegacyClockDrift();
}

void Profile::migrateLegacyClockDrift()
{
    // Migrate legacy clockDrift preference to a single open-ended offset row (one-time, Bug 8 fix)
    if (cpap->clockDrift() != 0) {
        Machine* cpapMach = nullptr;
        for (Machine* mach : m_machlist) {
            if (mach->type() == MT_CPAP) { cpapMach = mach; break; }
        }
        if (cpapMach && cpapMach->getDatabaseId() > 0 && !cpapMach->day.isEmpty()) {
            qint64 driftMs = qint64(cpap->clockDrift()) * 1000LL;
            QDate earliest = *std::min_element(cpapMach->day.keyBegin(), cpapMach->day.keyEnd());
            DeviceTimeCorrectionRepository corrRepo;
            DeviceTimeCorrectionData migRow;
            migRow.machineId = cpapMach->getDatabaseId();
            migRow.dateFrom  = earliest.toString(Qt::ISODate);
            migRow.dateTo    = "";   // open-ended: covers all past and future sessions
            migRow.type      = "offset";
            migRow.offsetMs  = driftMs;
            migRow.reason    = "Migrated from legacy clockDrift preference";
            if (corrRepo.create(migRow) >= 0) {
                cpap->setClockDrift(0);
                // Save now, not at profile close: after a crash or kill the next start would
                // still read the old value and add the offset again (#441).
                if (!PreferencesRepository().savePreference(cpapMach->getProfileId(), "profile",
                                                            STR_CS_ClockDrift, 0)) {
                    qWarning() << "Profile::migrateLegacyClockDrift() - Failed to save ClockDrift";
                }
                Machine::reloadCorrectionsFromDb(cpapMach);
                qDebug() << "Profile::migrateLegacyClockDrift() - Migrated clockDrift" << driftMs
                         << "ms to open-ended offset row from" << earliest.toString(Qt::ISODate);
            }
        }
    }
}

void Profile::removeMachine(Machine * mach)
{
    if (m_machlist.removeAll(mach)) {

        QHash<QString, QHash<QString, Machine *> >::iterator mlit = MachineList.find(mach->loaderName());

        if (mlit != MachineList.end()) {
            QHash<QString, Machine *>::iterator mit = mlit.value().find(mach->serial());
            if (mit != mlit.value().end()) {
                mlit.value().erase(mit);
            }
        }
    }

}

Machine * Profile::lookupMachine(QString serial, QString loadername)
{
    auto mlit = MachineList.find(loadername);
    if (mlit != MachineList.end()) {
        auto mit = mlit.value().find(serial);
        if (mit != mlit.value().end()) {
            return mit.value();
        }
    }
    return nullptr;
}


Machine * Profile::CreateMachine(MachineInfo info, MachineID id)
{
    Machine *m = nullptr;

    auto mlit = MachineList.find(info.loadername);

    if (mlit != MachineList.end()) {
        auto mit = mlit.value().find(info.serial);
        if (mit != mlit.value().end()) {
            mit.value()->setInfo(info); // update info
            return mit.value();
        }
    }

    // Before we create, find any lost folder to get the old ID
    if ((id == 0) && ((info.type == MT_OXIMETER) || (info.type == MT_JOURNAL) || (info.type == MT_POSITION)|| (info.type == MT_SLEEPSTAGE))) {
        QString dataPath = Get("{" + STR_GEN_DataFolder + "}/");
        QDir dir(dataPath);
        QStringList namefilter(QString(info.loadername+"_*"));
        QStringList files = dir.entryList(namefilter, QDir::Dirs);
        if (files.size() > 0) {
            QString idstr = files[0].section("_",-1);
            bool ok;
            id = idstr.toInt(&ok, 16);
        }
    }

    // If we now have a machine_id, check whether an existing machine in MachineList has
    // the same internal ID under a different serial key.  This happens when a machine was
    // migrated from OSCAR 1.x with an empty serial and the loader now provides the real
    // serial: the DB-loaded machine lives under MachineList[loader][""] while the caller
    // passes the real serial.  Return the same object after re-indexing it so that we
    // don't end up with two machine objects pointing at the same database record.
    if (id != 0 && mlit != MachineList.end()) {
        for (auto it = mlit.value().begin(); it != mlit.value().end(); ++it) {
            if (it.value()->id() == id) {
                Machine* sameIdMachine = it.value();
                QString oldSerial = it.key();
                sameIdMachine->setInfo(info);
                if (oldSerial != info.serial) {
                    mlit.value()[info.serial] = sameIdMachine;
                    mlit.value().erase(it);
                }
                return sameIdMachine;
            }
        }
    }

    switch (info.type) {
    case MT_CPAP:
        m = new CPAP(this, id);
        break;
    case MT_SLEEPSTAGE:
        m = new SleepStage(this, id);
        break;
    case MT_OXIMETER:
        m = new Oximeter(this, id);
        break;
    case MT_POSITION:
        m = new PositionSensor(this, id);
        break;
    case MT_JOURNAL:
        m = new Machine(this, id);
        m->setType(MT_JOURNAL);
        break;
    default:
        m = new Machine(this, id);

        break;
    }

    m->setInfo(info);


    MachineList[info.loadername][info.serial] = m;
    AddMachine(m);

    return m;
}



void Profile::AddMachine(Machine *m)
{
    if (!m) {
        qWarning() << "Empty Machine in Profile::AddMachine()";
        return;
    }
    m_machlist.append(m);
}

void Profile::DelMachine(Machine *m)
{
    if (!m) {
        qWarning() << "Empty Machine in Profile::AddMachine()";
        return;
    }

    removeMachine(m);
}

Day *Profile::addDay(QDate date)
{
    auto dit = daylist.find(date);
    if (dit == daylist.end()) {
        dit = daylist.insert(date, new Day());
    }
    Day * day = dit.value();
    day->setDate(date);

    if (is_first_day) {
        m_first = m_last = date;
        is_first_day = false;
    }

    if (m_first > date) {
        m_first = date;
    }

    if (m_last < date) {
        m_last = date;
    }
    return day;
}

// Get Day record if data available for date and device type,
// and has enabled session data, else return nullptr
Day *Profile::GetGoodDay(QDate date, MachineType type)
{
    Day *day = GetDay(date, type);
    if (!day)
        return nullptr;

    // For a device match, find at least one enabled Session.

    for (auto & sess : day->sessions) {
        if (((type == MT_UNKNOWN) || (sess->type() == type)) && sess->enabled()) {
            day->OpenSummary();
            return day;
        }
    }

    // No enabled Sessions were found.
    return nullptr;
}

Day *Profile::FindGoodDay(QDate date, MachineType type)
{
    Day *day = FindDay(date, type);
    if (!day)
        return nullptr;

    // For a device match, find at least one enabled Session.
    for (auto & sess : day->sessions) {
        if (((type == MT_UNKNOWN) || (sess->type() == type)) && sess->enabled()) {
            return day;
        }
    }

    // No enabled Sessions were found.
    return nullptr;
}


Day *Profile::GetDay(QDate date, MachineType type)
{
    PERF_TIMER_SCOPE("Profile::GetDay()");
    auto di = daylist.find(date);
    if (di == daylist.end()) return nullptr;

    Day * day = di.value();

    if (type == MT_UNKNOWN) {
        day->OpenSummary();
        return day; // just want the day record
    }

    if (day->machines.contains(type)) {
        day->OpenSummary();
        return day;
    }

    return nullptr;
}

Day *Profile::FindDay(QDate date, MachineType type)
{
    auto di = daylist.find(date);
    if (di == daylist.end()) return nullptr;

    Day * day = di.value();

    if (type == MT_UNKNOWN) {
        return day; // just want the day record
    }

    if (day->machines.contains(type)) {
        return day;
    }

    return nullptr;
}


MachineLoader *GetLoader(QString name)
{
    QList<MachineLoader *> loaders = GetLoaders();

    for (auto & loader : loaders) {
        if (loader->loaderName() == name) {
            return loader;
        }
    }

    return nullptr;
}


// Returns a QVector containing all device objects regisered of type t
QList<Machine *> Profile::GetMachines(MachineType t)
{
    QList<Machine *> vec;

    for (auto & mach : m_machlist) {
        if (!mach) {
            qWarning() << "Profile::GetMachines() m == nullptr";
            continue;
        }

        MachineType mt = mach->type();

        if ((t == MT_UNKNOWN) || (mt == t)) {
            vec.push_back(mach);
        }
    }

    return vec;
}

Machine *Profile::GetMachine(MachineType t)
{
    QList<Machine *>vec = GetMachines(t);

    if (vec.size() == 0) {
        return nullptr;
    }

    // Find most recently imported device
    int idx = 0;

    for (int i=1; i < vec.size(); i++) {
        if (vec[i]->lastImported() > vec[idx]->lastImported())
            idx = i;
    }
    return vec[idx];
}

//bool Profile::trashMachine(Machine * mach)
//
//    QList<QDate> datelist;
//    QList<Day *> days;
//
//
//

bool Profile::unlinkDay(Day * day)
{
    // Find the key...
    for (auto it = daylist.begin(), it_end = daylist.end(); it != it_end; ++it) {
        if (it.value() == day) {
            daylist.erase(it);
            return true;
        }
    }
    return false;
}


QString SHA1(QString pass)
{
    return pass;
}

namespace Profiles {

QMap<QString, Profile *> profiles;

void Done()
{
    p_pref->Save();

    profiles.clear();
    delete p_pref;
    delete AppSetting;
    DestroyLoaders();
}

Profile *Get(QString name)
{
    auto it = profiles.find(name);
    if (it != profiles.end()) {
        return it.value();
    }

    return nullptr;
}

QString nameProblem(const QString& name)
{
    // A profile name becomes a folder under Profiles/, so it must be a single,
    // portable path component: nothing that climbs out of Profiles/ or that
    // Windows or macOS refuse in a file name.
    if (name.trimmed().isEmpty()) {
        return QObject::tr("The profile name is empty.");
    }
    if (name != name.trimmed()) {
        return QObject::tr("The profile name can't start or end with a space.");
    }
    if (name == QLatin1String(".") || name == QLatin1String("..") || name.endsWith(QLatin1Char('.'))) {
        return QObject::tr("The profile name can't be \".\", \"..\" or end with a dot.");
    }
    static const QString forbidden = QStringLiteral("/\\:*?\"<>|");
    for (const QChar c : name) {
        if (c.unicode() < 0x20 || forbidden.contains(c)) {
            return QObject::tr("The profile name can't contain any of these characters: %1").arg(forbidden);
        }
    }
    static const QRegularExpression reserved(
        QStringLiteral("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\\..*)?$"),
        QRegularExpression::CaseInsensitiveOption);
    if (reserved.match(name).hasMatch()) {
        return QObject::tr("\"%1\" is reserved by Windows and can't be used as a profile name.").arg(name);
    }
    return QString();
}

Profile *Create(QString name, const QString* in_path)
{
    // Check if profile name already exists in database (including missing profiles)
    ProfileRepository profileRepo;
    ProfileData existing = profileRepo.findByUsername(name);
    
    if (existing.id != 0) {
        // Profile name already exists in database
        if (existing.status == "missing") {
            // Profile is marked as missing - cannot reuse name
            QMessageBox::critical(nullptr, QObject::tr("Profile Name Conflict"),
                QObject::tr("A profile named '%1' already exists in the database but its directory is missing.").arg(name) + "\n\n" +
                QObject::tr("You cannot create a new profile with this name.") + "\n\n" +
                QObject::tr("Options:") + "\n" +
                QObject::tr("1. Choose a different profile name") + "\n" +
                QObject::tr("2. Restore the missing profile directory") + "\n" +
                QObject::tr("3. Use OSCAR's profile management tools to permanently remove the old profile"),
                QMessageBox::Ok);
            return nullptr;
        } else if (existing.status == "active") {
            // Active profile - this shouldn't happen if UI is working correctly
            QMessageBox::warning(nullptr, QObject::tr("Profile Already Exists"),
                QObject::tr("A profile named '%1' already exists and is active.").arg(name) + "\n\n" +
                QObject::tr("Please choose a different name."),
                QMessageBox::Ok);
            return nullptr;
        }
    }
    
    QString path;
    if (in_path == nullptr) {
        path = p_pref->Get("{home}/Profiles/") + name;
    } else {
        path = *in_path;
    }
    QDir dir(path);

    if (!dir.exists(path)) {
        dir.mkpath(path);
    }

    // schema::channel is global, mutated in place when a profile opens. Persist the
    // current profile's channel customisations before resetting so it can reload them
    // later; then reset to hardcoded defaults so the new profile doesn't inherit them.
    if (p_profile) {
        p_profile->saveChannels();
    }
    schema::resetChannels();

    p_profile = new Profile(path);
    profiles[name] = p_profile;
    p_profile->user->setUserName(name);
    p_profile->Set(STR_GEN_DataFolder, QString("{home}/Profiles/{") + QString(STR_UI_UserName) + QString("}"));

    Machine *m = new Machine(p_profile, 0);
    m->setType(MT_JOURNAL);
    MachineInfo info(MT_JOURNAL, 0, STR_MACH_Journal, "OSCAR", STR_MACH_Journal, QString(), m->hexid(), QString(), QDateTime::currentDateTime(), 0);

    m->setInfo(info);
    p_profile->AddMachine(m);

    p_profile->Save();

    // Check again after Save() - Profile::Save() may have already created it in database
    ProfileData checkAgain = profileRepo.findByUsername(name);
    if (checkAgain.id == 0) {
        // Profile::Save() didn't create it, so we create it here
        ProfileData newProfile;
        newProfile.username = name;
        newProfile.dataFolder = QString("%PROFDIR%/") + name;  // Portable path
        
        qint64 profileId = profileRepo.create(newProfile);
        if (profileId > 0) {
            qDebug() << "Profiles::Create() - Created profile in database with id" << profileId;
            
            // Now save the journal machine (storeMachinesToDatabase will find the profile)
            MachineRepository machineRepo;
            Machine* m = p_profile->GetMachine(MT_JOURNAL);
            if (m) {
                MachineData machineData;
                machineData.profileId = profileId;
                machineData.machineId = m->id();
                machineData.loaderName = m->loaderName();
                machineData.machineType = m->type();
                machineData.brand = m->brand();
                machineData.model = m->model();
                machineData.series = m->series();
                machineData.serialNumber = m->serial();
                machineData.modelNumber = m->modelnumber();
                machineData.lastImported = m->lastImported().toString(Qt::ISODate);
                machineData.dataVersion = m->version();
                
                machineRepo.create(machineData);
            }
        } else {
            qWarning() << "Profiles::Create() - Failed to create profile in database";
        }
    } else {
        if (existing.id != 0)  // zero is special first-user case
            qDebug() << "Profiles::Create() - Profile already exists in database with id" << existing.id;
    }

    return p_profile;
}

RenameResult Rename(Profile *profile, const QString &newName)
{
    if (!profile || newName.isEmpty()) {
        return RenameFolderFailed;
    }
    const QString oldName = profile->user->userName();
    if (oldName == newName) {
        return RenameOk;
    }

    QDir profilesDir(p_pref->Get("{home}/Profiles/"));
    ProfileRepository profileRepo;
    if (profilesDir.exists(newName) || profileRepo.findByUsername(newName).id != 0) {
        return RenameNameInUse;
    }

    // The folder goes first: it is the step most likely to fail (a file inside it open in
    // another program, no write permission), and it is easy to put back.
    if (!profilesDir.exists(oldName) || !profilesDir.rename(oldName, newName)) {
        qWarning() << "Profiles::Rename(): could not rename folder" << oldName << "to" << newName
                   << "in" << profilesDir.absolutePath();
        return RenameFolderFailed;
    }

    // A profile that was never saved has no row yet; its next Save() creates one under
    // the new name.
    ProfileData profileData = profileRepo.findByUsername(oldName);
    if (profileData.id != 0) {
        profileData.username = newName;
        profileData.dataFolder = QString("%PROFDIR%/") + newName;
        if (!profileRepo.update(profileData)) {
            qWarning() << "Profiles::Rename(): could not update the database row of" << oldName;
            if (!profilesDir.rename(newName, oldName)) {
                qWarning() << "Profiles::Rename(): could not put folder" << newName << "back to" << oldName;
            }
            return RenameDatabaseFailed;
        }
    }

    // Device data paths and database lookups are built from the user name on each use, so
    // these three are all the in-memory state there is. The lockfile of an open profile
    // moved with the folder.
    profile->user->setUserName(newName);
    profile->setFolder(profilesDir.filePath(newName));
    profiles.remove(profiles.key(profile, oldName));
    profiles[newName] = profile;

    if (AppSetting->profileName() == oldName) {
        AppSetting->setProfileName(newName);
    }

    qDebug() << "Profiles::Rename(): renamed profile" << oldName << "to" << newName;
    return RenameOk;
}

Profile *Get()
{
    // username lookup
    //getUserName()
    return profiles[getUserName()];;
}

int CleanupProfile(Profile *prof)
{
    // Migrate old per Profile settings that should have been put in program main preferences.
    QStringList migrateList;
    migrateList << STR_IS_Multithreading << STR_US_ShowPerformance << STR_US_ShowDebug
                << STR_US_ScrollDampening << STR_AS_CalendarVisible << STR_IS_CacheSessions
                << STR_AS_LineCursorMode << STR_AS_RightSidebarVisible << STR_AS_DailyPanelWidth
                << STR_US_ShowPerformance << STR_AS_GraphHeight << STR_AS_GraphSnapshots
                << STR_AS_AntiAliasing << STR_AS_LineThickness << STR_AS_UsePixmapCaching
                << STR_AS_SquareWave << STR_AS_RightPanelWidth << STR_US_TooltipTimeout
                << STR_AS_Animations << STR_AS_AllowYAxisScaling << STR_AS_GraphTooltips
                << STR_CS_UserEventPieChart << STR_AS_OverlayType
                #ifndef REMOVE_FITNESS
                << STR_AS_OverviewLinechartMode
                #endif
                ;

    int cnt = 0;
    for (auto & prf :migrateList) {
        if (prof->contains(prf)) {
            qDebug() << "Migrating profile preference" << prf;
            (*p_pref)[prf] = (*prof)[prf];
            prof->Erase(prf);
            cnt++;
        }
    }
    if (cnt > 0) {
        qDebug() << "Migrated" << cnt << "preferences for profile" << (*prof)[STR_UI_UserName];
        prof->Save();
    }
    return cnt;
}

/*! \brief Resolves the data folder a profiles row names, the same way for every caller. */
static QString resolveFolder(const ProfileData &data)
{
    return ProfileRepository::resolvePath(data.dataFolder, p_pref->Get("{home}/Profiles"));
}

QString folderOf(const QString &name)
{
    ProfileRepository profileRepo;
    const ProfileData data = profileRepo.findByUsername(name);
    if (data.id == 0) {
        return QString();
    }
    return resolveFolder(data);
}

LoadResult Load(const QString &name, bool createFolder)
{
    if (profiles.contains(name)) {
        return LoadOk;
    }

    ProfileRepository profileRepo;
    const ProfileData data = profileRepo.findByUsername(name);
    if (data.id == 0) {
        qWarning() << "Profiles::Load(): no profile named" << name << "in the database";
        return LoadNotInDatabase;
    }

    const QString profilePath = resolveFolder(data);
    QDir dir(profilePath);
    bool markedMissing = (data.status == "missing");

    if (!dir.exists()) {
        // A row without a name (left by a cancelled import) resolves to the Profiles
        // directory itself. That is not a profile's folder: never report it as one that
        // could be created.
        const QString profilesBase = QDir::cleanPath(p_pref->Get("{home}/Profiles"));
        if (name.isEmpty() || QDir::cleanPath(profilePath) == profilesBase) {
            qWarning() << "Profiles::Load(): profile row" << data.id << "names no folder of its own:" << profilePath;
            return LoadBadFolder;
        }

        // Remember that the folder is gone, whether or not it is about to be made: if
        // making it fails the row must still say so.
        if (!markedMissing) {
            profileRepo.updateStatus(data.id, "missing");
            markedMissing = true;
            qWarning() << "Marked profile" << data.username << "as 'missing' in database";
        }

        if (!createFolder) {
            qWarning() << "Profile directory does not exist:" << profilePath;
            qWarning() << "Skipping profile" << data.username << "- directory is missing";
            return LoadFolderMissing;
        }

        if (!QDir().mkpath(profilePath)) {
            qWarning() << "Profiles::Load(): could not create profile directory" << profilePath;
            return LoadCreateFailed;
        }
        qDebug() << "Profiles::Load(): created empty profile directory" << profilePath;
    }

    // The directory exists: a profile marked missing (now, or by an earlier run) is back
    if (markedMissing) {
        profileRepo.updateStatus(data.id, "active");
        qDebug() << "Profiles::Load():" << data.username << "directory is there - marked as 'active'";
    }

    Profile *prof = new Profile(profilePath);

    // The constructor takes the name from the folder; the database's is the one that counts
    const QString profUsername = prof->user->userName();
    if (data.username != profUsername) {
        qDebug() << "Profiles::Load(): Updating profile username from" << profUsername << "to" << data.username;
        prof->user->setUserName(data.username);
    }

    profiles[data.username] = prof;

    // Migrate any old settings
    CleanupProfile(prof);

    return LoadOk;
}

/**
 * @brief Scan Profile directory loading user profiles
 * 
 * Loads the profiles listed in the database, each through Load(). A profile whose folder has
 * gone is marked "missing" and not loaded; a folder without a database row is ignored.
 */
void Scan()
{
    profiles.clear();

    // Keep channel_defaults equal to this build's code defaults before any profile is used,
    // then turn any pre-v20 stored channel copies (from an upgrade, a restore or a 1.x
    // import) into overrides, for every profile. This runs before the Profile objects are
    // made below, so each reads the ChannelsDatImported mark the conversion may have set.
    if (DatabaseManager::instance().isOpen()) {
        ChannelStore::syncDefaults();
        ChannelStore::convertLegacyRows();
    }

    // Try database first
    ProfileRepository profileRepo;
    QList<ProfileData> dbProfiles = profileRepo.findAll();
    
    if (!dbProfiles.isEmpty()) {
        qDebug() << "Profiles::Scan() - Loading" << dbProfiles.size() << "profiles from database";

        // Load() decides what a missing folder means; it never creates one from here
        for (const ProfileData& data : dbProfiles) {
            Load(data.username);
        }

        qDebug() << "Profiles::Scan() - Loaded" << profiles.size() << "profiles from database";
        return;
    }

    // The profile list is the database's. A folder under Profiles without a row is not a
    // profile: it is left over (a failed delete, a copy made by hand) and is not loaded (#448).
    qDebug() << "Profiles::Scan() - No profiles in database";
}


} // namespace Profiles


// Returns a list of all days records matching device type between start and end date
QList<Day *> Profile::getDays(MachineType mt, QDate start, QDate end)
{
    QList<Day *> list;

    if (!start.isValid()) {
        return list;
    }

    if (!end.isValid()) {
        return list;
    }

    QDate date = start;

    if (date.isNull()) {
        return list;
    }

    QMap<QDate, Day *>::iterator it;

    do {
        it = daylist.find(date);
        if (it != daylist.end()) {
            Day *day = it.value();
            if (mt != MT_UNKNOWN) {
                if (day->hasEnabledSessions(mt)) {
                    list.push_back(day);
                }
            } else {
                if (day->hasEnabledSessions()) {
                    list.push_back(day);
                }
            }
        }
        date = date.addDays(1);
    } while (date <= end);

    return list;
}

// Counts number of days in range with data for specified device type
int Profile::countDays(MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        return 0;
    }

    if (!end.isValid()) {
        return 0;
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    int days = 0;

    do {
        Day *day = FindGoodDay(date, mt);

        if (day) {
            days++;
        }

        date = date.addDays(1);
    } while (date <= end);

    return days;

}

int Profile::countCompliantDays(MachineType mt, QDate start, QDate end)
{
    PERF_TIMER_SCOPE("Profile::countCompliantDays()");
    EventDataType compliance = cpap->complianceHours();

    if (!start.isValid()) {
        return 0;
    }

    if (!end.isValid()) {
        return 0;
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    int days = 0;

    do {
        Day *day = FindGoodDay(date, mt);

        if (day) {
            if (day->hours(mt) >= compliance) { days++; }   // compliant days includes the value specified.
        }

        date = date.addDays(1);
    } while (date <= end);

    return days;
}


// Count number of events of type code in period
EventDataType Profile::calcCount(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    double val = 0;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            val += day->count(code);
        }

        date = date.addDays(1);
    } while (date <= end);

    return val;
}

double Profile::calcSum(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    double val = 0;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            val += day->sum(code);
        }

        date = date.addDays(1);
    } while (date <= end);

    return val;
}

EventDataType Profile::calcHours(MachineType mt, QDate start, QDate end)
{
    PERF_TIMER_SCOPE("Profile::calcHours()");
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    double val = 0;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            val += day->hours(mt);
        }

        date = date.addDays(1);
    } while (date <= end);

    return val;
}

EventDataType Profile::calcAboveThreshold(ChannelID code, EventDataType threshold, MachineType mt,
                                 QDate start, QDate end)
{
    PERF_TIMER_SCOPE("Profile::calcAboveThreshold");
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }
/***
 *   SQL approach cannot work because the database stores EventList value summaries as hash keys (0-4) for efficiency,
 *   not actual physical values (200-300). This makes threshold queries impossible at the SQL level.
 *   The in-memory optimization achieves the same goal with superior performance.
 ***/

    EventDataType val = 0;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            val += day->timeAboveThreshold(code, threshold);
        }

        date = date.addDays(1);
    } while (date <= end);

    return val;
}

EventDataType Profile::calcBelowThreshold(ChannelID code, EventDataType threshold, MachineType mt,
                                 QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    EventDataType val = 0;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            val += day->timeBelowThreshold(code, threshold);
        }

        date = date.addDays(1);
    } while (date <= end);

    return val;
}

Day * Profile::findSessionDay(Session * session)
{
    for (auto it=p_profile->daylist.begin(),it_end = p_profile->daylist.end(); it != it_end; ++it) {
        Day *day = it.value();
        for (auto & sess : day->sessions) {
            if (sess == session) {
                return day;
            }
        }
    }
    return nullptr;
}


EventDataType Profile::calcAvg(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    double val = 0;
    int cnt = 0;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            if (!day->summaryOnly() || day->hasData(code, ST_AVG)) {
                val += day->sum(code);
                cnt += day->count(code);
            }
        }

        date = date.addDays(1);
    } while (date <= end);

    if (!cnt) {
        return 0;
    }

    return val / float(cnt);
}

EventDataType Profile::calcWavg(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    double val = 0, tmp, tmph, hours = 0;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            // A night that recorded nothing on the channel is left out: it added its hours
            // to the divisor and nothing to the total, so the average fell (GitLab #438).
            if ((!day->summaryOnly() || day->hasData(code, ST_WAVG)) && day->channelHasRecordedData(code)) {
                // Weight by the hours of the device type asked for. day->hours() also
                // counts other devices used that night (an oximeter beside the CPAP).
                tmph = (mt == MT_UNKNOWN) ? day->hours() : day->hours(mt);
                tmp = day->wavg(code);
                val += tmp * tmph;
                hours += tmph;
            }
        }

        date = date.addDays(1);
    } while (date <= end);

    if (!hours) {
        return 0;
    }

    val = val / hours;
    return val;
}

EventDataType Profile::calcMin(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    bool first = true;

    double min = 0, tmp;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            // A night that recorded nothing on the channel would give 0 (GitLab #438).
            if ((!day->summaryOnly() || day->hasData(code, ST_MIN)) && day->channelHasRecordedData(code)) {
                tmp = day->Min(code);

                if (first || (min > tmp)) {
                    min = tmp;
                    first = false;
                }
            }

        }

        date = date.addDays(1);
    } while (date <= end);

    if (first) {
        min = 0;
    }

    return min;
}
EventDataType Profile::calcMax(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    bool first = true;
    double max = 0, tmp;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            // As calcMin(): only nights that recorded the channel (GitLab #438).
            if ((!day->summaryOnly() || day->hasData(code, ST_MAX)) && day->channelHasRecordedData(code)) {
                tmp = day->Max(code);

                if (first || (max < tmp)) {
                    max = tmp;
                    first = false;
                }
            }
        }

        date = date.addDays(1);
    } while (date <= end);

    if (first) {
        max = 0;
    }

    return max;
}
EventDataType Profile::calcSettingsMin(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    bool first = true;
    double min = 0, tmp;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            tmp = day->settings_min(code);

            if (first || (min > tmp)) {
                min = tmp;
                first = false;
            }
        }

        date = date.addDays(1);
    } while (date <= end);

    if (first) {
        min = 0;
    }

    return min;
}

EventDataType Profile::calcSettingsMax(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    bool first = true;
    double max = 0, tmp;

    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            tmp = day->settings_max(code);

            if (first || (max < tmp)) {
                max = tmp;
                first = false;
            }
        }

        date = date.addDays(1);
    } while (date <= end);

    if (first) {
        max = 0;
    }

    return max;
}

struct CountSummary {
    CountSummary(EventStoreType v) : val(v), count(0), time(0) {}
    EventStoreType val;
    EventStoreType count;
    quint32 time;
};

EventDataType Profile::calcPercentile(ChannelID code, EventDataType percent, MachineType mt,
                                      QDate start, QDate end)
{
    if (!start.isValid()) {
        start = LastGoodDay(mt);
    }

    if (!end.isValid()) {
        end = LastGoodDay(mt);
    }

    QDate date = start;

    if (date.isNull()) {
        return 0;
    }

    QMap<EventDataType, qint64> wmap;
    QMap<EventDataType, qint64>::iterator wmi;

    QHash<ChannelID, QHash<EventStoreType, EventStoreType> >::iterator vsi;
    QHash<ChannelID, QHash<EventStoreType, quint32> >::iterator tsi;
    EventDataType gain;
    EventDataType value;
    int weight;

    qint64 SN = 0;
    bool timeweight;
    bool summaryOnly = true;
    do {
        Day *day = GetGoodDay(date, mt);

        if (day) {
            if (day->summaryOnly()) {
                date = date.addDays(1);
                continue;
            }

            summaryOnly = false;

            // why was this nested like this???
            for (auto & sess : day->sessions) {
                if (!sess->enabled()) {
                    continue;
                }

                gain = sess->m_gain[code];

                if (!gain) { gain = 1; }

                vsi = sess->m_valuesummary.find(code);

                if (vsi == sess->m_valuesummary.end()) { continue; }

                tsi = sess->m_timesummary.find(code);
                timeweight = (tsi != sess->m_timesummary.end());

                QHash<EventStoreType, EventStoreType> &vsum = vsi.value();
                QHash<EventStoreType, quint32> &tsum = tsi.value();

                if (timeweight) {
                    for (auto k=tsum.begin(), tsumend=tsum.end(); k != tsumend; k++) {
                        weight = k.value();
                        value = EventDataType(k.key()) * gain;

                        SN += weight;
                        wmi = wmap.find(value);

                        if (wmi == wmap.end()) {
                            wmap[value] = weight;
                        } else {
                            wmi.value() += weight;
                        }
                    }
                } else {
                    for (auto k=vsum.begin(), vsumend=vsum.end(); k!=vsumend; k++) {
                        weight = k.value();
                        value = EventDataType(k.key()) * gain;

                        SN += weight;
                        wmi = wmap.find(value);

                        if (wmi == wmap.end()) {
                            wmap[value] = weight;
                        } else {
                            wmi.value() += weight;
                        }
                    }
                }
            }
        }

        date = date.addDays(1);
    } while (date <= end);


    if (summaryOnly) {
        // abort percentile calculation, there is not enough data
        return 0;
    }

    QVector<ValueCount> valcnt;

    // Build sorted list of value/counts
    for (wmi = wmap.begin(); wmi != wmap.end(); wmi++) {
        ValueCount vc;
        vc.value = wmi.key();
        vc.count = wmi.value();
        vc.p = 0;
        valcnt.push_back(vc);
    }

    // sort by weight, then value
    std::sort(valcnt.begin(), valcnt.end());

    //double SN=100.0/double(N); // 100% / overall sum
    double p = 100.0 * percent;

    double nth = double(SN) * percent; // index of the position in the unweighted set would be
    double nthi = floor(nth);

    qint64 sum1 = 0, sum2 = 0;
    qint64 w1, w2 = 0;
    double v1 = 0, v2 = 0;

    int N = valcnt.size();
    int k = 0;

    for (k = 0; k < N; k++) {
        v1 = valcnt[k].value;
        w1 = valcnt[k].count;
        sum1 += w1;

        if (sum1 > nthi) {
            return v1;
        }

        if (sum1 == nthi) {
            break; // boundary condition
        }
    }

    if (k >= N) {
        return v1;
    }

    v2 = valcnt[k + 1].value;
    w2 = valcnt[k + 1].count;
    sum2 = sum1 + w2;
    // value lies between v1 and v2

    double px = 100.0 / double(SN); // Percentile represented by one full value

    // calculate percentile ranks
    double p1 = px * (double(sum1) - (double(w1) / 2.0));
    double p2 = px * (double(sum2) - (double(w2) / 2.0));

    // calculate linear interpolation
    double v = v1 + ((p - p1) / (p2 - p1)) * (v2 - v1);

    //  p1.....p.............p2
    //  37     55            70

    return v;
}

// Lookup first day record of the specified device type, or return the first day overall if MT_UNKNOWN
QDate Profile::FirstDay(MachineType mt)
{
    if ((mt == MT_UNKNOWN) || (!m_last.isValid()) || (!m_first.isValid())) {
        return m_first;
    }

    QDate d = m_first;

    do {
        if (FindDay(d, mt) != nullptr) {
            return d;
        }

        d = d.addDays(1);
    } while (d <= m_last);

    return m_last;
}

// Lookup last day record of the specified device type, or return the last day overall if MT_UNKNOWN
QDate Profile::LastDay(MachineType mt)
{
    if ((mt == MT_UNKNOWN) || (!m_last.isValid()) || (!m_first.isValid())) {
        return m_last;
    }

    QDate d = m_last;

    do {
        if (FindDay(d, mt) != nullptr) {
            return d;
        }

        d = d.addDays(-1);
    } while (d >= m_first);

    return m_first;
}

QDate Profile::FirstGoodDay(MachineType mt)
{
    if (mt == MT_UNKNOWN) {
        return FirstDay();
    }

    QDate d = FirstDay(mt);
    QDate l = LastDay(mt);

    // No data for this type can yield an inverted typed range.
    if (!d.isValid() || !l.isValid() || (d > l)) {
        return QDate();
    }

    do {
        if (FindGoodDay(d, mt) != nullptr) {
            return d;
        }

        d = d.addDays(1);
    } while (d <= l);

    return l; //m_last;
}
QDate Profile::LastGoodDay(MachineType mt)
{
    if (mt == MT_UNKNOWN) {
        return FirstDay();
    }

    QDate d = LastDay(mt);
    QDate f = FirstDay(mt);

    // No data for this type can yield an inverted typed range.
    if (!(d.isValid() && f.isValid()) || (d < f)) {
        return QDate();
    }

    do {
        if (FindGoodDay(d, mt) != nullptr) {
            return d;
        }

        d = d.addDays(-1);
    } while (d >= f);

    return f;
}

bool Profile::channelAvailable(ChannelID code)
{
    for (auto & mach : m_machlist) {
        if (mach->hasChannel(code))
            return true;
    }
    return false;
}

bool Profile::channelHasRecordedData(ChannelID code, MachineType mt, QDate start, QDate end)
{
    if (!start.isValid() || !end.isValid()) {
        return false;
    }

    // Newest first: a channel in current use is found on the first day looked at.
    for (QDate date = end; date >= start; date = date.addDays(-1)) {
        Day *day = GetGoodDay(date, mt);
        if ((day != nullptr) && day->channelHasRecordedData(code)) {
            return true;
        }
    }

    return false;
}

QList<Day *> Profile::oximetryDays(QDate start, QDate end)
{
    QList<Day *> days;
    if (!start.isValid() || !end.isValid()) {
        return days;
    }

    for (auto it = daylist.lowerBound(start); (it != daylist.end()) && (it.key() <= end); ++it) {
        Day *day = it.value();
        if (day == nullptr) {
            continue;
        }
        day->OpenSummary();
        if (day->hasRecordedOximetry()) {
            days.append(day);
        }
    }

    return days;
}

bool Profile::hasChannel(ChannelID code)
{
    QDate d = LastDay();
    QDate f = FirstDay();

    if (!(d.isValid() && f.isValid())) {
        return false;
    }

    QMap<QDate, Day *>::iterator dit;

    bool found = false;

    do {
        dit = daylist.find(d);

        if (dit != daylist.end()) {
            Day *day = dit.value();


            if (day->channelHasData(code)) {
                found = true;
                break;
            }
        }

        d = d.addDays(-1);
    } while (d >= f);

    return found;
}

const quint16 chandata_version = 1;

/*
 * Saves the profile's channel overrides: for every channel, the overridable fields that
 * differ from the code defaults (ChannelOverrides::diff). A channel with no differences
 * has no row, so an override set back to its default is removed. Rows of channels this
 * build does not know, or that have no defaults snapshot yet, are kept. Also mirrors the
 * code-defined option labels of LOOKUP channels into channel_options, as before, for SQL
 * scripts and backups.
 */
void Profile::saveChannels()
{
    ProfileRepository profileRepo;
    const qint64 profileId = profileRepo.findByUsername(user->userName()).id;
    if (profileId == 0) {
        qWarning() << "Profile: Cannot save channels, profile not in database";
        return;
    }

    ChannelOptionsRepository optionsRepo;
    QList<ChannelOverrideRow> rows;
    QSet<ChannelID> knownIds;
    QSet<QString> knownCodes;
    for (schema::Channel *chan : std::as_const(schema::channel.channels)) {
        if (!chan->m_options.isEmpty()) {
            optionsRepo.saveBatch(chan->id(), chan->m_options);
        }

        // Without a defaults snapshot diff() cannot tell an override from a default and
        // reports none; listing such a channel as known would delete its stored override.
        if (!chan->hasDefaults()) {
            continue;
        }
        knownIds.insert(chan->id());
        knownCodes.insert(chan->code());

        ChannelOverrideRow row;
        row.channelId = chan->id();
        row.channelCode = chan->code();
        row.values = ChannelOverrides::diff(*chan);
        if (!row.values.isEmpty()) {
            rows.append(row);
        }
    }

    if (ChannelRepository().replaceOverrides(profileId, rows, knownIds, knownCodes)) {
        qDebug() << "Profile: Saved" << rows.size() << "channel overrides to database";
    } else {
        qWarning() << "Profile: Failed to save channel overrides to database";
    }
}

// Original file-based implementation
void Profile::saveChannelsToDat()
{
    QString filename = Get("{DataFolder}/") + "channels.dat";
    QFile f(filename);
    qDebug() << "Saving Channel States";
    openOk = f.open(QFile::WriteOnly);
    QDataStream out(&f);
    out.setVersion(QDataStream::Qt_4_6);
    out.setByteOrder(QDataStream::LittleEndian);

    out << (quint32)magic;
    out << (quint16)chandata_version;

    QSettings settings;
    (*p_profile)[STR_PREF_Language] = settings.value(LangSetting, "").toString();

    quint16 size = schema::channel.channels.size();
    out << size;

    for (auto it = schema::channel.channels.begin(),it_end = schema::channel.channels.end(); it != it_end; ++it) {
        schema::Channel * chan = it.value();
        out << it.key();
        out << chan->code();
        out << chan->enabled();
        out << chan->defaultColor();
        out << chan->fullname();
        out << chan->label();
        out << chan->description();
        out << chan->lowerThreshold();
        out << chan->lowerThresholdColor();
        out << chan->upperThreshold();
        out << chan->upperThresholdColor();
        out << chan->showInOverview();
    }

    f.close();

}

/*
 * Imports an OSCAR 1.x channels.dat (from channelsDatDir, or the profile's data folder)
 * through the same path as the pre-v20 database copies: its rows are stored in
 * channels_legacy for this profile and ChannelStore::convertLegacyRows() turns them into
 * overrides (which also marks the profile ChannelsDatImported). No schema::Channel is
 * changed, so neither the open profile nor any other profile picks up these values.
 * Returns false when there is no readable file, the profile has no database row, the
 * rows cannot be stored, or this profile's conversion failed (its rows then stay in
 * channels_legacy and are converted at a later start).
 */
bool Profile::migrateChannelsToDatabase(const QString& channelsDatDir)
{
    const QString dir = channelsDatDir.isEmpty() ? Get("{DataFolder}") : channelsDatDir;
    const QList<ChannelData> rows = readChannelsDat(dir);
    if (rows.isEmpty()) {
        qDebug() << "Profile: No channels.dat to import in" << dir;
        return false;
    }

    const qint64 profileId = ProfileRepository().findByUsername(user->userName()).id;
    if (profileId == 0) {
        qDebug() << "Profile: Cannot import channels.dat, profile not in database yet";
        return false;
    }

    qDebug() << "Profile: Importing" << rows.size() << "channels from channels.dat";
    if (!ChannelRepository().insertLegacy(profileId, rows)) {
        qWarning() << "Profile: Failed to store the channels.dat rows for conversion";
        return false;
    }
    QSet<qint64> failed;
    // The bundled names list; if it cannot be used, nothing is converted and this profile is
    // reported as failed, so it stays unmarked.
    ChannelStore::convertLegacyRows(ChannelOverrides::ShippedLookup(), &failed);
    if (failed.contains(profileId)) {
        qWarning() << "Profile: Converting the channels.dat rows failed; they are kept for the next start";
        return false;
    }
    return true;
}

/*
 * Loads the profile's channel settings: every channel back to its code defaults, then
 * the profile's overrides on top, matched as ChannelStore::findChannel() does. An
 * override row for a channel this build does not know is skipped (and kept in the
 * database). Channels with no option labels in code take any stored in channel_options.
 * Finally the preference-driven thresholds are re-applied.
 *
 * A profile not yet marked ChannelsDatImported first imports a channels.dat from its own
 * data folder, once: the mark is set whether or not a file was found. A profile whose
 * database copies were converted is already marked, so a stale file there is ignored.
 */
void Profile::loadChannels()
{
    ProfileRepository profileRepo;
    const qint64 profileId = profileRepo.findByUsername(user->userName()).id;

    // Not marked while the profile has no database row, so the import is not lost then.
    // Marked when there is nothing to import or the import succeeded; when storing or
    // converting the rows fails the mark stays off, so the next open tries again.
    if (profileId != 0
        && (!contains(STR_PREF_ChannelsDatImported) || !(*this)[STR_PREF_ChannelsDatImported].toBool())) {
        const bool nothingToImport = readChannelsDat(Get("{DataFolder}")).isEmpty();
        if (nothingToImport || migrateChannelsToDatabase()) {
            Set(STR_PREF_ChannelsDatImported, true);
        } else {
            qWarning() << "Profile: channels.dat import failed; it will be retried when the profile is next opened";
        }
    }

    schema::resetChannelsToDefaults();

    if (profileId != 0) {
        const QList<ChannelOverrideRow> rows = ChannelRepository().findOverrides(profileId);
        for (const ChannelOverrideRow &row : rows) {
            // The same matching as the conversion of old rows: by id, unless the stored code
            // is known and the id's channel has a different code.
            schema::Channel *chan = ChannelStore::findChannel(row.channelId, row.channelCode);
            if (chan == nullptr) {
                qDebug() << "Profile: Skipping override for unknown channel" << row.channelCode;
                continue;
            }
            ChannelOverrides::apply(*chan, row.values);
        }
        qDebug() << "Profile: Applied" << rows.size() << "channel overrides";
    } else {
        qWarning() << "Profile: Cannot load channel overrides, profile not in database";
    }

    // Option labels (e.g. mode names) are defined by the loaders and only
    // mirrored here, so the code's labels win: a renamed or retranslated
    // label would otherwise never replace the copy saved by an older build.
    // Stored labels are used only for a channel that defines none in code (#333).
    // channel_options is global, so this applies to every channel in the registry.
    ChannelOptionsRepository optionsRepo;
    for (schema::Channel *chan : std::as_const(schema::channel.channels)) {
        if (chan->m_options.isEmpty() && optionsRepo.hasOptions(chan->id())) {
            chan->m_options = optionsRepo.getOptionsHash(chan->id());
        }
    }

    resetOxiChannelPref();
}

/*
 * Reads an OSCAR 1.x channels.dat from dir into channels_legacy-shaped rows: channelId is
 * the stored id and channelCode the stored name. Parsing only; no channel is changed. A
 * missing, unreadable or foreign file gives no rows; a truncated file gives the rows read
 * before the damage.
 */
QList<ChannelData> Profile::readChannelsDat(const QString &dir)
{
    QList<ChannelData> rows;
    QFile f(QDir(dir).filePath(QStringLiteral("channels.dat")));
    if (!f.open(QFile::ReadOnly)) {
        return rows;
    }

    QDataStream in(&f);
    in.setVersion(QDataStream::Qt_4_6);
    in.setByteOrder(QDataStream::LittleEndian);

    quint32 mag;
    in >> mag;
    if (magic != mag) {
        qDebug() << "Profile: channels.dat in" << dir << "is not a channels file";
        return rows;
    }
    quint16 version;
    in >> version;
    quint16 size;
    in >> size;

    for (int i = 0; i < size; i++) {
        ChannelID id;
        QString name;
        bool enabled;
        QColor color;
        EventDataType lowerThreshold;
        QColor lowerThresholdColor;
        EventDataType upperThreshold;
        QColor upperThresholdColor;
        QString fullname;
        QString label;
        QString description;
        bool showOverview = false;

        in >> id >> name >> enabled >> color >> fullname >> label >> description
           >> lowerThreshold >> lowerThresholdColor >> upperThreshold >> upperThresholdColor;
        if (version >= 1) {
            in >> showOverview;
        }
        if (in.status() != QDataStream::Ok) {
            qWarning() << "Profile: channels.dat in" << dir << "is truncated after" << rows.size() << "channels";
            break;
        }

        ChannelData row;
        row.channelId = id;
        row.channelCode = name;
        row.enabled = enabled;
        row.defaultColor = color;
        row.fullname = fullname;
        row.label = label;
        row.description = description;
        row.lowerThreshold = lowerThreshold;
        row.lowerThresholdColor = lowerThresholdColor;
        row.upperThreshold = upperThreshold;
        row.upperThresholdColor = upperThresholdColor;
        row.showInOverview = showOverview;
        rows.append(row);

        if (in.atEnd()) {
            break;
        }
    }
    return rows;
}

void Profile::resetOxiChannelPref() {
    schema::channel[OXI_Pulse].setLowerThreshold(oxi->flagPulseBelow());
    schema::channel[OXI_Pulse].setUpperThreshold(oxi->flagPulseAbove());
    schema::channel[OXI_SPO2].setLowerThreshold(oxi->oxiDesaturationThreshold());
};

// Calculate and store daily summaries for all loaded days
void Profile::calculateDailySummaries()
{
    ProfileRepository profileRepo;
    ProfileData profileData = profileRepo.findByUsername(user->userName());
    
    if (profileData.id == 0) {
        qWarning() << "Profile::calculateDailySummaries() - Profile not in database";
        return;
    }
    
    qint64 profileId = profileData.id;
    DailySummaryRepository summaryRepo;
    
    int calculatedCount = 0;
    int skippedNoDay = 0;
    int skippedNoSessions = 0;
    int skippedNotCPAP = 0;
    int totalDays = 0;

#ifdef DBDEBUG
    qDebug() << "Profile::calculateDailySummaries() - Starting, m_machlist.size() =" << m_machlist.size();
    qDebug() << "Profile::calculateDailySummaries() - daylist.size() =" << daylist.size();
#endif

    // Iterate through all machines and their days
    for (Machine* mach : m_machlist) {
        if (!mach) {
            qDebug() << "Profile::calculateDailySummaries() - Skipping null machine";
            continue;
        }
        
#ifdef DBDEBUG
        qDebug() << "Profile::calculateDailySummaries() - Machine" << mach->brand() << mach->model()
                 << "type" << mach->type() << "day.size() =" << mach->day.size();
#endif
        // Process CPAP and other therapy machines
        if (mach->type() != MT_CPAP && mach->type() != MT_OXIMETER && mach->type() != MT_SLEEPSTAGE && mach->type() != MT_POSITION) {
            skippedNotCPAP++;
            continue;
        }
        
#ifdef DBDEBUG
        qDebug() << "Profile::calculateDailySummaries() - Processing machine" << mach->brand() << mach->model()
                 << "type" << mach->type() << "with" << mach->day.size() << "days";
#endif
        // Iterate through machine's days
        for (auto it = mach->day.begin(); it != mach->day.end(); ++it) {
            Day* day = it.value();
            totalDays++;
            
            if (!day) {
                qDebug() << "Profile::calculateDailySummaries() - Skipping null day";
                skippedNoDay++;
                continue;
            }
            
#ifdef DBDEBUG
            qDebug() << "Profile::calculateDailySummaries() - Day" << day->date() << "has" << day->sessions.size() << "sessions";
#endif

            if (!day->hasEnabledSessions()) {
                skippedNoSessions++;    // counted in the summary line below
                continue;  // Skip days without enabled sessions
            }
            
#ifdef DBDEBUG
            qDebug() << "Profile::calculateDailySummaries() - Calculating for day" << day->date();
#endif
            // Ensure summaries are loaded before calculating
            day->OpenSummary();
            
            // Calculate and store the daily summary. As of v16, daily_summaries
            // is keyed only by (profile_id, date); successive imports refresh the
            // same row whether the day comes via a CPAP or oximetry machine iter.
            if (summaryRepo.calculateAndStoreFromDay(day, profileId)) {
                calculatedCount++;
#ifdef DBDEBUG
                qDebug() << "Profile::calculateDailySummaries() - SUCCESS for day" << day->date();
#endif
            } else {
                // calculateAndStoreFromDay() also returns false when it skips a day with no
                // session hours on purpose; it logs its own warning when storing really fails.
                qDebug() << "Profile::calculateDailySummaries() - No summary stored for day" << day->date();
            }
        }
    }
    
    qDebug() << "Profile::calculateDailySummaries() - Summary: calculated" << calculatedCount
             << "days, totalDays" << totalDays << ", skipped (noDay" << skippedNoDay
             << ", noSessions" << skippedNoSessions << ", notCPAP" << skippedNotCPAP << ")";
}

/**
 * @brief Rebuild every respiratory_events row of a profile from its stored event lists.
 *
 * Until #461 a row held the event's flag time as start_time and the flag time plus the
 * duration as end_time. The flag marks the END of an event, so both were one duration
 * late. The rows are derived data: this deletes them and writes them again from the event
 * lists in the database, with Session::appendRespiratoryEvents(). The same rebuild corrects
 * event_type, which was 1 for RERA until #464, and fills in the depth of SpO2 drops (#470).
 *
 * The rows are rebuilt, not shifted in SQL, so that running twice does no harm: the
 * preference STR_PREF_RespiratoryEventRowsVersion is saved with the profile, later than
 * this commit, and a crash in between makes the next load repeat the repair. Only the
 * event lists of flag and span channels are read (no waveform), straight from the database,
 * so no session has to be opened. Restoring a backup made before the fix restores its
 * preferences without the flag, and the restored rows are rebuilt on the next load.
 *
 * @param profileId Database ID of the profile
 * @param progress  Load progress dialog (may be null)
 * @return true once the rebuild is committed; false if the database refused a statement
 *         (nothing is changed then), so the caller retries on the next load. An event list
 *         whose data cannot be read is left out and does not fail the repair.
 */
bool Profile::repairRespiratoryEventTimes(qint64 profileId, ProgressDialog *progress)
{
    DatabaseManager &dbm = DatabaseManager::instance();

    // The event lists that can hold events. Read them all before loading any data, so
    // that no other statement runs while this one is open.
    struct ListRow {
        qint64 id;
        qint64 sessionRowId;
        ChannelID channel;
        qint64 first;
        qint64 last;
        quint32 count;
        EventDataType gain;
        bool secondField;
    };
    QVector<ListRow> lists;
    {
        QSqlQuery query(dbm.database());
        query.prepare(QStringLiteral(
            "SELECT id, session_id, channel_id, first_time, last_time, count, gain, has_second_field "
            "FROM event_lists WHERE profile_id = ? AND event_type = ? "
            "ORDER BY session_id, channel_id, eventlist_index"));
        query.addBindValue(profileId);
        query.addBindValue(static_cast<int>(EVL_Event));
        if (!query.exec()) {
            qWarning() << "Profile::repairRespiratoryEventTimes() - could not list the event lists:"
                       << query.lastError().text();
            return false;
        }
        while (query.next()) {
            const ChannelID channel = static_cast<ChannelID>(query.value(2).toUInt());
            const schema::ChanType type = schema::channel[channel].type();
            if (!(type & (schema::FLAG | schema::MINOR_FLAG | schema::SPAN))) continue;
            lists.append({ query.value(0).toLongLong(), query.value(1).toLongLong(), channel,
                           query.value(3).toLongLong(), query.value(4).toLongLong(),
                           query.value(5).toUInt(), static_cast<EventDataType>(query.value(6).toDouble()),
                           query.value(7).toBool() });
        }
    }

    qDebug() << "Profile::repairRespiratoryEventTimes() - rebuilding the respiratory events of"
             << lists.size() << "event lists";
    if (progress && !lists.isEmpty()) {
        progress->setMessage(QObject::tr("Repairing Respiratory Event Records"));
        progress->setProgressMax(lists.size());
        progress->setProgressValue(0);
    }

    // One transaction: all rows are replaced, or none.
    const bool ownTransaction = !dbm.inTransaction() && dbm.transaction();
    const auto fail = [&](const char *what) {
        if (ownTransaction) dbm.rollback();
        qWarning() << "Profile::repairRespiratoryEventTimes() -" << what
                   << "- nothing changed, will retry on the next load";
        return false;
    };

    RespiratoryEventsRepository respRepo;
    if (!respRepo.deleteByProfile(profileId)) return fail("could not delete the old rows");

    EventDataRepository dataRepo;
    QList<RespiratoryEventData> rows;
    int done = 0, written = 0, unreadable = 0;
    for (const ListRow &row : lists) {
        if (row.count > 0) {
            EventList list(EVL_Event, row.gain, 0.0, 0.0, 0.0, 0.0, row.secondField);
            list.setFirst(row.first);
            list.setLast(row.last);
            list.setCount(row.count);
            // A list whose data is missing or damaged cannot be shown in Daily either. It is
            // left out; failing here would repeat the repair, and fail, on every load.
            if (dataRepo.loadEventListData(row.id, &list)) {
                Session::appendRespiratoryEvents(rows, row.sessionRowId, profileId, row.channel, &list);
            } else {
                ++unreadable;
            }
        }
        // Write in batches to keep memory flat on a profile with years of data.
        if (rows.size() >= 5000) {
            if (!respRepo.createBatch(rows)) return fail("could not write the new rows");
            written += rows.size();
            rows.clear();
        }
        if (progress && (++done % 200 == 0)) {
            progress->setProgressValue(done);
            QApplication::processEvents();
        }
    }
    if (!respRepo.createBatch(rows)) return fail("could not write the new rows");
    written += rows.size();

    if (ownTransaction && !dbm.commit()) {
        qWarning() << "Profile::repairRespiratoryEventTimes() - commit failed; nothing changed";
        return false;
    }

    qDebug() << "Profile::repairRespiratoryEventTimes() - wrote" << written << "rows;"
             << unreadable << "event lists could not be read";
    return true;
}

/**
 * @brief Rebuild respiratory_events rows for sessions that hold copies or stale rows.
 *
 * Until #335 was fixed, every re-save of a session (recompress, reindex, day split)
 * appended its respiratory events again instead of replacing them. Affected sessions are
 * found by comparing their rows with event_lists, which was always replaced correctly, and
 * each one's rows are rebuilt from its events. Rebuilding (rather than deleting copies in
 * SQL) is also correct for split sessions, whose extra rows are not exact multiples, and
 * keeps events the device genuinely logged twice.
 *
 * LoadMachineData() runs it until it succeeds once, then records STR_PREF_RespiratoryEventsRepaired
 * in the profile preferences. Restoring a backup made before the fix also restores its
 * preferences without that flag, so the restored rows are repaired on the next load.
 *
 * @param profileId Database ID of the profile
 * @param progress  Load progress dialog (may be null)
 * @return true if no affected sessions remain; false if any could not be rebuilt
 *         (failure, or the session isn't loaded), so the caller retries on the next load
 */
bool Profile::repairRespiratoryEvents(qint64 profileId, ProgressDialog *progress)
{
    RespiratoryEventsRepository respRepo;
    const QList<qint64> affected = respRepo.findSessionsWithExcessRows(profileId);
    if (affected.isEmpty()) return true;

    qDebug() << "Profile::repairRespiratoryEvents() -" << affected.size()
             << "sessions have duplicate or stale respiratory_events rows - rebuilding";

    // The query returns database row ids; the loaded sessions are keyed by device SessionID.
    QHash<qint64, Session *> byRowId;
    for (Machine *mach : m_machlist) {
        if (!mach) continue;
        for (Session *sess : mach->sessionlist) {
            if (sess && sess->sessionRowId() > 0) byRowId.insert(sess->sessionRowId(), sess);
        }
    }

    if (progress) {
        progress->setMessage(QObject::tr("Repairing Respiratory Event Records"));
        progress->setProgressMax(affected.size());
        progress->setProgressValue(0);
    }

    // One transaction for the whole repair: far faster than committing per row.
    DatabaseManager &dbm = DatabaseManager::instance();
    bool ownTransaction = !dbm.inTransaction() && dbm.transaction();

    int repaired = 0, failed = 0, notLoaded = 0, done = 0;
    for (qint64 rowId : affected) {
        Session *sess = byRowId.value(rowId, nullptr);
        if (!sess) {
            notLoaded++;
        } else {
            bool wasOpen = sess->eventsLoaded();
            if (sess->OpenEvents() && sess->StoreRespiratoryEvents()) {
                repaired++;
            } else {
                failed++;
            }
            if (!wasOpen) sess->TrashEvents();
        }
        if (progress && (++done % 10 == 0)) {
            progress->setProgressValue(done);
            QApplication::processEvents();
        }
    }

    if (ownTransaction) {
        // A failed rebuild may have deleted a session's rows without re-inserting them; that
        // session would then look healthy and never be retried. Roll back and try next load.
        if (failed > 0) {
            dbm.rollback();
            qWarning() << "Profile::repairRespiratoryEvents() -" << failed
                       << "sessions failed to rebuild; rolled back, will retry on next load";
            return false;
        }
        if (!dbm.commit()) {
            qWarning() << "Profile::repairRespiratoryEvents() - commit failed; no rows were repaired";
            return false;
        }
    }

    qDebug() << "Profile::repairRespiratoryEvents() - rebuilt" << repaired << "sessions,"
             << failed << "failed," << notLoaded << "not loaded";
    return failed == 0 && notLoaded == 0;
}

/**
 * @brief Rewrite summary-table columns stored before the two tables were made consistent (#212).
 *
 * session_summaries took its leak columns from CPAP_LeakTotal and a 95th percentile, while
 * daily_summaries took them from CPAP_Leak and a 90th percentile, and averaged a flag
 * channel into leak_unintentional_avg. Both now store the unintentional leak and the 95th
 * percentile, and leak_unintentional_avg is unused. Existing rows are brought into line:
 *  - session_summaries: the leak columns are refilled in SQL from session_channels
 *    (SessionSummariesRepository::refillLeakFromChannels()); no events are loaded.
 *  - daily_summaries: every day's row is recalculated from the loaded summaries.
 *
 * LoadMachineData() runs it until it succeeds once, then records
 * STR_PREF_SummaryStatisticsRepaired in the profile preferences. Restoring a backup made
 * before the fix also restores its preferences without that flag, so the restored rows are
 * repaired on the next load.
 *
 * @param profileId Database ID of the profile
 * @param progress  Load progress dialog (may be null)
 * @return true once the rewrite is committed; false to retry on the next load. A day that
 *         yields no row (no session hours) is not a failure.
 */
bool Profile::repairSummaryStatistics(qint64 profileId, ProgressDialog *progress)
{
    DatabaseManager &dbm = DatabaseManager::instance();
    QSqlDatabase db = dbm.database();

    // One transaction for both tables: far faster than committing per day, and a failure
    // leaves the rows as they were for the retry.
    const bool ownTransaction = !dbm.inTransaction() && dbm.transaction();

    if (!SessionSummariesRepository::refillLeakFromChannels(db, profileId)) {
        if (ownTransaction) dbm.rollback();
        qWarning() << "Profile::repairSummaryStatistics() - session_summaries refill failed; will retry on next load";
        return false;
    }

    if (progress) {
        progress->setMessage(QObject::tr("Calculating Daily Summaries"));
        progress->setProgressMax(daylist.size());
        progress->setProgressValue(0);
    }

    DailySummaryRepository summaryRepo;
    int rewritten = 0, done = 0;
    for (auto it = daylist.begin(), end = daylist.end(); it != end; ++it) {
        Day *day = it.value();
        if (isSummaryEligible(day) && summaryRepo.calculateAndStoreFromDay(day, profileId)) rewritten++;
        if (progress && (++done % 50 == 0)) {
            progress->setProgressValue(done);
            QApplication::processEvents();
        }
    }

    if (ownTransaction && !dbm.commit()) {
        qWarning() << "Profile::repairSummaryStatistics() - commit failed; will retry on next load";
        return false;
    }

    qDebug() << "Profile::repairSummaryStatistics() - rewrote" << rewritten << "daily summaries";
    return true;
}

/**
 * @brief Rewrite the event counts of summary-only sessions stored as whole numbers.
 *
 * A summary-only session's event counts are estimated as index x hours (ResMed STR), which
 * is fractional: 0.1/h over 2.8 h is 0.28 events. session_channels.count used to be written
 * rounded (and before that truncated) to a whole number, so SQL sums over the column lost
 * events, e.g. a night of five sessions at 0.1-0.2/h summed to 0 instead of 4. The rows are
 * rewritten from cph x hours (SessionChannelsRepository::restoreSummaryOnlyCounts()).
 *
 * The loaded sessions already hold the fractional counts (LoadFromDatabase() restores them
 * from cph), so the days with a summary-only session have their daily_summaries row
 * recalculated from them; those rows were calculated from the rounded counts.
 *
 * LoadMachineData() runs it until it succeeds once, then records
 * STR_PREF_SessionChannelCountsRepaired in the profile preferences.
 *
 * @param profileId Database ID of the profile
 * @param progress  Load progress dialog (may be null)
 * @return true once the rewrite is committed; false to retry on the next load
 */
bool Profile::repairSessionChannelCounts(qint64 profileId, ProgressDialog *progress)
{
    DatabaseManager &dbm = DatabaseManager::instance();
    QSqlDatabase db = dbm.database();

    const bool ownTransaction = !dbm.inTransaction() && dbm.transaction();

    int rows = 0;
    if (!SessionChannelsRepository::restoreSummaryOnlyCounts(db, profileId, &rows)) {
        if (ownTransaction) dbm.rollback();
        qWarning() << "Profile::repairSessionChannelCounts() - session_channels rewrite failed; will retry on next load";
        return false;
    }

    if (progress) {
        progress->setMessage(QObject::tr("Calculating Daily Summaries"));
    }

    DailySummaryRepository summaryRepo;
    int rewritten = 0;
    for (auto it = daylist.begin(), end = daylist.end(); it != end; ++it) {
        Day *day = it.value();
        if (!isSummaryEligible(day)) continue;
        bool hasSummaryOnly = false;
        for (Session *sess : day->sessions) {
            if (sess && sess->enabled() && sess->summaryOnly()) { hasSummaryOnly = true; break; }
        }
        if (hasSummaryOnly && summaryRepo.calculateAndStoreFromDay(day, profileId)) rewritten++;
    }

    if (ownTransaction && !dbm.commit()) {
        qWarning() << "Profile::repairSessionChannelCounts() - commit failed; will retry on next load";
        return false;
    }

    qDebug() << "Profile::repairSessionChannelCounts() - rewrote" << rows << "session_channels rows and"
             << rewritten << "daily summaries";
    return true;
}

/**
 * @brief Trim BMC legacy sessions that were stretched past their waveforms (#342).
 *
 * Until #342 was fixed, the BMC loader set the last session of a day to end at its own
 * start plus the USR-reported duration. That duration is the therapy time of the whole
 * day, so on a multi-session night the last session grew by the length of all the
 * earlier ones, which added blank hours to the Daily charts and lowered AHI and leak
 * averages. It happened on re-import, so every such night already imported is affected.
 *
 * Candidates are sessions that end more than a minute after their waveform data. Each is
 * given the end the fixed loader computes: its waveform end, extended only by whatever of
 * its stretch the waveform time of the day's earlier sessions does not account for. Those
 * are taken newest first for as long as the stretch can hold them, which leaves out an
 * older session of the same OSCAR day that belongs to the previous USR day. A session with
 * no earlier session that fits was extended correctly (waveforms truncated by the ring
 * buffer) and is left alone; that test also keeps an accidental rerun from trimming a
 * repaired session again. Repaired sessions are re-saved with fresh summaries, and their
 * days' daily_summaries rows recalculated.
 *
 * The OSCAR day stands in for the USR day: the USR day runs for 24 hours from the night's
 * first session, so its sessions share an OSCAR day unless the day split falls between them.
 *
 * LoadMachineData() runs it until it succeeds once, then records STR_PREF_BmcSessionEndsRepaired
 * in the profile preferences.
 *
 * @param profileId Database ID of the profile
 * @param progress  Load progress dialog (may be null)
 * @return true once the repair has been committed (or nothing needed it); false if the
 *         search or a re-save failed, so the caller retries on the next load
 */
bool Profile::repairBmcSessionEnds(qint64 profileId, ProgressDialog *progress)
{
    // The USR duration is in whole minutes, so the fixed loader may still extend a session
    // by under a minute; only a longer gap can be this bug.
    constexpr qint64 kMinStretchMs = 60000;
    // The USR duration came out up to 1.6 min below the summed session lengths in affected
    // data, so a stretched session's stretch can fall that far short of the earlier sessions.
    constexpr qint64 kUsrShortfallMs = 3 * 60000;

    SessionRepository sessionRepo;
    bool ok = false;
    const QHash<qint64, qint64> waveformEnd =
        sessionRepo.findSessionsEndingAfterWaveform(profileId, bmc_class_name, kMinStretchMs, &ok);
    if (!ok) return false;
    if (waveformEnd.isEmpty()) return true;

    struct Fix {
        Session *sess;
        Day *day;
        qint64 newLast;
    };
    QList<Fix> fixes;
    int found = 0;

    for (Machine *mach : m_machlist) {
        if (!mach || mach->loaderName() != bmc_class_name) continue;
        for (auto it = mach->day.cbegin(); it != mach->day.cend(); ++it) {
            Day *day = it.value();
            if (!day) continue;

            QList<Session *> sessions;
            for (Session *sess : day->sessions) {
                if (sess && sess->machine() == mach) sessions.append(sess);
            }

            for (Session *sess : sessions) {
                const auto wf = waveformEnd.constFind(sess->sessionRowId());
                if (wf == waveformEnd.constEnd()) continue;
                found++;

                // Waveform time of the USR day's earlier sessions, which the stretch always
                // contains. They are the ones immediately before this session, so take them
                // newest first while the stretch can hold them; an older session in the same
                // OSCAR day (a nap from the previous USR day) would overflow it. A session
                // with none that fit was extended correctly.
                QList<Session *> earlier;
                for (Session *other : sessions) {
                    if (other->realFirst() < sess->realFirst()) earlier.append(other);
                }
                std::sort(earlier.begin(), earlier.end(), [](Session *a, Session *b) {
                    return a->realFirst() > b->realFirst();
                });

                const qint64 stretchMs = sess->realLast() - wf.value();
                qint64 earlierMs = 0;
                for (Session *other : earlier) {
                    const qint64 otherEnd = waveformEnd.value(other->sessionRowId(), other->realLast());
                    const qint64 otherMs = std::max<qint64>(0, otherEnd - other->realFirst());
                    if (earlierMs + otherMs > stretchMs + kUsrShortfallMs) break;
                    earlierMs += otherMs;
                }
                if (earlierMs == 0) continue;

                const qint64 newLast = wf.value() + std::max<qint64>(0, stretchMs - earlierMs);
                if (newLast < sess->realLast()) {
                    fixes.append({ sess, day, newLast });
                }
            }
        }
    }

    // Unlike the respiratory events repair, a session not loaded now is not retried: a
    // rerun could trim a session whose remaining extension still looks like the bug.
    const int notLoaded = waveformEnd.size() - found;
    if (fixes.isEmpty()) return true;

    qDebug() << "Profile::repairBmcSessionEnds() -" << fixes.size()
             << "BMC sessions run past their waveforms - trimming";

    if (progress) {
        progress->setMessage(QObject::tr("Repairing BMC Session Times"));
        progress->setProgressMax(fixes.size());
        progress->setProgressValue(0);
    }

    DatabaseManager &dbm = DatabaseManager::instance();
    bool ownTransaction = !dbm.inTransaction() && dbm.transaction();

    QSet<Day *> changedDays;
    int repaired = 0, failed = 0, done = 0;
    for (const Fix &fix : fixes) {
        Session *sess = fix.sess;
        const bool wasOpen = sess->eventsLoaded();
        if (!sess->OpenEvents()) {
            failed++;
        } else {
            qDebug() << "Profile::repairBmcSessionEnds() - session" << sess->session() << "end"
                     << QDateTime::fromMSecsSinceEpoch(sess->realLast()).toString(Qt::ISODate) << "->"
                     << QDateTime::fromMSecsSinceEpoch(fix.newLast).toString(Qt::ISODate);
            sess->really_set_last(fix.newLast);

            // The loader's mask-on slice ends one second after the session (at EndTimestamp).
            const qint64 sliceEnd = fix.newLast + 1000;
            for (int i = sess->m_slices.size() - 1; i >= 0; --i) {
                SessionSlice &slice = sess->m_slices[i];
                if (slice.start >= sliceEnd) {
                    sess->m_slices.removeAt(i);
                } else if (slice.end > sliceEnd) {
                    slice.end = sliceEnd;
                }
            }

            // Rebuilds the AHI graph, which ran to the old end, and the per-hour statistics.
            sess->UpdateSummaries();
            sess->SetChanged(true);
            if (sess->Store(sess->machine()->getDataPath())) {
                repaired++;
                changedDays.insert(fix.day);
            } else {
                failed++;
            }
        }
        if (!wasOpen) sess->TrashEvents();

        if (progress) {
            progress->setProgressValue(++done);
            QApplication::processEvents();
        }
    }

    if (ownTransaction) {
        if (failed > 0) {
            dbm.rollback();
            qWarning() << "Profile::repairBmcSessionEnds() -" << failed
                       << "sessions failed to re-save; rolled back, will retry on next load";
            return false;
        }
        if (!dbm.commit()) {
            qWarning() << "Profile::repairBmcSessionEnds() - commit failed; no sessions were repaired";
            return false;
        }
    }

    DailySummaryRepository summaryRepo;
    // Without a transaction of our own the trimmed sessions are already saved, so refresh
    // their days before reporting the failure.
    const bool allSaved = failed == 0;
    for (Day *day : changedDays) {
        day->invalidate();
        summaryRepo.calculateAndStoreFromDay(day, profileId);
    }

    qDebug() << "Profile::repairBmcSessionEnds() - trimmed" << repaired << "sessions,"
             << failed << "failed," << notLoaded << "candidates not loaded";
    return allSaved;
}

bool Profile::hasOximetryData() const
{
    for (Day *day : std::as_const(daylist)) {
        if (!day) continue;
        for (Session *sess : day->sessions) {
            if (sess && (sess->m_availableChannels.contains(OXI_SPO2)
                         || sess->m_availableChannels.contains(OXI_Pulse))) {
                return true;
            }
        }
    }
    return false;
}

bool Profile::recalculateOximetryEvents(ProgressDialog *progress, MachineType mt)
{
    // A session's summary lists its channels, so this needs no event data loaded.
    QList<Session *> sessions;
    QSet<Session *> seen;
    QHash<Session *, Day *> dayOf;
    for (Day *day : std::as_const(daylist)) {
        if (!day) continue;
        for (Session *sess : day->sessions) {
            if (!sess || seen.contains(sess)) continue;
            if ((mt != MT_UNKNOWN) && (sess->type() != mt)) continue;
            if (sess->m_availableChannels.contains(OXI_SPO2) || sess->m_availableChannels.contains(OXI_Pulse)) {
                seen.insert(sess);
                sessions.append(sess);
                dayOf.insert(sess, day);
            }
        }
    }
    if (sessions.isEmpty()) return true;

    // Put the pieces of a recording cut at the day split time back together: SessionSplit
    // starts each piece exactly where the one before it ends. Only non-CPAP sessions are cut.
    std::sort(sessions.begin(), sessions.end(), [](Session *a, Session *b) {
        if (a->machine() != b->machine()) return a->machine() < b->machine();
        return a->realFirst() < b->realFirst();
    });
    QList<QList<Session *>> recordings;
    for (Session *sess : sessions) {
        if (!recordings.isEmpty()) {
            Session *prev = recordings.last().last();
            if ((prev->machine() == sess->machine()) && (sess->type() != MT_CPAP)
                    && (sess->realFirst() == prev->realLast())) {
                recordings.last().append(sess);
                continue;
            }
        }
        recordings.append(QList<Session *>{ sess });
    }

    qDebug() << "Profile::recalculateOximetryEvents() - recalculating" << sessions.size()
             << "sessions in" << recordings.size() << "recordings";

    if (progress) {
        progress->setMessage(QObject::tr("Recalculating Oximetry Events"));
        progress->setProgressMax(recordings.size());
        progress->setProgressValue(0);
    }

    DatabaseManager &dbm = DatabaseManager::instance();
    bool ownTransaction = !dbm.inTransaction() && dbm.transaction();

    QList<Session *> changed;
    QSet<Session *> wasOpen;
    int notLoaded = 0, failed = 0, done = 0;
    for (const QList<Session *> &recording : std::as_const(recordings)) {
        // Like the BMC repair, a recording whose events can't be loaded is left alone and not
        // retried, so one unreadable session can't make every load repeat this.
        bool loaded = true;
        for (Session *sess : recording) {
            if (sess->eventsLoaded()) wasOpen.insert(sess);
            if (!sess->OpenEvents()) loaded = false;
        }

        if (!loaded) {
            notLoaded += recording.size();
        } else {
            for (Session *sess : recording) {
                clearOximetryEvents(sess);
            }
            calcSPO2Drop(recording);
            calcPulseChange(recording);
            for (Session *sess : recording) {
                sess->UpdateSummaries();
                sess->SetChanged(true);
                changed.append(sess);
                if (!sess->Store(sess->machine()->getDataPath())) {
                    failed++;
                }
            }
        }
        for (Session *sess : recording) {
            if (!wasOpen.contains(sess)) sess->TrashEvents();
        }

        if (progress) {
            progress->setProgressValue(++done);
            QApplication::processEvents();
        }
    }

    bool saved = (failed == 0);
    if (ownTransaction) {
        if (saved) {
            saved = dbm.commit();
            if (!saved) qWarning() << "Profile::recalculateOximetryEvents() - commit failed";
        } else {
            dbm.rollback();
            qWarning() << "Profile::recalculateOximetryEvents() -" << failed
                       << "sessions failed to save; rolled back";
        }

        // Nothing was saved, so put the changed sessions back as the database has them.
        if (!saved) {
            for (Session *sess : changed) {
                sess->TrashEvents();
                sess->LoadFromDatabase();
                if (wasOpen.contains(sess)) sess->OpenEvents();
            }
        }
    }

    // Days cache their per-channel totals
    QSet<Day *> days;
    for (Session *sess : changed) {
        days.insert(dayOf.value(sess));
    }
    for (Day *day : days) {
        if (day) day->invalidate();
    }

    qDebug() << "Profile::recalculateOximetryEvents() -" << (saved ? "saved" : "not saved") << ","
             << notLoaded << "sessions not loaded";
    return saved;
}

// Database integration: Save extended profile data
bool Profile::saveExtendedDataToDatabase()
{
    // Get or create profile record
    ProfileRepository profileRepo;
    ProfileData profileData = profileRepo.findByUsername(user->userName());
    
    if (profileData.id == 0) {
        // Create profile if it doesn't exist yet
        ProfileData newProfile;
        newProfile.username = user->userName();
        newProfile.dataFolder = QString("%PROFDIR%/") + user->userName();
        
        qint64 profileId = profileRepo.create(newProfile);
        if (profileId < 0) {
            qWarning() << "Profile::saveExtendedDataToDatabase() - Failed to create profile";
            return false;
        }
        profileData.id = profileId;
    }
    
    qint64 profileId = profileData.id;
    
    // Save user info
    UserInfoRepository userRepo;
    if (!userRepo.saveFromUserInfo(profileId, user)) {
        qWarning() << "Profile::saveExtendedDataToDatabase() - Failed to save user info";
    }
    
    // Save doctor info
    DoctorInfoRepository doctorRepo;
    if (!doctorRepo.saveFromDoctorInfo(profileId, doctor)) {
        qWarning() << "Profile::saveExtendedDataToDatabase() - Failed to save doctor info";
    }
    
    // Save all preferences
    PreferencesRepository prefRepo;
    if (!prefRepo.saveAllPreferences(profileId, cpap, oxi, session, appearance, general)) {
        qWarning() << "Profile::saveExtendedDataToDatabase() - Failed to save preferences";
    }
    
    // Save Profile-level preferences
    if (!saveProfilePreferencesToDatabase()) {
        qWarning() << "Profile::saveExtendedDataToDatabase() - Failed to save profile-level preferences";
    }
    
    return true;
}

// Database integration: Load extended profile data
bool Profile::loadExtendedDataFromDatabase()
{
    ProfileRepository profileRepo;
    ProfileData profileData = profileRepo.findByUsername(user->userName());
    
    if (profileData.id == 0) {
        qDebug() << "Profile::loadExtendedDataFromDatabase() - Profile not in database";
        return false;
    }
    
    qint64 profileId = profileData.id;
    
    // Load user info
    UserInfoRepository userRepo;
    userRepo.loadIntoUserInfo(profileId, user);
    
    // Load doctor info
    DoctorInfoRepository doctorRepo;
    doctorRepo.loadIntoDoctorInfo(profileId, doctor);
    
    // Load all preferences
    PreferencesRepository prefRepo;
    prefRepo.loadAllPreferences(profileId, cpap, oxi, session, appearance, general);

    // Load Profile-level preferences
    // NOTE: saveProfilePreferencesToDatabase() saves ALL p_preferences keys under category
    // "profile", overwriting the category-specific entries saved by saveAllPreferences().
    // So the authoritative values for session/cpap/etc. keys are in category "profile",
    // not "session"/"cpap"/etc.  This call populates p_preferences with the correct values.
    loadProfilePreferencesFromDatabase();

#if defined(STEADY_BREATHING)
    // Steady Breathing settings used to be app-wide. Copy the old values into this profile
    // once, so it keeps them; after that each profile's settings are its own.
    if (!(*this)[STR_PREF_SteadyBreathingPerProfile].toBool()) {
        if (p_pref && p_pref->contains(STR_AS_SteadyBreathing)) {
            cpap->setSteadyBreathing((SteadyBreathingState)(*p_pref)[STR_AS_SteadyBreathing].toInt());
        }
#if defined(STEADY_BREATHING_ENHANCED_TESTING)
        if (p_pref && p_pref->contains(STR_AS_SteadyBreathingThreshold)) {
            cpap->setSteadyBreathingThreshold((*p_pref)[STR_AS_SteadyBreathingThreshold].toDouble());
        }
        if (p_pref && p_pref->contains(STR_AS_SteadyBreathingDuration)) {
            cpap->setSteadyBreathingDuration((*p_pref)[STR_AS_SteadyBreathingDuration].toInt());
        }
#endif
        Set(STR_PREF_SteadyBreathingPerProfile, true);
    }
#endif

    // Refresh cached member variables in settings classes AFTER all DB loading is done.
    // The settings classes cache values in member variables (e.g. m_preloadSummaries) set
    // during construction.  loadAllPreferences/loadProfilePreferences update the underlying
    // Preferences map via setPref(), but the cached members are not automatically updated.
    // refreshCachedValues() re-reads the members from the now-populated map.
    cpap->refreshCachedValues();
    session->refreshCachedValues();
    appearance->refreshCachedValues();
    general->refreshCachedValues();

    return true;
}

// Save Profile-level preferences to database
bool Profile::saveProfilePreferencesToDatabase()
{
    ProfileRepository profileRepo;
    ProfileData profileData = profileRepo.findByUsername(user->userName());
    
    if (profileData.id == 0) {
        qWarning() << "Profile::saveProfilePreferencesToDatabase() - Profile not in database";
        return false;
    }
    
    qint64 profileId = profileData.id;
    PreferencesRepository prefRepo;
    
    // Iterate through all Profile-level preferences and save them
    for (auto it = p_preferences.begin(); it != p_preferences.end(); ++it) {
        const QString& key = it.key();
        const QVariant& value = it.value();
        
        // Skip certain keys that shouldn't be persisted
        // DataFolder is computed dynamically, not a stored preference
        if (key == "DataFolder") {
            continue;
        }
        
        // Save with category "profile" to distinguish from settings object preferences
        if (!prefRepo.savePreference(profileId, "profile", key, value)) {
            qWarning() << "Profile::saveProfilePreferencesToDatabase() - Failed to save:" << key;
        }
    }
    
    return true;
}

// Load Profile-level preferences from database
bool Profile::loadProfilePreferencesFromDatabase()
{
    ProfileRepository profileRepo;
    ProfileData profileData = profileRepo.findByUsername(user->userName());
    
    if (profileData.id == 0) {
        qDebug() << "Profile::loadProfilePreferencesFromDatabase() - Profile not in database";
        return false;
    }
    
    qint64 profileId = profileData.id;
    PreferencesRepository prefRepo;
    
    // Load all preferences with category "profile"
    QList<PreferenceData> prefs = prefRepo.findByCategory(profileId, "profile");
    
    if (prefs.isEmpty()) {
        return false;
    }
    
    // Populate p_preferences hash
    for (const PreferenceData& pref : prefs) {
        // Convert string value back to QVariant based on data type
        QVariant value;
        
        if (pref.dataType == "bool") {
            value = QVariant(pref.value.toLower() == "true" || pref.value == "1");
        } else if (pref.dataType == "int" || pref.dataType == "qlonglong") {
            value = QVariant(pref.value.toLongLong());
        } else if (pref.dataType == "double") {
            value = QVariant(pref.value.toDouble());
        } else if (pref.dataType == "date") {
            value = QVariant(QDate::fromString(pref.value, Qt::ISODate));
        } else if (pref.dataType == "time") {
            value = QVariant(QTime::fromString(pref.value, Qt::ISODate));
        } else if (pref.dataType == "datetime") {
            value = QVariant(QDateTime::fromString(pref.value, Qt::ISODate));
        } else {
            // Default to string
            value = QVariant(pref.value);
        }
        
        p_preferences[pref.key] = value;
    }
    
    return true;
}

namespace {

// The numeric analysis parameters and their preference keys.
struct AnalysisNumber {
    const QString &key;
    double &(*field)(analysis::AnalysisParams &);
};

const QVector<AnalysisNumber> &analysisNumbers()
{
    using P = analysis::AnalysisParams;
    static const QVector<AnalysisNumber> numbers {
        { STR_AN_DesatMinDrop, [](P &p) -> double & { return p.oxi.desatMinDrop; } },
        { STR_AN_DesatMinSec, [](P &p) -> double & { return p.oxi.desatMinSec; } },
        { STR_AN_DesatMaxFallSec, [](P &p) -> double & { return p.oxi.desatMaxFallSec; } },
        { STR_AN_DesatMaxSec, [](P &p) -> double & { return p.oxi.desatMaxSec; } },
        { STR_AN_PulseRise, [](P &p) -> double & { return p.oxi.pulseRise; } },
        { STR_AN_BradyBpm, [](P &p) -> double & { return p.oxi.bradyBpm; } },
        { STR_AN_TachyBpm, [](P &p) -> double & { return p.oxi.tachyBpm; } },
        { STR_AN_BradyTachyMinSec, [](P &p) -> double & { return p.oxi.bradyTachyMinSec; } },
        { STR_AN_ZoneLowPct, [](P &p) -> double & { return p.oxi.zoneLowPct; } },
        { STR_AN_ZoneCriticalPct, [](P &p) -> double & { return p.oxi.zoneCriticalPct; } },
        { STR_AN_ZoneWindowSec, [](P &p) -> double & { return p.oxi.zoneWindowSec; } },
        { STR_AN_ZoneStepSec, [](P &p) -> double & { return p.oxi.zoneStepSec; } },
        { STR_AN_ZoneMinSec, [](P &p) -> double & { return p.oxi.zoneMinSec; } },
        { STR_AN_ZoneMergeGapSec, [](P &p) -> double & { return p.oxi.zoneMergeGapSec; } },
        { STR_AN_ZoneLowSec, [](P &p) -> double & { return p.oxi.zoneLowSec; } },
        { STR_AN_ZoneCriticalSec, [](P &p) -> double & { return p.oxi.zoneCriticalSec; } },
        { STR_AN_ApneaReduction, [](P &p) -> double & { return p.flow.apneaReduction; } },
        { STR_AN_HypopneaReduction, [](P &p) -> double & { return p.flow.hypopneaReduction; } },
        { STR_AN_MinEventSec, [](P &p) -> double & { return p.flow.minEventSec; } },
        { STR_AN_MaxEventSec, [](P &p) -> double & { return p.flow.maxEventSec; } },
        { STR_AN_BaselineWindowSec, [](P &p) -> double & { return p.flow.baselineWindowSec; } },
        { STR_AN_BaselinePercentile, [](P &p) -> double & { return p.flow.baselinePercentile; } },
        { STR_AN_FlThreshold, [](P &p) -> double & { return p.flow.flThreshold; } },
        { STR_AN_FlowOnlyReduction, [](P &p) -> double & { return p.day.flowOnlyReduction; } },
        { STR_AN_LinkWindowSec, [](P &p) -> double & { return p.day.linkWindowSec; } },
    };
    return numbers;
}

QString thresholdsText(const QList<double> &thresholds)
{
    QStringList parts;
    for (double t : thresholds) parts << QString::number(t);
    return parts.join(QLatin1Char(','));
}

} // namespace

AnalysisSettings::AnalysisSettings(Profile *profile)
  : PrefSettings(profile)
{
    analysis::AnalysisParams defaults;
    initPref(STR_AN_Enabled, defaults.enabled);
    initPref(STR_AN_ShowFlowDifferences, true);
    initPref(STR_AN_ShowGlasgowAdapted, false);
    initPref(STR_AN_ShowGlasgow, false);
    initPref(STR_AN_Shown, false);
    initPref(STR_AN_HypopneaRule, int(defaults.day.rule));
    initPref(STR_AN_LimitOxiToCpap, defaults.day.limitOxiToCpap);
    initPref(STR_AN_PulseRiseAsArousal, defaults.day.pulseRiseAsArousal);
    initPref(STR_AN_ClassifyApneas, defaults.flow.classifyApneas);
    initPref(STR_AN_ZoneMinDesats, defaults.oxi.zoneMinDesats);
    initPref(STR_AN_Spo2Thresholds, thresholdsText(defaultSpo2Thresholds()));
    for (const AnalysisNumber &n : analysisNumbers()) initPref(n.key, n.field(defaults));
    initPref(STR_AN_DefaultsVersion, 1);   // profiles from before the version: the first
    upgradeDefaults(getPref(STR_AN_DefaultsVersion).toInt());
}

void AnalysisSettings::upgradeDefaults(int from)
{
    if (from >= 2) return;
    const struct { const QString &key; double former, now; } changed[] = {
        { STR_AN_PulseRise, 6, 10 }, { STR_AN_BradyBpm, 40, 50 }, { STR_AN_TachyBpm, 120, 90 },
    };
    for (const auto &c : changed) {
        if (qFuzzyCompare(getPref(c.key).toDouble(), c.former)) setPref(c.key, c.now);
    }
    setPref(STR_AN_DefaultsVersion, 2);
}

analysis::AnalysisParams AnalysisSettings::params() const
{
    analysis::AnalysisParams p;
    p.enabled = true;   // always analysed; «Анализ OSCAR» only shows or hides it (the old switch is gone)
    const int rule = getPref(STR_AN_HypopneaRule).toInt();
    p.day.rule = rule >= int(analysis::HypopneaRule::Auto) && rule <= int(analysis::HypopneaRule::FlowOnly)
               ? analysis::HypopneaRule(rule) : analysis::HypopneaRule::Auto;
    p.day.limitOxiToCpap = getPref(STR_AN_LimitOxiToCpap).toBool();
    p.day.pulseRiseAsArousal = getPref(STR_AN_PulseRiseAsArousal).toBool();
    p.flow.classifyApneas = getPref(STR_AN_ClassifyApneas).toBool();
    p.oxi.zoneMinDesats = getPref(STR_AN_ZoneMinDesats).toInt();
    for (const AnalysisNumber &n : analysisNumbers()) {
        bool ok = false;
        const double v = getPref(n.key).toDouble(&ok);
        if (ok) n.field(p) = v;
    }
    return p;
}

void AnalysisSettings::setParams(const analysis::AnalysisParams &params)
{
    analysis::AnalysisParams p = params;
    setPref(STR_AN_Enabled, p.enabled);
    setPref(STR_AN_HypopneaRule, int(p.day.rule));
    setPref(STR_AN_LimitOxiToCpap, p.day.limitOxiToCpap);
    setPref(STR_AN_PulseRiseAsArousal, p.day.pulseRiseAsArousal);
    setPref(STR_AN_ClassifyApneas, p.flow.classifyApneas);
    setPref(STR_AN_ZoneMinDesats, p.oxi.zoneMinDesats);
    for (const AnalysisNumber &n : analysisNumbers()) setPref(n.key, n.field(p));
}

void AnalysisSettings::resetToDefaults()
{
    setParams(analysis::AnalysisParams());
    setSpo2Thresholds(defaultSpo2Thresholds());
}

QList<double> AnalysisSettings::spo2Thresholds() const
{
    QList<double> out;
    for (const QString &part : getPref(STR_AN_Spo2Thresholds).toString().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool ok = false;
        const double t = part.trimmed().toDouble(&ok);
        if (ok && t >= 50 && t <= 100 && !out.contains(t)) out.append(t);
    }
    std::sort(out.begin(), out.end(), std::greater<double>());
    while (out.size() > 6) out.removeLast();
    return out.isEmpty() ? defaultSpo2Thresholds() : out;
}

void AnalysisSettings::setSpo2Thresholds(const QList<double> &thresholds)
{
    setPref(STR_AN_Spo2Thresholds, thresholdsText(thresholds));
}

QVariantMap UserSettings::pdfReportOptions() const
{
    return QJsonDocument::fromJson(getPref(STR_US_PdfReportOptions).toByteArray()).object().toVariantMap();
}

void UserSettings::setPdfReportOptions(const QVariantMap &options)
{
    const QJsonDocument document(QJsonObject::fromVariantMap(options));
    setPref(STR_US_PdfReportOptions, QString::fromUtf8(document.toJson(QJsonDocument::Compact)));
}
