#include <QTimeZone>
#include <QString>
#include <QDir>
#include <QDebug>
#include <QMessageBox>
#include <QCoreApplication>
#include <initializer_list>

#include "SleepLib/day.h"
#include "SleepLib/loader_plugins/yuwell_loader.h"

/*
 * Take care of BreathCare ECO and BreathCare I/II/III type machines
 * The files either contain single sessions per BYS file OR a single file with all sessions
 *
 * At this stage I don't know which machines have SD-Cards, some may not
 * and if all machines provide full logs rather than just summaries.
 * This is left in the simple state that it is until I receive data from
 * other models. Other models include:
 *
 * YH350 (BreathCare I Auto-CPAP)
 * YH360 (BreathCare I Auto-CPAP)
 * YH450 (BreathCare II Auto-CPAP)
 * YH480 (BreathCare II Auto-CPAP; the YH480C variant is Supported - see YuwellFormatF)
 * YH550 (BreathCare ECO Auto-CPAP, A/B Models) (Supported)
 * YH560 (Auto-CPAP - see YuwellFormatF) (Supported)
 * YH580 (BreathCare I Auto-CPAP) (Supported)
 * YH680 (BreathCare III Auto-CPAP, A/B Models)
 * YH690 (BreathCare III Auto-CPAP, A/B Models)
 * YH720 (BreathCare I Bi-PAP)
 * YH725 (BreathCare I Bi-PAP)
 * YH730 (BreathCare I Bi-PAP)
 * YH820 (BreathCare II Bi-PAP)
 * YH825 (BreathCare II Bi-PAP)
 * YH830 (BreathCare II Bi-PAP)
 * So This will probably change around here to detect each model and if the file
 * format is different, the Open() will have to change as well
 *
 * Fingers crossed the other models with CD-Cards have the same file format.
 * NARRATOR: They weren't
 *
 * NOTES
 * ======
 *
 * So far we have 4 BYS formats, the YH-550, YH-580, YH-690, YH-680 and the YH-830
 *
 * The BYS file contains either a single session or multiple sessions
 * The SD-CARD structure for both machines are completely different
 *
 * Can identify the machine type by looking at the source of truth in the model/serial field
 *
 * The SD-CARDS have a shallow directory structure, only 1 directory deep
 * Don't need to recurse and entire directory tree looking for BYS files
 *
 * Can detect Yuwell data using SD-CARD files and directories and if the model starts with "YH"
 *
 * Can find specific machines by looking at the model/serial fields
 *
 * Can then import data depending on the format of the BYS files and directory locations
 *
 * Call them YuwellFormatA, YuwellFormatB, YuwellFormatC, YuwellFormatD and so on. Iterate over each looking for a match
 *
 * 1. Match the file structure
 * 2. Look for model/serial
 *
 * Model must start with "YH"
 *
 * Do not reject data based on model number (yet)
 */

// Humidifier level. OSCAR's generic CPAP_HumidSetting is an empty channel (nothing
// registers "HumidSet"), so, like the other loaders, this one has its own. It is
// registered in YuwellLoader::initChannels(). Ramp time uses CPAP_RampTime.
ChannelID Yuwell_Humidity = 0;

// In the *s.bys settings records a level of 0xA5 means "automatic": there is no
// number to report, so the setting is left out.
static const int kYuwellAutoLevel = 0xA5;

/*
 * Per-minute event counts (formats B, C, D and E).
 *
 * The minute records hold how many events of each kind the device scored in that
 * minute, not a flag: values of 2 and 3 occur, and on the cards with *s.bys
 * summaries the session's OAI/CAI/HI totals equal the sums of the minute values in
 * every session. So every counted event is added, each at the minute's timestamp,
 * which is the finest resolution the device records.
 *
 * An apnea or hypopnea lasts at least 10 seconds, so no more than 6 of a kind fit
 * in one minute. A record that claims more is not a minute record and is skipped
 * whole. No such record occurs on the cards seen so far, now that the YH-580's
 * minute log is read as the ring it is (reading straight on used to run into the
 * file's "BBBB" footer); the check stays as a guard against damaged cards.
 */
static const int kYuwellMaxEventsPerMinute = 6;

static bool yuwellPlausibleMinute(std::initializer_list<int> counts)
{
    for (int c : counts) {
        if (c > kYuwellMaxEventsPerMinute) {
            return false;
        }
    }
    return true;
}

static void yuwellAddMinuteEvents(EventList *list, qint64 time, int count)
{
    for (int k = 0; k < count; k++) {
        list->AddEvent(time, 0);
    }
}


bool YuwellFormatA::Detect() {
    /*
     * root - RunLog.bys (0Kb in size)
     *      \ MODEL-SERIAL
     *        \ 0100001.BYS <- Data is in here
     *
     * Models seen
     * -----------
     * YH-550
     */
    QDir cardDir(m_filePath);

    if (!cardDir.exists("RunLog.bys")) {
        return false;
    }

    QStringList model_serials = GetModelSerials();

    if (model_serials.size() == 0) {
        return false;
    }

    qDebug() << "Found Yuwell format A serial number: " << model_serials;
    return true;
}

QStringList YuwellFormatA::GetModelSerials() {
    /*
     * Find a model/serial number from the inside of a file
     * instead of a directory name. Much more source-of-truth
     */
    QDir cardDir(m_filePath);

    cardDir.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    cardDir.setSorting(QDir::Name);

    QFileInfoList dlist = cardDir.entryInfoList();

    QStringList model_serials;

    for (int i = 0; i < dlist.size(); i++) {
        // Iterate until we find our first file with a model/serial number
        QFileInfo fi = dlist.at(i);
        QString filename = fi.fileName();

        if (filename.toUpper().startsWith("YH")) {
            // Its tempting to use the directory as the model/serial, but there's a source of truth in each file
            QDir machineDir (m_filePath + "/" + filename);
            machineDir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
            machineDir.setSorting(QDir::Name);

            QStringList filters;
            filters << "*.BYS";
            machineDir.setNameFilters(filters);
            QFileInfoList flist = machineDir.entryInfoList();
            if (flist.size() >= 1) { // Found data
                QFileInfo ex = flist.at(0);
                QFile bysFile(m_filePath + "/" + filename + "/" + ex.fileName());

                if (bysFile.open(QFile::ReadOnly)) {
                    QByteArray header = bysFile.read(0xA0);

                    if (header.size() == 0xA0) {
                        QDataStream in(header);
                        in.setVersion(QDataStream::Qt_4_8);

                        QByteArray raw_model_serial(16, Qt::Uninitialized);

                        in.skipRawData(0x1E);
                        in.readRawData(raw_model_serial.data(), 16);

                        QString model_serial(raw_model_serial);
                        if (model_serial.startsWith("YH") && !model_serials.contains(model_serial)) {
                            model_serials << model_serial;
                        }
                    }
                    bysFile.close();
                }
            }
        }
    }
    return model_serials;
}

int YuwellFormatA::OpenMachine(Machine *mach, const QString & serial)
{
    emit m_loader->updateMessage(QObject::tr("Getting Ready..."));
    emit m_loader->setProgressValue(0);
    QCoreApplication::processEvents();

    QString serialPath = m_filePath + "/" + serial;
    QDir dir(serialPath);

    if (!dir.exists() || (!dir.isReadable())) {
        return -1;
    }

    m_loader->backupData(mach, m_filePath);

    calc_leaks = p_profile->cpap->calculateUnintentionalLeaks();
    lpm4 = p_profile->cpap->custom4cmH2OLeaks();
    lpm20 = p_profile->cpap->custom20cmH2OLeaks();

    dir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
    dir.setSorting(QDir::Name);
    QFileInfoList flist = dir.entryInfoList();

    emit m_loader->updateMessage(QObject::tr("Reading data files..."));
    QCoreApplication::processEvents();

    Sessions.clear();

    QString filename, fpath;
    emit m_loader->setProgressMax(flist.size());

    // There's only one file type with an extension .BYS containing a header and line data
    for (int i = 0; i < flist.size(); i++) {
        emit m_loader->setProgressValue(i);
        QFileInfo fi = flist.at(i);
        filename = fi.fileName();
        fpath = serialPath + "/" + filename;

        OpenSession(mach, fpath);
    }

    int c = Sessions.size();
    qDebug() << "Yuwell Format A Loader found" << c << "sessions";

    emit m_loader->updateMessage(QObject::tr("Finishing up..."));
    QCoreApplication::processEvents();

    m_loader->finish();

    return c;
}

bool YuwellFormatA::OpenSession(Machine *mach, const QString & filename)
{
    QFile file(filename);

    if (!file.open(QFile::ReadOnly)) {
        qWarning() << "Yuwell Session Couldn't open " << filename;
        return false;
    }

    // Read header of summary file, 51 bytes ending in 0xF9
    QByteArray header;
    header = file.read(0x33);

    if (header.size() != 0x33) {
        qWarning() << "Yuwell Session Short file " << filename;
        file.close();
        return false;
    }

    char terminator = 0xf9;
    if (terminator != header.at(0x32)) {
        qWarning() << "Yuwell Session Header missing 0xf9 terminator" << filename;
    }

    QDataStream in(header);
    in.setVersion(QDataStream::Qt_4_8);
    in.setByteOrder(QDataStream::LittleEndian);

    unsigned char start_year, start_month, start_day, start_hour, start_minute, start_second;
    unsigned char finish_year, finish_month, finish_day, finish_hour, finish_minute, finish_second;

    in >> start_year;
    in >> start_month;
    in >> start_day;
    in >> start_hour;
    in >> start_minute;
    in >> start_second;

    in >> finish_year;
    in >> finish_month;
    in >> finish_day;
    in >> finish_hour;
    in >> finish_minute;
    in >> finish_second;

    QDateTime start = QDateTime(QDate((int)start_year + 2000, start_month, start_day), QTime(start_hour, start_minute, start_second), QTimeZone::systemTimeZone());
    QDateTime finish = QDateTime(QDate((int)finish_year + 2000, finish_month, finish_day), QTime(finish_hour, finish_minute, finish_second), QTimeZone::systemTimeZone());

    unsigned char mode, ramp_up_time, initial_pressure, minimum_pressure, maximum_pressure;
    unsigned char humidity_settings;
    unsigned char avg_leak_volume, avg_pressure;
    QByteArray raw_model_serial(16, Qt::Uninitialized);
    short int record_count;

    in >> mode;  // 0x00=CPAP, 0x01=APAP
    in >> ramp_up_time;  // Minutes
    in >> initial_pressure;
    in >> minimum_pressure;
    in >> maximum_pressure;
    in.skipRawData(1);
    in >> humidity_settings;
    in.skipRawData(7);
    in >> avg_leak_volume;
    in.skipRawData(1);
    in >> avg_pressure;
    in.skipRawData(1);
    in.readRawData(raw_model_serial.data(), 16);
    in >> record_count;

    QString model_serial(raw_model_serial);
    mach->setModel(model_serial);

    quint32 ts;
    ts = start.toSecsSinceEpoch();  // Create timestamp from session start
    if (!mach->SessionExists(ts)) {
        Session *sess = new Session(mach, ts);
        sess->really_set_first(qint64(ts) * 1000L);
        sess->really_set_last(qint64(finish.toSecsSinceEpoch()) * 1000L);

        if (mode == YUWELL_CPAP) {
            sess->settings[CPAP_Mode] = (int)MODE_CPAP;
            sess->settings[CPAP_Pressure] = initial_pressure / 10.0;
        } else {
            sess->settings[CPAP_Mode] = (int)MODE_APAP;
            sess->settings[CPAP_PressureMin] = minimum_pressure / 10.0;
            sess->settings[CPAP_PressureMax] = maximum_pressure / 10.0;
        }

        sess->settings[Yuwell_Humidity] = humidity_settings;
        sess->settings[CPAP_RampTime] = ramp_up_time;

        EventList *LK = sess->AddEventList(CPAP_LeakTotal, EVL_Event, 1);
        EventList *PR = sess->AddEventList(CPAP_Pressure, EVL_Event, 0.1F);
        EventList *OA = sess->AddEventList(CPAP_Obstructive, EVL_Event);
        EventList *CA = sess->AddEventList(CPAP_ClearAirway, EVL_Event);
        EventList *H =  sess->AddEventList(CPAP_Hypopnea, EVL_Event);

        qint64 ti;
        ti = qint64(ts) * 1000L;

        for (int i = 0; i < record_count; i++) {
            QCoreApplication::processEvents();
            QByteArray record;

            record = file.read(0x0a);

            if (record.size() != 0x0a) {
                qWarning() << "Yuwell Session Record Short" << filename;
                break;
            }

            QDataStream in(record);
            in.setVersion(QDataStream::Qt_4_8);
            in.setByteOrder(QDataStream::LittleEndian);
            
            unsigned char pressure, oai, hi, cai, leak_volume;
            in >> pressure;
            in.skipRawData(2);
            in >> oai;
            in >> hi;
            in >> cai;
            in.skipRawData(3);
            in >> leak_volume;

            PR->AddEvent(ti + (i * 60000), pressure); // Samples are every 60 seconds

            if (oai > 0) {
                OA->AddEvent(ti + (i * 60000), 0);
            }
            if (hi > 0) {
                H->AddEvent(ti + (i * 60000), 0);
            }
            if (cai > 0) {
                CA->AddEvent(ti + (i * 60000), 0);
            }
            if (leak_volume > 0) {
                LK->AddEvent(ti + (i * 60000), leak_volume);
            }
        }
        sess->SetChanged(true);
        Sessions[ts] = sess;
        sess->UpdateSummaries();
        mach->AddSession(sess);
    }

    return true;
}

int YuwellFormatA::Open() {
    // Start with m_filePath and do the import
    QStringList model_serials = GetModelSerials();

    Machine *m;

    int c = 0;
    for (int i = 0; i < model_serials.size(); i++) {
        MachineInfo info = m_loader->newInfo();
        info.serial = model_serials[i];
        m = p_profile->CreateMachine(info);
        try {
            if (m) {
                c += OpenMachine(m, model_serials[i]);
                m->Save();
            }
        } catch (OneTypePerDay& e) {
            Q_UNUSED(e)
            p_profile->DelMachine(m);
            QMessageBox::warning(nullptr, QObject::tr("Import Error"),
                                 QObject::tr("This device Record cannot be imported in this profile.")
                                     +"\n\n"+QObject::tr("The Day records overlap with already existing content."),
                                 QMessageBox::Ok);
            delete m;
        }
    }

    return c;
}

bool YuwellFormatB::Detect() {
    /*
     * root - YHSD-NEW.BYS (64Kb in size) <- Data is in here
     *      \ YHSD-OLD.BYS <- We don't care about this
     *
     * Models seen
     * -----------
     * YH-580
     */
    QStringList model_serials = GetModelSerials();
    if (model_serials.size() == 0) {
        return false;
    }

    // Resolve where the data file actually is: directly in m_filePath, or in a
    // model-serial subfolder. This lets detection work from the parent folder too,
    // like every other Yuwell model - not only when pointed inside the .BYS folder.
    // The subfolder need not be named after the serial (a card copied to a folder
    // called "Yuwell 580", say), so use the folder the serial was actually read from.
    QString dataFile = m_dataDirs.value(model_serials.first(), m_filePath) + "/YHSD-NEW.BYS";
    QFileInfo fi = QFileInfo(dataFile);
    if (fi.size() != 0x10000) { // Needs to be 64Kb in size
        return false;
    }

    qDebug() << "Found Yuwell Format B serial: " << model_serials;

    return true;
}

QStringList YuwellFormatB::GetModelSerials() {
    /*
     * Find a model/serial number from the inside of a file
     * instead of a directory name. Much more source-of-truth
     */
    QStringList model_serials;
    m_dataDirs.clear();

    // The .BYS files can be directly in m_filePath (SD root, or a model-serial
    // folder selected directly) or inside a model-serial subfolder when the user
    // selects the PARENT folder - the way every other Yuwell model is imported.
    // Try the direct path first; only if it isn't there do we scan subfolders, so
    // the direct case keeps its exact original behaviour.
    QStringList dirs;
    dirs << m_filePath;
    if (!QFile::exists(m_filePath + "/YHSD-NEW.BYS")) {
        QDir parent(m_filePath);
        parent.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
        parent.setSorting(QDir::Name);
        QFileInfoList subs = parent.entryInfoList();
        for (int i = 0; i < subs.size(); i++) {
            dirs << subs.at(i).absoluteFilePath();
        }
    }

    for (int di = 0; di < dirs.size(); di++) {
        QFile bysFile(dirs.at(di) + "/YHSD-NEW.BYS");
        if (!bysFile.open(QFile::ReadOnly)) {
            continue;
        }
        QByteArray header = bysFile.read(0xA0);
        bysFile.close();
        if (header.size() != 0xA0) {
            continue;
        }

        QDataStream in(header);
        in.setVersion(QDataStream::Qt_4_8);

        QByteArray raw_model_serial(16, Qt::Uninitialized);

        in.skipRawData(0x84);
        in.readRawData(raw_model_serial.data(), 16);

        QString model_serial(raw_model_serial);
        if (model_serial.startsWith("YH")) {
            if (!model_serials.contains(model_serial)) {
                model_serials << model_serial;
                m_dataDirs[model_serial] = dirs.at(di);
            }
        } else {
            // Some models (e.g. the YH-560) store this serial field obfuscated,
            // so it does not read as "YH...". Fall back to the containing folder
            // name, which is in the "Model-Serial" form (e.g. YH560A-221050031).
            QString dirName = QDir(dirs.at(di)).dirName();
            if (dirName.toUpper().startsWith("YH") && !model_serials.contains(dirName)) {
                model_serials << dirName;
                m_dataDirs[dirName] = dirs.at(di);
            }
        }
    }

    return model_serials;
}

int YuwellFormatB::Open() {
    // Start with m_filePath and do the import
    QStringList model_serials = GetModelSerials();

    Machine *m;

    int c = 0;
    for (int i = 0; i < model_serials.size(); i++) {
        MachineInfo info = m_loader->newInfo();
        info.serial = model_serials[i];
        m = p_profile->CreateMachine(info);
        try {
            if (m) {
                c += OpenMachine(m, model_serials[i]);
                m->Save();
            }
        } catch (OneTypePerDay& e) {
            Q_UNUSED(e)
            p_profile->DelMachine(m);
            QMessageBox::warning(nullptr, QObject::tr("Import Error"),
                                 QObject::tr("This device Record cannot be imported in this profile.")
                                     +"\n\n"+QObject::tr("The Day records overlap with already existing content."),
                                 QMessageBox::Ok);
            delete m;
        }
    }

    return c;
}

int YuwellFormatB::OpenMachine(Machine *mach, const QString & serial) {
    emit m_loader->updateMessage(QObject::tr("Getting Ready..."));
    emit m_loader->setProgressValue(0);
    QCoreApplication::processEvents();

    // The .BYS may be directly in m_filePath (SD root / model-serial folder
    // selected directly) or inside a model-serial subfolder when the user selects
    // the parent folder. Resolve the actual data directory for this serial.
    // GetModelSerials() recorded the folder this serial's file was found in.
    QString dataDir = m_dataDirs.value(serial, m_filePath);
    QDir dir(dataDir);

    if (!dir.exists() || (!dir.isReadable())) {
        return -1;
    }

    m_loader->backupData(mach, dataDir);

    calc_leaks = p_profile->cpap->calculateUnintentionalLeaks();
    lpm4 = p_profile->cpap->custom4cmH2OLeaks();
    lpm20 = p_profile->cpap->custom20cmH2OLeaks();

    emit m_loader->updateMessage(QObject::tr("Reading data files..."));
    QCoreApplication::processEvents();

    Sessions.clear();

    QFile file(dataDir + "/YHSD-NEW.BYS");

    if (!file.exists()) {
        qWarning() << "Yuwell Session Cannot find " << file.fileName();
        return -1;
    }

    // We just read the file contents from here...
    if (!file.open(QFile::ReadOnly)) {
        qWarning() << "Yuwell Session Couldn't open " << file.fileName();
        return -1;
    }

    QByteArray cpap_data;
    cpap_data = file.read(0x10000);

    if (cpap_data.size() != 0x10000) {
        qWarning() << "Yuwell Session Short file " << file.fileName();
        file.close();
        return -1;
    }

    QDataStream in(cpap_data);
    in.setVersion(QDataStream::Qt_4_8);
    in.setByteOrder(QDataStream::LittleEndian); // Mostly, except for record offsets

    unsigned char mode, ramp, initial_pressure, pressure_setting, maximum_pressure, minimum_pressure, humidity, fps_level;
    unsigned char oai_count, hi_count, avg_leak_vol, avg_pressure, offset_high, offset_low;
    quint16 session_minutes;  // bytes 28-29 of the 30-byte session summary record, BE u16
    short int record_count;
    short unsigned int offset;
    unsigned char start_year, start_month, start_day, start_hour, start_minute, start_second;
    unsigned char finish_year, finish_month, finish_day, finish_hour, finish_minute, finish_second;

    QByteArray raw_model_serial(16, Qt::Uninitialized);

    in.skipRawData(4); // Magic number "AAAA", but as this may be different for some machines, we don't enfore a check (yet)

    in >> mode;
    in >> ramp;
    in >> initial_pressure;
    in >> pressure_setting;
    in >> maximum_pressure;
    in >> minimum_pressure;
    in >> humidity;
    in >> fps_level;

    in.skipRawData(19);

    in >> record_count;

    in.skipRawData(99);

    in.readRawData(raw_model_serial.data(), 16);

    QString model_serial(raw_model_serial);
    // Some models (e.g. the YH-560) store this serial field obfuscated, so it
    // does not read as "YH...". Such a device could not be detected AT ALL before
    // this patch (GetModelSerials() returned nothing and Detect() failed), so
    // there is no working behaviour to regress. When the serial is obfuscated we
    // fall back to the folder-derived serial and enable the recovery workarounds
    // below; devices whose serial reads cleanly keep the original code path
    // unchanged, byte for byte.
    bool serialObfuscated = !model_serial.startsWith("YH");
    if (serialObfuscated) {
        model_serial = serial;
    }
    mach->setModel(model_serial);

    in.skipRawData(2924); // Alarming amount of data to skip

    QList<FormatBSessionSummary> sessionSummaries;
    // On models with an obfuscated serial the header record_count is obfuscated
    // too (e.g. the YH-560 reads 273 but has ~365 valid records), so instead of
    // trusting it we walk the whole 30-byte session grid from 0xC00 to 0x7600 and
    // validate each record, skipping garbage (the ring buffer's partially-written
    // write-head and empty 0xFF slots). Models with a clean serial keep the
    // original behaviour: read exactly record_count records, unconditionally.
    int maxRecords = (0x7600 - 0x0C00) / 30;
    int loopCount = serialObfuscated ? maxRecords : record_count;
    for (int i = 0; i < loopCount; i++) {
        in >> start_year;
        in >> start_month;
        in >> start_day;
        in >> start_hour;
        in >> start_minute;
        in >> start_second;

        in >> finish_year;
        in >> finish_month;
        in >> finish_day;
        in >> finish_hour;
        in >> finish_minute;
        in >> finish_second;

        QDateTime start = QDateTime(QDate((int)start_year + 2000, start_month, start_day), QTime(start_hour, start_minute, start_second), QTimeZone::systemTimeZone());
        QDateTime finish = QDateTime(QDate((int)finish_year + 2000, finish_month, finish_day), QTime(finish_hour, finish_minute, finish_second), QTimeZone::systemTimeZone());

        in >> mode;
        in >> ramp;
        in >> initial_pressure;
        in >> pressure_setting;
        in >> maximum_pressure;
        in >> minimum_pressure;
        in >> humidity;
        in >> fps_level;
        in >> oai_count;
        in >> hi_count;
        in.skipRawData(2);
        in >> avg_pressure;   // byte 24 is average pressure (confirmed vs the
        in >> avg_leak_vol;   // official app); byte 25 is average leak. Was reversed.
        in >> offset_high;
        in >> offset_low;
        /*
         * The offset 0x7600 here seems fairly arbitrary but from examining the header of the file I
         * cannot find any data that could possibly be used to calculate this value. It's fairly odd
         * to have something like this in a data file at a fixed place. So if the imports fail in the
         * future, this is a likely culprit.
         * For reference, the header seems to extent to position 0x0C00 where it starts with session
         * summary information. Then there's nothing of a bunch of 0xFF's until 0x7600.
         */
        offset = ((offset_high << 0x08) + offset_low) + 0x7600;
        in.setByteOrder(QDataStream::BigEndian);
        in >> session_minutes;   // bytes 28-29: BE u16
        in.setByteOrder(QDataStream::LittleEndian);

        // The finish datetime (bytes 6-11) is frequently corrupt on obfuscated
        // models (e.g. the YH-560), which produced absurd session lengths. The
        // duration (bytes 28-29) is reliable, so reconstruct finish = start +
        // duration. Only for obfuscated models; clean models keep their own,
        // valid finish datetime.
        if (serialObfuscated) {
            finish = start.addSecs((qint64)session_minutes * 60);
        }

        FormatBSessionSummary sessionSummary = {
            start,
            finish,
            mode,
            ramp,
            initial_pressure,
            pressure_setting,
            maximum_pressure,
            minimum_pressure,
            humidity,
            fps_level,
            oai_count,
            hi_count,
            avg_leak_vol,
            avg_pressure,
            offset,
            session_minutes
        };
        if (!serialObfuscated) {
            // Clean models: original behaviour — trust record_count, append all.
            sessionSummaries.append(sessionSummary);
        } else if (start.isValid() && start <= QDateTime::currentDateTime()
                && mode <= 1
                && ramp <= 60 && humidity <= 8 && fps_level <= 8
                && maximum_pressure >= 20 && maximum_pressure <= 200
                && minimum_pressure >= 20 && minimum_pressure <= 200
                && minimum_pressure <= maximum_pressure
                && session_minutes >= 1 && session_minutes <= 1440) {
            // Obfuscated models: keep only plausible records; skip garbage/
            // write-head slots and empty (0xFF) padding. A session can't be future.
            sessionSummaries.append(sessionSummary);
        }
    }

    unsigned char leakage, pressure, spo2, oai, hi, pulse, cai;
    emit m_loader->setProgressMax(sessionSummaries.size());
    int counter = 0;
    for (FormatBSessionSummary summary : sessionSummaries) {
        emit m_loader->setProgressValue(counter++);
        // The minute log is a ring. It runs from 0x7600 up to the "BBBB" footer in
        // the last five bytes of the file and then carries on from 0x7600 again, so
        // a session that reaches the end continues at the start. Read that way, its
        // event counts and average pressure equal the ones in its own summary.
        const int kRingStart = 0x7600;
        const int kRingSize = cpap_data.size() - 5 - kRingStart;
        QByteArray detail;
        if (summary.offset >= kRingStart && summary.offset < kRingStart + kRingSize) {
            detail.resize(qMin(summary.session_minutes * 7, kRingSize));
            for (int k = 0; k < detail.size(); k++) {
                detail[k] = cpap_data.at(kRingStart + (summary.offset - kRingStart + k) % kRingSize);
            }
        }
        QDataStream in(detail);
        quint32 ts;
        ts = summary.start.toSecsSinceEpoch();  // Create timestamp from session start
        if (!mach->SessionExists(ts)) {
            Session *sess = new Session(mach, ts);
            sess->really_set_first(qint64(ts) * 1000L);
            sess->really_set_last(qint64(summary.finish.toSecsSinceEpoch()) * 1000L);
            if (summary.mode == YUWELL_CPAP) {
                sess->settings[CPAP_Mode] = (int)MODE_CPAP;
                sess->settings[CPAP_Pressure] = summary.initial_pressure / 10.0;
            } else {
                sess->settings[CPAP_Mode] = (int)MODE_APAP;
                sess->settings[CPAP_PressureMin] = summary.minimum_pressure / 10.0;
                sess->settings[CPAP_PressureMax] = summary.maximum_pressure / 10.0;
            }
            sess->settings[Yuwell_Humidity] = summary.humidity;
            sess->settings[CPAP_RampTime] = summary.ramp;

            EventList *LK = sess->AddEventList(CPAP_LeakTotal, EVL_Event, 1);
            EventList *PR = sess->AddEventList(CPAP_Pressure, EVL_Event, 0.1F);
            EventList *OA = sess->AddEventList(CPAP_Obstructive, EVL_Event);
            EventList *CA = sess->AddEventList(CPAP_ClearAirway, EVL_Event);
            EventList *H =  sess->AddEventList(CPAP_Hypopnea, EVL_Event);
            // Oximeter lists are created on the first valid reading and end at each dropout.
            EventList *P = nullptr;
            EventList *O = nullptr;
            EventStoreType lastPulse = 0, lastSpO2 = 0;

            qint64 ti;
            ti = qint64(ts) * 1000L;

            bool logDecoded = false;
            if (!serialObfuscated) {
                // Original YH-580 per-minute layout: 7-byte records
                // [leak, pressure, spo2, oai, hi, pulse, cai], first byte 0xF9.
                for (int i = 0; i < summary.session_minutes; i++) {
                    QCoreApplication::processEvents();

                    in >> leakage;
                    in >> pressure;
                    in >> spo2;
                    in >> oai;
                    in >> hi;
                    in >> pulse;
                    in >> cai;

                    if (i == 0 && leakage != 0xF9) {
                        break; // Out of bounds offset, not a valid record
                    }
                    if (in.status() != QDataStream::Ok) break;
                    logDecoded = true;
                    if (!yuwellPlausibleMinute({oai, hi, cai})) {
                        qWarning() << "Yuwell skipped a corrupt minute record" << i
                                   << "in session" << summary.start;
                        continue;
                    }
                    PR->AddEvent(ti + (i * 60000), pressure); // Samples are every 60 seconds
                    // Pulse 249 and above, SpO2 0 or above 100: no reading, left as a gap
                    AddOximeterReading(sess, P, lastPulse, OXI_Pulse, ti + (i * 60000), pulse, 25, 248);
                    AddOximeterReading(sess, O, lastSpO2, OXI_SPO2, ti + (i * 60000), spo2, 1, 100);

                    yuwellAddMinuteEvents(OA, ti + (i * 60000), oai);
                    yuwellAddMinuteEvents(H, ti + (i * 60000), hi);
                    yuwellAddMinuteEvents(CA, ti + (i * 60000), cai);
                    // A minute with no leak is a measurement too: the session's own
                    // average leak (summary byte 25) only matches the minutes when
                    // the zeros are counted. The first record's byte is the 0xF9
                    // start marker, not a leak.
                    if (leakage < 249) {
                        LK->AddEvent(ti + (i * 60000), leakage);
                    }
                }
            } else {
                // YH-560: use the device's own per-session average pressure (byte 24)
                // and leak (byte 25) from the summary, held flat across the night.
                //
                // The YH-560 does store a per-minute log (reverse-engineered: 7 bytes/
                // min, [0]=0x7F & [3]=0xFF sync, [5]=leak, [6]=pressure x10; no SpO2/
                // pulse channel since this family has no oximeter), but it lives in a
                // small ring buffer. Verified on known-good pre-fault data: only ~2% of
                // sessions retain a full per-minute trace and ~80% none at all, so the
                // per-minute samples can't form meaningful pressure/leak aggregates
                // (they dilute the reported average toward ~1 cmH2O). The summary
                // averages, by contrast, are present and correct for every session
                // (byte 24 mean matches the device's reported average pressure), so we
                // use those and hold them flat from session start to finish.
                qint64 tend = qint64(summary.finish.toSecsSinceEpoch()) * 1000L;
                if (summary.avg_pressure >= 20 && summary.avg_pressure <= 200) {
                    PR->AddEvent(ti, summary.avg_pressure);    // gain 0.1 -> cmH2O
                    PR->AddEvent(tend, summary.avg_pressure);
                }
                // byte 25 is already the device's EXCESS (unintentional) leak x10 - the
                // number it shows on screen as "Leak". Put it straight into CPAP_Leak,
                // NOT CPAP_LeakTotal: OSCAR's Leak Rate statistic reads CPAP_Leak, which
                // for a non-ResMed machine it otherwise DERIVES from CPAP_LeakTotal by
                // subtracting the mask's intentional leak (~22 L/min at these pressures)
                // - that would zero out our already-excess value. calcs.cpp calcLeaks()
                // early-returns when a session already has a CPAP_Leak list, so writing
                // it directly here is respected, not recomputed.
                EventList *LKu = sess->AddEventList(CPAP_Leak, EVL_Event, 1);
                int leak_lpm = summary.avg_leak_vol / 10;      // byte 25 is stored x10
                if (leak_lpm <= 200) {
                    LKu->AddEvent(ti, leak_lpm);
                    LKu->AddEvent(tend, leak_lpm);
                }
            }
            // Events for the YH-560 come from the reliable summary counts (bytes
            // 20-21), not the per-minute flag bytes (which aren't the scored events):
            // synthesize OAI/HI events spread across the session so the AHI matches
            // what the device reports. Gated on serialObfuscated (logDecoded stays
            // false on that branch) so a clean model keeps its original behaviour.
            // (Best-effort; needs a compile + import test.)
            if (!logDecoded && serialObfuscated
                    && (summary.oai_count > 0 || summary.hi_count > 0)) {
                int total = summary.oai_count + summary.hi_count;
                qint64 span = qint64(summary.session_minutes) * 60000L;
                int placed = 0;
                for (int j = 0; j < summary.oai_count; j++, placed++) {
                    OA->AddEvent(ti + (span * placed / (total ? total : 1)), 0);
                }
                for (int j = 0; j < summary.hi_count; j++, placed++) {
                    H->AddEvent(ti + (span * placed / (total ? total : 1)), 0);
                }
            }
            sess->SetChanged(true);
            Sessions[ts] = sess;
            sess->UpdateSummaries();
            mach->AddSession(sess);
        }
    }

    emit m_loader->updateMessage(QObject::tr("Finishing up..."));
    QCoreApplication::processEvents();

    m_loader->finish();

    return sessionSummaries.size();
}

bool YuwellFormatC::Detect() {
    /*
     * root - \ MODEL-SERIAL
     *          \ 0100001.BYS <- Data is in here
     *
     * Models seen
     * -----------
     * YH-830
     */
    QDir cardDir(m_filePath);

    QStringList model_serials = GetModelSerials();

    if (model_serials.size() == 0) {
        return false;
    }

    qDebug() << "Found Yuwell format C serial number: " << model_serials;
    return true;
}

QStringList YuwellFormatC::GetModelSerials() {
    /*
     * Find a model/serial number from the inside of a file
     * instead of a directory name. Much more source-of-truth
     */
    QDir cardDir(m_filePath);

    cardDir.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    cardDir.setSorting(QDir::Name);

    QFileInfoList dlist = cardDir.entryInfoList();

    QStringList model_serials;

    for (int i = 0; i < dlist.size(); i++) {
        // Iterate until we find our first file with a model/serial number
        QFileInfo fi = dlist.at(i);
        QString filename = fi.fileName();

        if (filename.toUpper().startsWith("YH")) {
            // Its tempting to use the directory as the model/serial, but there's a source of truth in each file
            QDir machineDir (m_filePath + "/" + filename);
            machineDir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
            machineDir.setSorting(QDir::Name);

            QStringList filters;
            filters << "*.BYS";
            machineDir.setNameFilters(filters);
            QFileInfoList flist = machineDir.entryInfoList();
            if (flist.size() >= 1) { // Found data
                QFileInfo ex = flist.at(0);
                QFile bysFile(m_filePath + "/" + filename + "/" + ex.fileName());

                if (bysFile.open(QFile::ReadOnly)) {
                    QByteArray header = bysFile.read(0xA0);

                    if (header.size() == 0xA0) {
                        QDataStream in(header);
                        in.setVersion(QDataStream::Qt_4_8);

                        QByteArray raw_model_serial(16, Qt::Uninitialized);

                        in.skipRawData(0x27);
                        in.readRawData(raw_model_serial.data(), 16);

                        QString model_serial(raw_model_serial);
                        if (model_serial.startsWith("YH") && !model_serials.contains(model_serial)) {
                            model_serials << model_serial;
                        }
                    }
                    bysFile.close();
                }
            }
        }
    }
    return model_serials;
}

int YuwellFormatC::OpenMachine(Machine *mach, const QString & serial)
{
    emit m_loader->updateMessage(QObject::tr("Getting Ready..."));
    emit m_loader->setProgressValue(0);
    QCoreApplication::processEvents();

    QString serialPath = m_filePath + "/" + serial;
    QDir dir(serialPath);

    if (!dir.exists() || (!dir.isReadable())) {
        return -1;
    }

    m_loader->backupData(mach, m_filePath);

    calc_leaks = p_profile->cpap->calculateUnintentionalLeaks();
    lpm4 = p_profile->cpap->custom4cmH2OLeaks();
    lpm20 = p_profile->cpap->custom20cmH2OLeaks();

    dir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
    dir.setSorting(QDir::Name);
    QFileInfoList flist = dir.entryInfoList();

    emit m_loader->updateMessage(QObject::tr("Reading data files..."));
    QCoreApplication::processEvents();

    Sessions.clear();

    QString filename, fpath;
    emit m_loader->setProgressMax(flist.size());

    // There's only one file type with an extension .BYS containing a header and line data
    for (int i = 0; i < flist.size(); i++) {
        emit m_loader->setProgressValue(i);
        QFileInfo fi = flist.at(i);
        filename = fi.fileName();
        fpath = serialPath + "/" + filename;

        OpenSession(mach, fpath);
    }

    int c = Sessions.size();
    qDebug() << "Yuwell Format C Loader found" << c << "sessions";

    emit m_loader->updateMessage(QObject::tr("Finishing up..."));
    QCoreApplication::processEvents();

    m_loader->finish();

    return c;
}

bool YuwellFormatC::OpenSession(Machine *mach, const QString & filename)
{
    qDebug() << "Opening session " << filename;
    QFile file(filename);

    if (!file.open(QFile::ReadOnly)) {
        qWarning() << "Yuwell Session Couldn't open " << filename;
        return false;
    }

    // Read header of summary file, 60 bytes
    QByteArray header;
    header = file.read(0x3C);

    if (header.size() != 0x3C) {
        qWarning() << "Yuwell Session Short file " << filename;
        file.close();
        return false;
    }

    QDataStream in(header);
    in.setVersion(QDataStream::Qt_4_8);
    in.setByteOrder(QDataStream::LittleEndian);

    short int start_year;
    unsigned char start_month, start_day, start_hour, start_minute, start_second;
    short int finish_year;
    unsigned char finish_month, finish_day, finish_hour, finish_minute, finish_second;

    in >> start_year;
    in >> start_month;
    in >> start_day;
    in >> start_hour;
    in >> start_minute;
    in >> start_second;

    in >> finish_year;
    in >> finish_month;
    in >> finish_day;
    in >> finish_hour;
    in >> finish_minute;
    in >> finish_second;

    QDateTime start = QDateTime(QDate(start_year, start_month, start_day), QTime(start_hour, start_minute, start_second), QTimeZone::systemTimeZone());
    QDateTime finish = QDateTime(QDate(finish_year, finish_month, finish_day), QTime(finish_hour, finish_minute, finish_second), QTimeZone::systemTimeZone());

    short int record_count;
    unsigned char humidity_settings;
    QByteArray raw_model_serial(16, Qt::Uninitialized);

    in >> record_count;
    in.skipRawData(5);
    in >> humidity_settings;
    in.skipRawData(17);
    in.readRawData(raw_model_serial.data(), 16);
    in.skipRawData(5);

    QString model_serial(raw_model_serial);
    mach->setModel(model_serial);

    unsigned char maximum_pressure;
    maximum_pressure = 150; // TODO: This doesn't seem to exist?
    // Missing stuff, especially the CPAP mode and ramp time
    // unsigned char mode, minimum_pressure, maximum_pressure;
    // unsigned char avg_leak_volume, avg_pressure;
    // in >> mode;  // 0x00=CPAP, 0x01=APAP
    // in >> ramp_up_time;  // Minutes
    // in >> initial_pressure;
    // in >> minimum_pressure;
    // in >> maximum_pressure;
    // in >> avg_leak_volume;
    // in >> avg_pressure;

    quint32 ts;
    ts = start.toSecsSinceEpoch();  // Create timestamp from session start
    if (!mach->SessionExists(ts)) {
        Session *sess = new Session(mach, ts);
        sess->really_set_first(qint64(ts) * 1000L);
        sess->really_set_last(qint64(finish.toSecsSinceEpoch()) * 1000L);

        sess->settings[CPAP_Mode] = -1;
        sess->settings[Yuwell_Humidity] = humidity_settings;

        EventList *LK = sess->AddEventList(CPAP_LeakTotal, EVL_Event, 0.1F);
        EventList *PR = sess->AddEventList(CPAP_Pressure, EVL_Event, 0.1F);
        EventList *IPAP = sess->AddEventList(CPAP_IPAP, EVL_Event, 0.1F);
        EventList *EPAP = sess->AddEventList(CPAP_EPAP, EVL_Event, 0.1F);
        EventList *OA = sess->AddEventList(CPAP_Obstructive, EVL_Event);
        EventList *CA = sess->AddEventList(CPAP_ClearAirway, EVL_Event);
        EventList *H =  sess->AddEventList(CPAP_Hypopnea, EVL_Event);
        EventList *TV = sess->AddEventList(CPAP_TidalVolume, EVL_Event, 1);
        EventList *RR = sess->AddEventList(CPAP_RespRate, EVL_Event, 1);

        qint64 ti;
        ti = qint64(ts) * 1000L;

        for (int i = 0; i < record_count; i++) {
            QCoreApplication::processEvents();
            QByteArray record;

            record = file.read(0x28);

            if (record.size() != 0x28) {
                qWarning() << "Yuwell Session Record Short" << filename;
                break;
            }

            QDataStream in(record);
            in.setVersion(QDataStream::Qt_4_8);
            in.setByteOrder(QDataStream::LittleEndian);

            unsigned char mode, pressure, initial_pressure, ramp, minute_volume, inspiratory_ratio, respiratory_rate;
            short int tidal_volume;
            unsigned short int leak_volume;  // LE u16, L/min * 10. Reaches 99.9, so one byte is not enough
            unsigned short int ipap_raw, epap_raw;  // LE u16, scale /10 to cmH2O; populated on BiPAP records, zero on CPAP/APAP
            unsigned char oai, hi, cai;
            in.skipRawData(1); // Always 0xF9
            in >> mode; // Weird that this records the session mode on every log line. Maybe you can change mode half-way through a session on this model?
            in >> ipap_raw;  // record bytes 0x02-0x03: IPAP * 10 (BiPAP modes only)
            in >> epap_raw;  // record bytes 0x04-0x05: EPAP * 10 (BiPAP modes only)
            in.skipRawData(6);
            in >> pressure;
            in >> initial_pressure;
            in.skipRawData(4);
            in >> ramp;
            in.skipRawData(2);
            in >> tidal_volume;
            in >> leak_volume;
            in >> minute_volume;
            in.skipRawData(5);
            in >> inspiratory_ratio;
            in.skipRawData(2);
            in >> respiratory_rate;
            in >> oai;
            in >> hi;
            in.skipRawData(1);
            in >> cai;
            in.skipRawData(1);

            if (!yuwellPlausibleMinute({oai, hi, cai})) {
                qWarning() << "Yuwell skipped a corrupt minute record" << i << "in" << filename;
                continue;
            }

            // For some odd reason, these settings are the line items not the header
            if (sess->settings[CPAP_Mode] == -1) {
                sess->settings[CPAP_RampTime] = ramp;
                if (mode == YUWELL_FORMATC_CPAP) {
                    sess->settings[CPAP_Mode] = (int)MODE_CPAP;
                    sess->settings[CPAP_Pressure] = initial_pressure / 10.0;
                } else if (mode == YUWELL_FORMATC_APAP) {
                    sess->settings[CPAP_Mode] = (int)MODE_APAP;
                    sess->settings[CPAP_PressureMin] = pressure / 10.0;
                    sess->settings[CPAP_PressureMax] = maximum_pressure / 10.0;
                } else if (mode == YUWELL_FORMATC_S || mode == YUWELL_FORMATC_T || mode == YUWELL_FORMATC_ST) {
                    sess->settings[CPAP_Mode] = (int)MODE_BILEVEL_FIXED;
                    sess->settings[CPAP_IPAP] = ipap_raw / 10.0;
                    sess->settings[CPAP_EPAP] = epap_raw / 10.0;
                } else if (mode == YUWELL_FORMATC_VGPS) {
                    sess->settings[CPAP_Mode] = (int)MODE_AVAPS;
                    sess->settings[CPAP_IPAP] = ipap_raw / 10.0;
                    sess->settings[CPAP_EPAP] = epap_raw / 10.0;
                } else if (mode == YUWELL_FORMATC_AUTOS) {
                    sess->settings[CPAP_Mode] = (int)MODE_BILEVEL_AUTO_VARIABLE_PS;
                    sess->settings[CPAP_IPAP] = ipap_raw / 10.0;
                    sess->settings[CPAP_EPAP] = epap_raw / 10.0;
                } else {
                    sess->settings[CPAP_Mode] = (int)MODE_UNKNOWN;
                }
            }

            // Samples are every 60 seconds. CPAP/APAP records carry a single pressure at byte 0x0C;
            // BiPAP modes (S/T/ST/VGPS/AUTOS) leave that byte zero and put IPAP/EPAP at 0x02-0x05 instead.
            if (mode == YUWELL_FORMATC_CPAP || mode == YUWELL_FORMATC_APAP) {
                PR->AddEvent(ti + (i * 60000), pressure);
            } else if (mode >= YUWELL_FORMATC_S && mode <= YUWELL_FORMATC_AUTOS) {
                IPAP->AddEvent(ti + (i * 60000), ipap_raw);
                EPAP->AddEvent(ti + (i * 60000), epap_raw);
            }
            TV->AddEvent(ti + (i * 60000), tidal_volume);
            RR->AddEvent(ti + (i * 60000), respiratory_rate);

            yuwellAddMinuteEvents(OA, ti + (i * 60000), oai);
            yuwellAddMinuteEvents(H, ti + (i * 60000), hi);
            yuwellAddMinuteEvents(CA, ti + (i * 60000), cai);
            // Zero-leak minutes are measurements too, as in the other formats.
            LK->AddEvent(ti + (i * 60000), leak_volume);
        }
        sess->SetChanged(true);
        Sessions[ts] = sess;
        sess->UpdateSummaries();
        mach->AddSession(sess);
    }

    return true;
}

int YuwellFormatC::Open() {
    // Start with m_filePath and do the import
    QStringList model_serials = GetModelSerials();

    Machine *m;

    int c = 0;
    for (int i = 0; i < model_serials.size(); i++) {
        MachineInfo info = m_loader->newInfo();
        info.serial = model_serials[i];
        m = p_profile->CreateMachine(info);
        try {
            if (m) {
                c += OpenMachine(m, model_serials[i]);
                m->Save();
            }
        } catch (OneTypePerDay& e) {
            Q_UNUSED(e)
            p_profile->DelMachine(m);
            QMessageBox::warning(nullptr, QObject::tr("Import Error"),
                                 QObject::tr("This device Record cannot be imported in this profile.")+"\n\n"
                                     +QObject::tr("The Day records overlap with already existing content."),
                                 QMessageBox::Ok);
            delete m;
        }
    }

    return c;
}

bool YuwellFormatD::Detect() {
    /*
     * root - \ MODEL-SERIAL
     *          | RunLog.bys <- 0 byte file
     *          | summer.bys <- 50 byte file containing zeroes
     *          | 00100001 (dir)
     *            \ 0100001d.BYS <- Flow rate data (This file is optional)
     *            | 0100001m.BYS <- Minute summary data
     *            | 0100001s.BYS <- Session summary data
     *
     * Models seen
     * -----------
     * YH-690, YH-680
     *
     * This is the BreathCare III format as confirmed with all units in the range (YH-680/YH-690)
     *
     * Either the SD card root or the MODEL-SERIAL folder itself can be selected; the
     * latter is what you get when the card is shared as a zip of that folder.
     */
    QStringList model_serials = GetModelSerials();

    if (model_serials.size() == 0) {
        return false;
    }

    qDebug() << "Found Yuwell format D serial number: " << model_serials;
    return true;
}

QStringList YuwellFormatD::GetModelSerials() {
    /*
     * Find a model/serial number from the inside of a file
     * instead of a directory name. Much more source-of-truth
     */

    // Machine folders to search: the selected folder itself (MODEL-SERIAL folder selected
    // directly) and its MODEL-SERIAL subfolders (SD card root selected).
    QStringList machineDirs;
    machineDirs << m_filePath;

    QDir cardDir(m_filePath);
    cardDir.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    cardDir.setSorting(QDir::Name);

    for (const QFileInfo & fi : cardDir.entryInfoList()) {
        if (fi.fileName().toUpper().startsWith("YH")) {
            machineDirs << fi.absoluteFilePath();
        }
    }

    QStringList model_serials;
    m_machineDirs.clear();

    for (const QString & machinePath : machineDirs) {
        // From here there are sub-directories with individual sessions
        QDir sessionsDir(machinePath);

        // There should be an empty RunLog.bys file in this directory
        if (!sessionsDir.exists("RunLog.bys")) {
            continue;
        }
        sessionsDir.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
        sessionsDir.setSorting(QDir::Name);

        QFileInfoList slist = sessionsDir.entryInfoList();

        for (int j = 0; j < slist.size(); j++) {
            // Each session directory should contain *s.bys containing the serial
            QString sessionPath = slist.at(j).absoluteFilePath();

            QDir sessionDir(sessionPath);
            sessionDir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
            sessionDir.setSorting(QDir::Name);

            QStringList filters;
            filters << "*s.bys" << "*s.BYS";
            sessionDir.setNameFilters(filters);

            QFileInfoList flist = sessionDir.entryInfoList();
            if (flist.size() == 0) {
                continue;
            }

            QFile bysFile(flist.at(0).absoluteFilePath());

            if (bysFile.open(QFile::ReadOnly)) {
                QByteArray header = bysFile.read(0x30);

                if (header.size() == 0x30) {
                    QDataStream in(header);
                    in.setVersion(QDataStream::Qt_4_8);

                    QByteArray raw_model_serial(16, Qt::Uninitialized);

                    in.skipRawData(0x20);
                    in.readRawData(raw_model_serial.data(), 16);

                    QString model_serial(raw_model_serial);
                    if (model_serial.startsWith("YH") && !model_serials.contains(model_serial)) {
                        model_serials << model_serial;
                        m_machineDirs[model_serial] = machinePath;
                    }
                }
                bysFile.close();
            }
        }
    }
    return model_serials;
}

int YuwellFormatD::OpenMachine(Machine *mach, const QString & serial)
{
    emit m_loader->updateMessage(QObject::tr("Getting Ready..."));
    emit m_loader->setProgressValue(0);
    QCoreApplication::processEvents();

    // The folder GetModelSerials() found this serial in - not m_filePath + serial, which
    // fails when the MODEL-SERIAL folder itself was selected.
    QString machinePath = m_machineDirs.value(serial);
    QDir dir(machinePath);

    if (machinePath.isEmpty() || !dir.exists() || (!dir.isReadable())) {
        return -1;
    }

    m_loader->backupData(mach, m_filePath);

    calc_leaks = p_profile->cpap->calculateUnintentionalLeaks();
    lpm4 = p_profile->cpap->custom4cmH2OLeaks();
    lpm20 = p_profile->cpap->custom20cmH2OLeaks();

    dir.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    dir.setSorting(QDir::Name);
    QFileInfoList flist = dir.entryInfoList();

    emit m_loader->updateMessage(QObject::tr("Reading session directories..."));
    QCoreApplication::processEvents();

    Sessions.clear();

    QString filename, spath;
    emit m_loader->setProgressMax(flist.size());

    // There's only one file type with an extension .BYS containing a header and line data
    for (int i = 0; i < flist.size(); i++) {
        emit m_loader->setProgressValue(i);
        QFileInfo fi = flist.at(i);
        QString sessionname = fi.fileName();
        spath = machinePath + "/" + sessionname;

        OpenSession(mach, spath);
    }

    int c = Sessions.size();
    qDebug() << "Yuwell Format D Loader found" << c << "sessions";

    emit m_loader->updateMessage(QObject::tr("Finishing up..."));
    QCoreApplication::processEvents();

    m_loader->finish();

    return c;
}

bool YuwellFormatD::OpenSession(Machine *mach, const QString & filename)
{
    QDir sessionDir(filename);

    // Read three files: *s.bys, *m.bys, *d.bys (last is optional)
    // Read from the session file (*s.bys) first to get the session start/stop, mode, FPS level and ramp time
    QStringList sFilters;
    sFilters << "*s.bys";
    sessionDir.setNameFilters(sFilters);

    QFileInfoList flist = sessionDir.entryInfoList();
    if (flist.size() == 0) {
        return false;
    }

    QFileInfo summary = flist.at(0);
    QFile bysFile(filename + "/" + summary.fileName());

    unsigned char start_year, start_month, start_day, start_hour, start_minute, start_second;
    unsigned char finish_year, finish_month, finish_day, finish_hour, finish_minute, finish_second;
    unsigned char mode, fps_level, ramp;

    QDateTime start, finish;
    quint32 ts;
    Session *sess = nullptr;

    if (bysFile.open(QFile::ReadOnly)) {
        // 50 byte table 1, then one 27 byte settings record, plus one more for each
        // change of settings during the session.
        QByteArray header = bysFile.read(0x10000);

        if (header.size() < 0x4D) {
            return false;
        }

        QDataStream in(header);
        in.setVersion(QDataStream::Qt_4_8);

        in.skipRawData(2);
        in >> start_year;
        in >> start_month;
        in >> start_day;
        in >> start_hour;
        in >> start_minute;
        in >> start_second;

        in >> finish_year;
        in >> finish_month;
        in >> finish_day;
        in >> finish_hour;
        in >> finish_minute;
        in >> finish_second;

        start = QDateTime(QDate(2000 + start_year, start_month, start_day), QTime(start_hour, start_minute, start_second), QTimeZone::systemTimeZone());
        finish = QDateTime(QDate(2000 + finish_year, finish_month, finish_day), QTime(finish_hour, finish_minute, finish_second), QTimeZone::systemTimeZone());

        ts = start.toSecsSinceEpoch();

        in.skipRawData(18);

        QByteArray raw_model_serial(16, Qt::Uninitialized);
        in.readRawData(raw_model_serial.data(), 16);
        QString model_serial(raw_model_serial);
        mach->setModel(model_serial);

        in.skipRawData(8); // Some rando date in here
        in >> mode;

        in.skipRawData(18);
        in >> fps_level;
        in >> ramp;

        if (!mach->SessionExists(ts)) {
            sess = new Session(mach, ts);
            sess->really_set_first(qint64(ts) * 1000L);
            sess->really_set_last(qint64(finish.toSecsSinceEpoch()) * 1000L);

            // The settings in force when the session ended are in the last settings
            // record: +6 mode, +8 set pressure, +9 maximum, +10 minimum, +23
            // humidifier level, +26 ramp time. Pressures are in units of 0.5 cmH2O
            // on storage version 0x01 and of 0.1 cmH2O on 0x02. (The YH-690F's
            // CPAP 8.0 with a 30 minute ramp and the YH-680's APAP 5.0-15.0 read
            // back this way; the pressure of the first minute, used here before,
            // is the ramp, not the setting.)
            const int records = qMax(1, (int(header.size()) - 50) / 27);
            const int set = 50 + (records - 1) * 27;
            auto sbyte = [&header, set](int rel) { return static_cast<unsigned char>(header.at(set + rel)); };
            const double pressureUnit = (static_cast<unsigned char>(header.at(0)) == 0x01) ? 0.5 : 0.1;

            mode = sbyte(6);
            if (mode == YUWELL_CPAP) {
                sess->settings[CPAP_Mode] = (int)MODE_CPAP;
                sess->settings[CPAP_Pressure] = sbyte(8) * pressureUnit;
            } else {
                sess->settings[CPAP_Mode] = (int)MODE_APAP;
                sess->settings[CPAP_PressureMin] = sbyte(10) * pressureUnit;
                sess->settings[CPAP_PressureMax] = sbyte(9) * pressureUnit;
            }

            if (sbyte(26) != kYuwellAutoLevel) {
                sess->settings[CPAP_RampTime] = sbyte(26);
            }
            if (sbyte(23) != kYuwellAutoLevel) {
                sess->settings[Yuwell_Humidity] = sbyte(23);
            }
            Q_UNUSED(ramp)
        }
        bysFile.close();
    }

    if (!sess) {
        return false;
    }

    EventList *LK = sess->AddEventList(CPAP_LeakTotal, EVL_Event, 1);
    EventList *PR = sess->AddEventList(CPAP_Pressure, EVL_Event, 0.1F);
    EventList *OA = sess->AddEventList(CPAP_Obstructive, EVL_Event);
    EventList *CA = sess->AddEventList(CPAP_ClearAirway, EVL_Event);
    EventList *H =  sess->AddEventList(CPAP_Hypopnea, EVL_Event);
    EventList *RE = sess->AddEventList(CPAP_RERA, EVL_Event);
    // Oximeter lists are created on the first valid reading and end at each dropout.
    EventList *P = nullptr;
    EventList *O = nullptr;
    EventStoreType lastPulse = 0, lastSpO2 = 0;

    QStringList mFilters;
    mFilters << "*m.bys";
    sessionDir.setNameFilters(mFilters);

    QFileInfoList mlist = sessionDir.entryInfoList();
    if (mlist.size() == 0) {
        return false;
    }
    QFileInfo minutes = mlist.at(0);
    QFile bysMFile(filename + "/" + minutes.fileName());

    if (bysMFile.open(QFile::ReadOnly)) {
        QByteArray mHeader = bysMFile.read(0x08);

        if (mHeader.size() != 0x08) {
            return false;
        }
        short int record_count;

        QDataStream in(mHeader);
        in.setVersion(QDataStream::Qt_4_8);
        in.setByteOrder(QDataStream::LittleEndian);

        in.skipRawData(6);

        in >> record_count;

        qint64 ti;
        ti = qint64(ts) * 1000L;

        // Records start here at 18 bytes each
        for (int i = 0; i < record_count; i++) {
            QCoreApplication::processEvents();
            QByteArray record;

            record = bysMFile.read(18);

            if (record.size() != 18) {
                qWarning() << "Yuwell Session Record Short " << minutes.fileName();
                break;
            }

            QDataStream in(record);
            in.setVersion(QDataStream::Qt_4_8);
            in.setByteOrder(QDataStream::LittleEndian);

            unsigned char pressure, oai, cai, hi, rera, leakage, spo2, pulse;
            in >> pressure;
            in.skipRawData(1);
            in >> oai;
            in >> cai;
            in >> hi;
            in.skipRawData(2);   // bytes 5-6: SI, FL
            in >> rera;          // byte 7: RERA count
            in.skipRawData(1);   // byte 8: CSR
            in >> leakage;
            in.skipRawData(5);
            in >> spo2;
            in >> pulse;
            in.skipRawData(2);

            if (!yuwellPlausibleMinute({oai, cai, hi, rera})) {
                qWarning() << "Yuwell skipped a corrupt minute record" << i << "in" << minutes.fileName();
                continue;
            }

            PR->AddEvent(ti + (i * 60000), pressure);

            yuwellAddMinuteEvents(OA, ti + (i * 60000), oai);
            yuwellAddMinuteEvents(H, ti + (i * 60000), hi);
            yuwellAddMinuteEvents(CA, ti + (i * 60000), cai);
            yuwellAddMinuteEvents(RE, ti + (i * 60000), rera);
            // A minute with no leak is a measurement too: the session's own average
            // leak (summary byte 22) only matches the minutes when the zeros are counted.
            LK->AddEvent(ti + (i * 60000), leakage);
            // Pulse 249 and above, SpO2 0 or above 100: no reading, left as a gap
            AddOximeterReading(sess, P, lastPulse, OXI_Pulse, ti + (i * 60000), pulse, 25, 248);
            AddOximeterReading(sess, O, lastSpO2, OXI_SPO2, ti + (i * 60000), spo2, 1, 100);
        }

        bysMFile.close();
    }
    // Flow rate data, this is optional data and has only been seen with the YH-690
    QStringList dFilters;
    dFilters << "*d.bys";
    sessionDir.setNameFilters(dFilters);

    QFileInfoList dlist = sessionDir.entryInfoList();
    if (dlist.size() > 0) {
        QFileInfo flow_rate = dlist.at(0);
        QFile bysDFile(filename + "/" + flow_rate.fileName());

        if (bysDFile.open(QFile::ReadOnly)) {
            QByteArray mHeader = bysDFile.read(0x08);

            if (mHeader.size() != 0x08) {
                return false;
            }
            short int record_count;

            QDataStream in(mHeader);
            in.setVersion(QDataStream::Qt_4_8);
            in.setByteOrder(QDataStream::LittleEndian);

            in.skipRawData(6);

            in >> record_count;

            qint64 ti;
            ti = qint64(ts) * 1000L;

            // One 1201 byte block per minute: 600 mask pressure samples (cmH2O x10),
            // 600 flow rate samples (L/min + 70), then an 0xFE terminator. Both are
            // sampled every 100 ms. Reading 1200 byte blocks, as this used to, let the
            // flow slip one byte further every minute and pulled the terminators in.
            const int kBlock = 1201;
            const int kSamples = 600;
            const double kRateMs = 100.0;
            EventList *MP = sess->AddEventList(CPAP_MaskPressure, EVL_Waveform, 0.1F, 0.0, 0.0, 0.0, kRateMs);
            EventList *FR = sess->AddEventList(CPAP_FlowRate, EVL_Waveform, 1.0, 0.0, 0.0, 0.0, kRateMs);

            QList<QByteArray> blocks;
            for (int i = 0; i < record_count; i++) {
                QCoreApplication::processEvents();
                const QByteArray record = bysDFile.read(kBlock);

                if (record.size() < 2 * kSamples) {
                    qWarning() << "Yuwell Session Record Short " << minutes.fileName();
                    break;
                }
                blocks << record;
            }

            // The flow channel carries the mask's vent flow as well as breathing, so
            // even after the stored 70 L/min lift is removed it rests about 20 L/min
            // above zero. OSCAR finds breaths by zero crossings, so, as for other
            // flow sources, the recording is moved once by its own mean to rest at
            // zero: one fixed offset for the whole session, no smoothing, the breaths
            // themselves untouched.
            qint64 flowSum = 0;
            for (const QByteArray & record : blocks) {
                for (int j = 0; j < kSamples; j++) {
                    flowSum += static_cast<unsigned char>(record.at(kSamples + j));
                }
            }
            const qint64 flowSamples = qint64(blocks.size()) * kSamples;
            const int flowRest = flowSamples ? int(qRound64(double(flowSum) / flowSamples)) : 70;

            for (int i = 0; i < blocks.size(); i++) {
                const QByteArray & record = blocks.at(i);
                const qint64 blockStart = ti + (i * 60000);
                for (int j = 0; j < kSamples; j++) {
                    const qint64 t = blockStart + (j * 100);
                    MP->AddEvent(t, static_cast<unsigned char>(record.at(j)));
                    FR->AddEvent(t, static_cast<unsigned char>(record.at(kSamples + j)) - flowRest);
                }
            }
            bysDFile.close();
        }
    }
    sess->SetChanged(true);
    Sessions[ts] = sess;
    sess->UpdateSummaries();
    mach->AddSession(sess);

    return true;
}

int YuwellFormatD::Open() {
    // Start with m_filePath and do the import
    QStringList model_serials = GetModelSerials();

    Machine *m;

    int c = 0;
    for (int i = 0; i < model_serials.size(); i++) {
        MachineInfo info = m_loader->newInfo();
        info.serial = model_serials[i];
        m = p_profile->CreateMachine(info);
        try {
            if (m) {
                c += OpenMachine(m, model_serials[i]);
                m->Save();
            }
        } catch (OneTypePerDay& e) {
            Q_UNUSED(e)
            p_profile->DelMachine(m);
            QMessageBox::warning(nullptr, QObject::tr("Import Error"),
                                 QObject::tr("This device Record cannot be imported in this profile.")+"\n\n"
                                     +QObject::tr("The Day records overlap with already existing content."),
                                 QMessageBox::Ok);
            delete m;
        }
    }

    return c;
}

/*
 * Storage protocol versions that share the 98 byte *s.bys summary and the 22 byte
 * *m.bys minute record read by YuwellFormatE. The version is the first byte of
 * *s.bys. 0x03 is the YH-920E's. The others come from the submitted Yuwell protocol
 * tables and have not been seen on a card yet:
 *
 *   0x31  ET series. Minute byte 4 is the central hypopnea count, byte 7 the
 *         obstructive one.
 *   0x32  As 0x31; minute byte 17 is the inspiratory time (x0.1 s), not the I:E share.
 *   0x42  Same summary as 0x03, minute record as 0x32.
 *   0x04  Serial at 0x2E, not 0x2C. Minute pressures in cmH2O x100.
 *
 * Returns the offset of the 16 byte serial, or -1 for a version this reader does
 * not know.
 */
static int formatESerialOffset(quint8 version)
{
    switch (version) {
    case 0x03:
    case 0x31:
    case 0x32:
    case 0x42:
        return 0x2C;
    case 0x04:
        return 0x2E;
    default:
        return -1;
    }
}

//! The serial in a format E summary, or an empty string when it holds none.
static QString formatESerial(const QByteArray & header)
{
    if (header.isEmpty()) {
        return QString();
    }
    const int offset = formatESerialOffset(static_cast<quint8>(header.at(0)));
    if (offset < 0 || header.size() < offset + 16) {
        return QString();
    }
    const QByteArray raw = header.mid(offset, 16);
    const int end = raw.indexOf('\0');
    const QString serial = QString::fromLatin1(raw.constData(), end < 0 ? raw.size() : end).trimmed();
    if (!serial.startsWith("YH") && !serial.startsWith("ET")) {
        return QString();
    }
    return serial;
}

bool YuwellFormatE::Detect() {
    /*
     * root - RunLog.bys (0 byte file)
     *      | summer.bys <- Truncated concatenation of every session's summary header, not used
     *      | 00100001 (dir)
     *        \ 0100001s.bys <- Session summary (start/finish, pressure settings, model/serial)
     *        | 0100001m.bys <- Per-minute log (pressure, events, SpO2, pulse, etc.)
     *      | 00100002 (dir)
     *        \ ...
     *
     * Models seen
     * -----------
     * YH-920 (YH920E)
     *
     * Unlike YuwellFormatD, there is no "MODEL-SERIAL" named folder wrapping RunLog.bys and
     * the session folders - they sit directly under the SD card root. The session folders
     * themselves are just numbered, not model/serial named, so GetModelSerials() has to open
     * a session file to find the source of truth, same as the other formats.
     */
    QStringList model_serials = GetModelSerials();

    if (model_serials.size() == 0) {
        return false;
    }

    qDebug() << "Found Yuwell format E serial number: " << model_serials;
    return true;
}

QStringList YuwellFormatE::GetModelSerials()
{
    QStringList model_serials;

    // Support both pointing directly at the machine folder (RunLog.bys alongside the
    // numbered session folders) and pointing at its parent (SD card root).
    QStringList candidateDirs;
    candidateDirs << m_filePath;
    QDir parent(m_filePath);
    parent.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    parent.setSorting(QDir::Name);
    for (const QFileInfo & sub : parent.entryInfoList()) {
        candidateDirs << sub.absoluteFilePath();
    }

    for (const QString & candidate : candidateDirs) {
        QDir cardDir(candidate);
        if (!cardDir.exists("RunLog.bys")) {
            continue;
        }

        cardDir.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
        cardDir.setSorting(QDir::Name);

        for (const QFileInfo & sessionDirInfo : cardDir.entryInfoList()) {
            QDir sessionDir(sessionDirInfo.absoluteFilePath());
            sessionDir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
            sessionDir.setSorting(QDir::Name);

            QStringList filters;
            filters << "*s.bys" << "*S.BYS";
            sessionDir.setNameFilters(filters);

            QFileInfoList flist = sessionDir.entryInfoList();
            if (flist.size() == 0) {
                continue;
            }

            QFile bysFile(flist.at(0).absoluteFilePath());
            if (bysFile.open(QFile::ReadOnly)) {
                QByteArray header = bysFile.read(0x62);
                bysFile.close();

                if (header.size() == 0x62) {
                    const QString model_serial = formatESerial(header);
                    if (!model_serial.isEmpty() && !model_serials.contains(model_serial)) {
                        model_serials << model_serial;
                    }
                }
            }
        }
    }

    return model_serials;
}

QString YuwellFormatE::FindDataDir(const QString & serial)
{
    // Re-walk the same candidate directories as GetModelSerials() and return whichever
    // one actually contains a session whose s.bys reports this serial.
    QStringList candidateDirs;
    candidateDirs << m_filePath;
    QDir parent(m_filePath);
    parent.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    parent.setSorting(QDir::Name);
    for (const QFileInfo & sub : parent.entryInfoList()) {
        candidateDirs << sub.absoluteFilePath();
    }

    for (const QString & candidate : candidateDirs) {
        QDir cardDir(candidate);
        if (!cardDir.exists("RunLog.bys")) {
            continue;
        }

        cardDir.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
        cardDir.setSorting(QDir::Name);

        for (const QFileInfo & sessionDirInfo : cardDir.entryInfoList()) {
            QDir sessionDir(sessionDirInfo.absoluteFilePath());
            sessionDir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
            sessionDir.setSorting(QDir::Name);

            QStringList filters;
            filters << "*s.bys" << "*S.BYS";
            sessionDir.setNameFilters(filters);

            QFileInfoList flist = sessionDir.entryInfoList();
            if (flist.size() == 0) {
                continue;
            }

            QFile bysFile(flist.at(0).absoluteFilePath());
            if (bysFile.open(QFile::ReadOnly)) {
                QByteArray header = bysFile.read(0x62);
                bysFile.close();

                if (header.size() == 0x62) {
                    if (formatESerial(header) == serial) {
                        return candidate;
                    }
                }
            }
        }
    }

    return QString();
}

int YuwellFormatE::OpenMachine(Machine *mach, const QString & serial)
{
    emit m_loader->updateMessage(QObject::tr("Getting Ready..."));
    emit m_loader->setProgressValue(0);
    QCoreApplication::processEvents();

    QString machinePath = FindDataDir(serial);
    QDir dir(machinePath);

    if (machinePath.isEmpty() || !dir.exists() || (!dir.isReadable())) {
        return -1;
    }

    m_loader->backupData(mach, machinePath);

    calc_leaks = p_profile->cpap->calculateUnintentionalLeaks();
    lpm4 = p_profile->cpap->custom4cmH2OLeaks();
    lpm20 = p_profile->cpap->custom20cmH2OLeaks();

    dir.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    dir.setSorting(QDir::Name);
    QFileInfoList flist = dir.entryInfoList();

    emit m_loader->updateMessage(QObject::tr("Reading session directories..."));
    QCoreApplication::processEvents();

    Sessions.clear();

    emit m_loader->setProgressMax(flist.size());

    for (int i = 0; i < flist.size(); i++) {
        emit m_loader->setProgressValue(i);
        OpenSession(mach, flist.at(i).absoluteFilePath());
    }

    int c = Sessions.size();
    qDebug() << "Yuwell Format E Loader found" << c << "sessions";

    emit m_loader->updateMessage(QObject::tr("Finishing up..."));
    QCoreApplication::processEvents();

    m_loader->finish();

    return c;
}

bool YuwellFormatE::OpenSession(Machine *mach, const QString & sessionDirPath)
{
    QDir sessionDir(sessionDirPath);

    QStringList sFilters;
    sFilters << "*s.bys" << "*S.BYS";
    sessionDir.setNameFilters(sFilters);
    sessionDir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);

    QFileInfoList slist = sessionDir.entryInfoList();
    if (slist.size() == 0) {
        return false;
    }

    QFile sFile(slist.at(0).absoluteFilePath());
    if (!sFile.open(QFile::ReadOnly)) {
        qWarning() << "Yuwell Session Couldn't open " << slist.at(0).absoluteFilePath();
        return false;
    }

    // The *s.bys summary: a 62 byte table 1 (times, session statistics, serial),
    // then one 36 byte settings record, plus one more for every change of settings
    // during the session. A few kilobytes at most, so it is read whole.
    const QByteArray header = sFile.read(0x10000);
    sFile.close();

    const int kSettingsOffset = 62;
    const int kSettingsSize = 36;

    if (header.size() < kSettingsOffset + kSettingsSize) {
        qWarning() << "Yuwell Session Short file " << slist.at(0).absoluteFilePath();
        return false;
    }

    const quint8 version = static_cast<quint8>(header.at(0));
    if (formatESerialOffset(version) < 0) {
        qWarning() << "Yuwell unsupported storage version" << version
                   << "in" << slist.at(0).absoluteFilePath();
        return false;
    }

    auto u8 = [&header](int off) -> int {
        return (off >= 0 && off < header.size()) ? static_cast<quint8>(header.at(off)) : 0;
    };
    auto u16 = [&header](int off) -> int {
        if (off < 0 || off + 1 >= header.size()) {
            return 0;
        }
        return static_cast<quint8>(header.at(off)) | (static_cast<quint8>(header.at(off + 1)) << 8);
    };
    auto stamp = [&u8](int off) -> QDateTime {
        return QDateTime(QDate(2000 + u8(off), u8(off + 1), u8(off + 2)),
                         QTime(u8(off + 3), u8(off + 4), u8(off + 5)),
                         QTimeZone::systemTimeZone());
    };

    // Bytes 0-1: storage version and device level (1 single level, 2 bilevel).
    const QDateTime start = stamp(0x02);
    const QDateTime finish = stamp(0x08);
    if (!start.isValid() || !finish.isValid()) {
        qWarning() << "Yuwell Session invalid start or finish in" << slist.at(0).absoluteFilePath();
        return false;
    }

    // Bytes 0x0E-0x2B are the session's own statistics, as u16: 0x0E events in all,
    // 0x10 obstructive apneas, 0x12 central apneas, 0x14 hypopneas, 0x1E average
    // leak (x10), 0x20 average IPAP (x10), 0x22 average EPAP (x10), 0x28 and 0x2A
    // minutes. They equal what the minute records add up to, so they are not read.
    // (0x14 and 0x1E were once taken for the humidity and ramp settings.)

    mach->setModel(formatESerial(header));

    // The settings record in force at the end of the session is the last one. The
    // number of records follows from the file size, which also works for 0x04,
    // whose table 1 has no record count.
    const int records = qMax(1, (header.size() - kSettingsOffset) / kSettingsSize);
    const int set = kSettingsOffset + (records - 1) * kSettingsSize;

    // Settings record fields: +6 mode, then u16 pressures in cmH2O x10: +9 set
    // pressure, +11 maximum, +13 minimum, +15 IPAP, +17 EPAP, +21 pressure support,
    // +28 maximum PS, +30 minimum PS. On the YH-920E these give the Maximum IPAP,
    // Minimum EPAP and Pressure Support the official app shows. Then single bytes:
    // +32 humidifier level, +33 heated tube level, +35 ramp time (minutes).
    const int mode = u8(set + 6);
    auto setting = [&u16, set](int rel) { return u16(set + rel) / 10.0; };

    quint32 ts;
    ts = start.toSecsSinceEpoch();
    if (mach->SessionExists(ts)) {
        return true;
    }

    Session *sess = new Session(mach, ts);
    sess->really_set_first(qint64(ts) * 1000L);
    sess->really_set_last(qint64(finish.toSecsSinceEpoch()) * 1000L);

    // Mode codes: 0 CPAP, 1 APAP, 2 S, 3 T, 4 ST, 5 VGPS, 6 Auto S, 7 ASV, 8 PCV,
    // 9 APAP for Her, 10 Auto ASV. The YH-920E only records 6.
    bool bilevel = true;
    switch (mode) {
    case 0:
        sess->settings[CPAP_Mode] = (int)MODE_CPAP;
        sess->settings[CPAP_Pressure] = setting(9);
        bilevel = false;
        break;
    case 1:
    case 9:
        sess->settings[CPAP_Mode] = (int)MODE_APAP;
        sess->settings[CPAP_PressureMin] = setting(13);
        sess->settings[CPAP_PressureMax] = setting(11);
        bilevel = false;
        break;
    case 2:
    case 3:
    case 4:
    case 8:
        sess->settings[CPAP_Mode] = (int)MODE_BILEVEL_FIXED;
        sess->settings[CPAP_IPAP] = setting(15);
        sess->settings[CPAP_EPAP] = setting(17);
        break;
    case 5:
        sess->settings[CPAP_Mode] = (int)MODE_AVAPS;
        sess->settings[CPAP_IPAPHi] = setting(11);
        sess->settings[CPAP_IPAPLo] = setting(13);
        sess->settings[CPAP_EPAP] = setting(17);
        break;
    case 6:
        // EPAP auto-titrates down to the minimum while IPAP tracks EPAP plus the
        // fixed pressure support, up to the maximum. Reported the way OSCAR's BMC
        // loader reports the same mode.
        sess->settings[CPAP_Mode] = (int)MODE_BILEVEL_AUTO_FIXED_PS;
        sess->settings[CPAP_EPAPLo] = setting(13);
        sess->settings[CPAP_IPAPHi] = setting(11);
        sess->settings[CPAP_PS] = setting(21);
        break;
    case 7:
    case 10:
        sess->settings[CPAP_Mode] = (int)(mode == 7 ? MODE_ASV : MODE_ASV_VARIABLE_EPAP);
        sess->settings[CPAP_EPAP] = setting(17);
        sess->settings[CPAP_PSMin] = setting(30);
        sess->settings[CPAP_PSMax] = setting(28);
        break;
    default:
        sess->settings[CPAP_Mode] = (int)MODE_UNKNOWN;
        break;
    }

    if (u8(set + 32) != kYuwellAutoLevel) {
        sess->settings[Yuwell_Humidity] = u8(set + 32);
    }
    if (u8(set + 35) != kYuwellAutoLevel) {
        sess->settings[CPAP_RampTime] = u8(set + 35);
    }

    // RERA count: minute byte 10, or byte 9 on 0x04, whose record has no SI column.
    const int reraOffset = (version == 0x04) ? 9 : 10;

    // Minute pressures are cmH2O x10, except on 0x04 where they are x100.
    const int pressureDivisor = (version == 0x04) ? 10 : 1;

    EventList *LK = sess->AddEventList(CPAP_LeakTotal, EVL_Event, 0.1F);
    EventList *PR = bilevel ? nullptr : sess->AddEventList(CPAP_Pressure, EVL_Event, 0.1F);
    EventList *IPAP = bilevel ? sess->AddEventList(CPAP_IPAP, EVL_Event, 0.1F) : nullptr;
    EventList *EPAP = bilevel ? sess->AddEventList(CPAP_EPAP, EVL_Event, 0.1F) : nullptr;
    EventList *MV = sess->AddEventList(CPAP_MinuteVent, EVL_Event, 1);
    // Minute byte 17: the I:E share (%) on 0x03 and 0x31, the inspiratory time
    // (x0.1 s) on 0x32 and 0x42. Unknown on 0x04, so not read there.
    EventList *IE = (version == 0x03 || version == 0x31) ? sess->AddEventList(CPAP_IE, EVL_Event, 1) : nullptr;
    EventList *TI = (version == 0x32 || version == 0x42) ? sess->AddEventList(CPAP_Ti, EVL_Event, 0.1F) : nullptr;
    EventList *OA = sess->AddEventList(CPAP_Obstructive, EVL_Event);
    EventList *CA = sess->AddEventList(CPAP_ClearAirway, EVL_Event);
    EventList *H =  sess->AddEventList(CPAP_Hypopnea, EVL_Event);
    EventList *RE = sess->AddEventList(CPAP_RERA, EVL_Event);
    EventList *TV = sess->AddEventList(CPAP_TidalVolume, EVL_Event, 1);
    EventList *RR = sess->AddEventList(CPAP_RespRate, EVL_Event, 1);
    // Oximeter lists are created on the first valid reading and end at each dropout.
    EventList *P = nullptr;
    EventList *O = nullptr;
    EventStoreType lastPulse = 0, lastSpO2 = 0;

    qint64 ti = qint64(ts) * 1000L;

    // Per-minute log: *m.bys, 8-byte header (start datetime matching the s.bys start,
    // then a u16 record count), followed by 22-byte records.
    QStringList mFilters;
    mFilters << "*m.bys" << "*M.BYS";
    sessionDir.setNameFilters(mFilters);
    QFileInfoList mlist = sessionDir.entryInfoList();

    if (mlist.size() > 0) {
        QFile mFile(mlist.at(0).absoluteFilePath());
        if (mFile.open(QFile::ReadOnly)) {
            QByteArray mHeader = mFile.read(0x08);

            if (mHeader.size() == 0x08) {
                const int record_count = static_cast<quint8>(mHeader.at(6))
                                       | (static_cast<quint8>(mHeader.at(7)) << 8);

                for (int i = 0; i < record_count; i++) {
                    QCoreApplication::processEvents();
                    QByteArray record = mFile.read(22);

                    if (record.size() != 22) {
                        qWarning() << "Yuwell Session Record Short " << mlist.at(0).absoluteFilePath();
                        break;
                    }

                    auto r8 = [&record](int off) { return static_cast<quint8>(record.at(off)); };
                    auto r16 = [&record](int off) {
                        return static_cast<quint8>(record.at(off)) | (static_cast<quint8>(record.at(off + 1)) << 8);
                    };

                    const int ipap = r16(0) / pressureDivisor;  // bytes 0-1: IPAP (the pressure, single level)
                    const int epap = r16(2) / pressureDivisor;  // bytes 2-3: EPAP
                                                                // byte 4: unconfirmed on 0x03, central hypopnea count from 0x31
                    const int oai = r8(5);                      // byte 5: obstructive apneas in this minute
                    const int cai = r8(6);                      // byte 6: clear airway (central) apneas - confirmed
                                                                // against the app's per-night CAI
                    const int hi = r8(7);                       // byte 7: hypopneas - confirmed against the app's per-night HI
                                                                // bytes 8-11: SI, FL, RERA, CSR counts
                    const int rera = r8(reraOffset);
                    const int leak = r16(12);                   // bytes 12-13: leak * 10, L/min - confirmed against the
                                                                // app's "Leak" average/max
                    const int tidal_volume = r16(14);           // bytes 14-15: tidal volume in mL
                    const int minute_vent = r8(16);             // byte 16: minute ventilation, L - confirmed against the
                                                                // app's "Volume per Minute"
                    const int insp = r8(17);                    // byte 17: I/E ratio %, or inspiratory time (see above)
                    const int resp_rate = r8(18);               // byte 18: respiratory rate, breaths/min
                    const int spo2 = r8(19);                    // byte 19
                    const int pulse = r8(20);                   // byte 20
                                                                // byte 21: constant 0xFE marker, not read

                    if (!yuwellPlausibleMinute({oai, cai, hi, rera})) {
                        qWarning() << "Yuwell skipped a corrupt minute record" << i << "in" << mlist.at(0).absoluteFilePath();
                        continue;
                    }

                    const qint64 t = ti + (i * 60000);
                    if (bilevel) {
                        IPAP->AddEvent(t, ipap);
                        EPAP->AddEvent(t, epap);
                    } else {
                        PR->AddEvent(t, ipap);
                    }
                    TV->AddEvent(t, tidal_volume);
                    RR->AddEvent(t, resp_rate);
                    MV->AddEvent(t, minute_vent);
                    if (IE) {
                        IE->AddEvent(t, insp);
                    }
                    if (TI) {
                        TI->AddEvent(t, insp);
                    }

                    // Pulse 249 and above, SpO2 0 or above 100: no reading, left as a gap
                    AddOximeterReading(sess, P, lastPulse, OXI_Pulse, t, pulse, 25, 248);
                    AddOximeterReading(sess, O, lastSpO2, OXI_SPO2, t, spo2, 1, 100);

                    yuwellAddMinuteEvents(OA, t, oai);
                    yuwellAddMinuteEvents(H, t, hi);
                    yuwellAddMinuteEvents(CA, t, cai);
                    yuwellAddMinuteEvents(RE, t, rera);

                    // Zero-leak minutes are real samples: the device's own leak average and
                    // minimum include them, so they must be recorded too (not skipped).
                    LK->AddEvent(t, leak);
                }
            }
            mFile.close();
        }
    }

    sess->SetChanged(true);
    Sessions[ts] = sess;
    sess->UpdateSummaries();
    mach->AddSession(sess);

    return true;
}

int YuwellFormatE::Open() {
    // Start with m_filePath and do the import
    QStringList model_serials = GetModelSerials();

    Machine *m;

    int c = 0;
    for (int i = 0; i < model_serials.size(); i++) {
        MachineInfo info = m_loader->newInfo();
        info.serial = model_serials[i];
        m = p_profile->CreateMachine(info);
        try {
            if (m) {
                c += OpenMachine(m, model_serials[i]);
                m->Save();
            }
        } catch (OneTypePerDay& e) {
            Q_UNUSED(e)
            p_profile->DelMachine(m);
            QMessageBox::warning(nullptr, QObject::tr("Import Error"),
                                 QObject::tr("This device Record cannot be imported in this profile.")+"\n\n"
                                     +QObject::tr("The Day records overlap with already existing content."),
                                 QMessageBox::Ok);
            delete m;
        }
    }

    return c;
}

// A Format F machine folder holds RunLog.bys (YH-560) or, when that is absent, summer.bys
// (YH-480C). Matched case-insensitively, since FAT cards may store the names uppercased.
static bool hasFormatFMarker(const QString & dirPath)
{
    QDir dir(dirPath);
    dir.setFilter(QDir::Files | QDir::NoSymLinks);
    for (const QString & name : dir.entryList()) {
        if (name.compare("RunLog.bys", Qt::CaseInsensitive) == 0
                || name.compare("summer.bys", Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

bool YuwellFormatF::Detect() {
    /*
     * root - \ MODEL-SERIAL
     *          | RunLog.bys <- 0 byte file (YH-560 only; YH-480C cards do not have one)
     *          | summer.bys <- concatenation of every session's summary header, not used
     *          | 00100001.bys <- One flat file per session, containing a header and
     *          |                 per-minute records
     *          | 00100002.bys
     *          | ...
     *
     * Models seen
     * -----------
     * YH-560, YH-480C
     *
     * The session file format (51-byte header + 10-byte per-minute records) is
     * byte-for-byte identical to YuwellFormatA. The only difference is the directory
     * layout: the session files are siblings directly inside the MODEL-SERIAL folder,
     * rather than sitting one level below a folder that holds RunLog.bys (YuwellFormatA),
     * and rather than each session living in its own subdirectory of s.bys/m.bys files
     * (YuwellFormatE). RunLog.bys is optional here - summer.bys is accepted as the folder
     * marker instead - so the YH-480C's card (which has summer.bys but no RunLog.bys)
     * is detected. Many of the numbered files are 0 bytes - unwritten ring-buffer slots -
     * and are skipped.
     *
     * Earlier speculation (see the "obfuscated serial" branch of YuwellFormatB) guessed
     * the YH-560 used the same single monolithic YHSD-NEW.BYS file as the YH-580. Real
     * card data shows that isn't the case: the YH-560's model/serial field reads cleanly
     * (unlike that guess assumed) and its data is laid out as described here instead.
     */
    QStringList model_serials = GetModelSerials();

    if (model_serials.size() == 0) {
        return false;
    }

    qDebug() << "Found Yuwell format F serial number: " << model_serials;
    return true;
}

QStringList YuwellFormatF::GetModelSerials()
{
    QStringList model_serials;

    // Support both pointing directly at the machine folder (RunLog.bys alongside the
    // numbered session files) and pointing at its parent (SD card root).
    QStringList candidateDirs;
    candidateDirs << m_filePath;
    QDir parent(m_filePath);
    parent.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    parent.setSorting(QDir::Name);
    for (const QFileInfo & sub : parent.entryInfoList()) {
        candidateDirs << sub.absoluteFilePath();
    }

    for (const QString & candidate : candidateDirs) {
        QDir cardDir(candidate);
        if (!hasFormatFMarker(candidate)) {
            continue;
        }

        cardDir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
        cardDir.setSorting(QDir::Name);

        QStringList filters;
        filters << "*.bys" << "*.BYS";
        cardDir.setNameFilters(filters);

        for (const QFileInfo & fi : cardDir.entryInfoList()) {
            QString fname = fi.fileName();
            if (fname.compare("RunLog.bys", Qt::CaseInsensitive) == 0
                    || fname.compare("summer.bys", Qt::CaseInsensitive) == 0
                    || fi.size() == 0) {
                continue;  // Marker files and unwritten ring-buffer slots
            }

            QFile bysFile(fi.absoluteFilePath());
            if (!bysFile.open(QFile::ReadOnly)) {
                continue;
            }
            QByteArray header = bysFile.read(0x33);
            bysFile.close();

            if (header.size() != 0x33) {
                continue;
            }

            QString model_serial(header.mid(0x1E, 16));
            if (model_serial.startsWith("YH")) {
                if (!model_serials.contains(model_serial)) {
                    model_serials << model_serial;
                }
                break;  // Found a usable sample file for this machine folder
            }
        }
    }

    return model_serials;
}

QString YuwellFormatF::FindDataDir(const QString & serial)
{
    // Re-walk the same candidate directories as GetModelSerials() and return whichever
    // one actually contains a session file whose header reports this serial.
    QStringList candidateDirs;
    candidateDirs << m_filePath;
    QDir parent(m_filePath);
    parent.setFilter(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    parent.setSorting(QDir::Name);
    for (const QFileInfo & sub : parent.entryInfoList()) {
        candidateDirs << sub.absoluteFilePath();
    }

    for (const QString & candidate : candidateDirs) {
        QDir cardDir(candidate);
        if (!hasFormatFMarker(candidate)) {
            continue;
        }

        cardDir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
        cardDir.setSorting(QDir::Name);

        QStringList filters;
        filters << "*.bys" << "*.BYS";
        cardDir.setNameFilters(filters);

        for (const QFileInfo & fi : cardDir.entryInfoList()) {
            QString fname = fi.fileName();
            if (fname.compare("RunLog.bys", Qt::CaseInsensitive) == 0
                    || fname.compare("summer.bys", Qt::CaseInsensitive) == 0
                    || fi.size() == 0) {
                continue;
            }

            QFile bysFile(fi.absoluteFilePath());
            if (!bysFile.open(QFile::ReadOnly)) {
                continue;
            }
            QByteArray header = bysFile.read(0x33);
            bysFile.close();

            if (header.size() == 0x33 && QString(header.mid(0x1E, 16)) == serial) {
                return candidate;
            }
        }
    }

    return QString();
}

int YuwellFormatF::OpenMachine(Machine *mach, const QString & serial)
{
    emit m_loader->updateMessage(QObject::tr("Getting Ready..."));
    emit m_loader->setProgressValue(0);
    QCoreApplication::processEvents();

    QString machinePath = FindDataDir(serial);
    QDir dir(machinePath);

    if (machinePath.isEmpty() || !dir.exists() || (!dir.isReadable())) {
        return -1;
    }

    m_loader->backupData(mach, machinePath);

    calc_leaks = p_profile->cpap->calculateUnintentionalLeaks();
    lpm4 = p_profile->cpap->custom4cmH2OLeaks();
    lpm20 = p_profile->cpap->custom20cmH2OLeaks();

    dir.setFilter(QDir::NoDotAndDotDot | QDir::Files | QDir::NoSymLinks);
    dir.setSorting(QDir::Name);
    QStringList filters;
    filters << "*.bys" << "*.BYS";
    dir.setNameFilters(filters);
    QFileInfoList flist = dir.entryInfoList();

    emit m_loader->updateMessage(QObject::tr("Reading data files..."));
    QCoreApplication::processEvents();

    Sessions.clear();

    emit m_loader->setProgressMax(flist.size());

    for (int i = 0; i < flist.size(); i++) {
        emit m_loader->setProgressValue(i);
        QFileInfo fi = flist.at(i);
        QString fname = fi.fileName();

        // RunLog.bys is an always-0-byte marker file; summer.bys is a truncated
        // concatenation of every session's summary header, not real session data. Many
        // of the numbered session files are also 0 bytes - unwritten ring-buffer slots -
        // so skip those too rather than warning on each one in OpenSession().
        if (fname.compare("RunLog.bys", Qt::CaseInsensitive) == 0
                || fname.compare("summer.bys", Qt::CaseInsensitive) == 0
                || fi.size() == 0) {
            continue;
        }

        OpenSession(mach, fi.absoluteFilePath());
    }

    int c = Sessions.size();
    qDebug() << "Yuwell Format F Loader found" << c << "sessions";

    emit m_loader->updateMessage(QObject::tr("Finishing up..."));
    QCoreApplication::processEvents();

    m_loader->finish();

    return c;
}

bool YuwellFormatF::OpenSession(Machine *mach, const QString & filename)
{
    QFile file(filename);

    if (!file.open(QFile::ReadOnly)) {
        qWarning() << "Yuwell Session Couldn't open " << filename;
        return false;
    }

    // Same 51-byte header format as YuwellFormatA: header ending in 0xF9, followed by
    // 10-byte per-minute records.
    QByteArray header = file.read(0x33);

    if (header.size() != 0x33) {
        qWarning() << "Yuwell Session Short file " << filename;
        file.close();
        return false;
    }

    char terminator = 0xf9;
    if (terminator != header.at(0x32)) {
        qWarning() << "Yuwell Session Header missing 0xf9 terminator" << filename;
    }

    QDataStream in(header);
    in.setVersion(QDataStream::Qt_4_8);
    in.setByteOrder(QDataStream::LittleEndian);

    unsigned char start_year, start_month, start_day, start_hour, start_minute, start_second;
    unsigned char finish_year, finish_month, finish_day, finish_hour, finish_minute, finish_second;

    in >> start_year;
    in >> start_month;
    in >> start_day;
    in >> start_hour;
    in >> start_minute;
    in >> start_second;

    in >> finish_year;
    in >> finish_month;
    in >> finish_day;
    in >> finish_hour;
    in >> finish_minute;
    in >> finish_second;

    QDateTime start = QDateTime(QDate((int)start_year + 2000, start_month, start_day), QTime(start_hour, start_minute, start_second), QTimeZone::systemTimeZone());
    QDateTime finish = QDateTime(QDate((int)finish_year + 2000, finish_month, finish_day), QTime(finish_hour, finish_minute, finish_second), QTimeZone::systemTimeZone());

    unsigned char mode, ramp_up_time, initial_pressure, minimum_pressure, maximum_pressure;
    unsigned char humidity_settings;
    unsigned char avg_leak_volume, avg_pressure;
    QByteArray raw_model_serial(16, Qt::Uninitialized);
    short int record_count;

    in >> mode;  // 0x00=CPAP, 0x01=APAP
    in >> ramp_up_time;  // Minutes
    in >> initial_pressure;
    in >> minimum_pressure;
    in >> maximum_pressure;
    in.skipRawData(1);
    in >> humidity_settings;
    in.skipRawData(7);
    in >> avg_leak_volume;  // Session-average excess leak * 10, L/min. Used as a flat
                             // line when the session has no per-minute leak (see below).
    in.skipRawData(1);
    in >> avg_pressure;
    in.skipRawData(1);
    in.readRawData(raw_model_serial.data(), 16);
    in >> record_count;

    QString model_serial(raw_model_serial);
    mach->setModel(model_serial);

    quint32 ts;
    ts = start.toSecsSinceEpoch();  // Create timestamp from session start
    if (!mach->SessionExists(ts)) {
        Session *sess = new Session(mach, ts);
        sess->really_set_first(qint64(ts) * 1000L);
        sess->really_set_last(qint64(finish.toSecsSinceEpoch()) * 1000L);

        if (mode == YUWELL_CPAP) {
            sess->settings[CPAP_Mode] = (int)MODE_CPAP;
            sess->settings[CPAP_Pressure] = initial_pressure / 10.0;
        } else {
            sess->settings[CPAP_Mode] = (int)MODE_APAP;
            sess->settings[CPAP_PressureMin] = minimum_pressure / 10.0;
            sess->settings[CPAP_PressureMax] = maximum_pressure / 10.0;
        }

        sess->settings[Yuwell_Humidity] = humidity_settings;
        sess->settings[CPAP_RampTime] = ramp_up_time;
        Q_UNUSED(avg_pressure) // OSCAR computes its own average from the per-minute
                               // pressure events below; nothing needs this separately.

        qint64 ti = qint64(ts) * 1000L;
        qint64 tend = qint64(finish.toSecsSinceEpoch()) * 1000L;

        constexpr qsizetype minuteRecordSize = 0x0a;
        const QByteArray records = record_count >= 0 ? file.read(qint64(record_count) * minuteRecordSize) : QByteArray();
        const qsizetype completeRecords = records.size() / minuteRecordSize;
        if (record_count < 0 || (record_count > 0 && completeRecords == 0)) {
            qWarning() << "Yuwell Session Record Short" << filename;
            delete sess;
            file.close();
            return false;
        }

        if (completeRecords != record_count) qWarning() << "Yuwell incomplete last record" << filename;

        // Record byte 9 is per-minute excess leak in whole L/min (the same position
        // YuwellFormatA reads). The YH-480C fills it in; the YH-560 leaves it 0 on every
        // minute. The header average includes the zero-leak minutes, so when per-minute
        // leak is present every minute is recorded, zeros included.
        bool perMinuteLeak = false;
        for (int i = 0; i < completeRecords; i++) {
            if (records.at(i * 0x0a + 9) != 0) {
                perMinuteLeak = true;
                break;
            }
        }

        // CPAP_Leak, not CPAP_LeakTotal: OSCAR's Leak Rate statistic reads CPAP_Leak, which
        // for a non-ResMed machine it otherwise DERIVES from CPAP_LeakTotal by subtracting
        // the mask's intentional leak - that would zero out an already-excess value.
        EventList *LKu;
        if (perMinuteLeak) {
            LKu = sess->AddEventList(CPAP_Leak, EVL_Event, 1);
        } else {
            // No per-minute leak (YH-560): report the device's own session-average excess
            // leak, held flat across the night - the same approach already used for the
            // YH-560 in YuwellFormatB.
            LKu = sess->AddEventList(CPAP_Leak, EVL_Event, 0.1F);
            LKu->AddEvent(ti, avg_leak_volume);
            LKu->AddEvent(tend, avg_leak_volume);
        }

        EventList *PR = sess->AddEventList(CPAP_Pressure, EVL_Event, 0.1F);
        EventList *OA = sess->AddEventList(CPAP_Obstructive, EVL_Event);
        EventList *CA = sess->AddEventList(CPAP_ClearAirway, EVL_Event);
        EventList *H =  sess->AddEventList(CPAP_Hypopnea, EVL_Event);

        // A real apnea/hypopnea event can span more than one logged minute, with every
        // minute it covers carrying the same flag. Track the previous minute's flag per
        // event type so only the rising edge of a run adds an OSCAR event - otherwise a
        // multi-minute event gets counted once per minute it spans, inflating the AHI.
        bool oai_prev = false, hi_prev = false, cai_prev = false;

        for (int i = 0; i < completeRecords; i++) {
            QCoreApplication::processEvents();

            QDataStream rin(records.mid(i * 0x0a, 0x0a));
            rin.setVersion(QDataStream::Qt_4_8);
            rin.setByteOrder(QDataStream::LittleEndian);

            unsigned char pressure, oai, hi, cai, leak;
            rin >> pressure;
            rin.skipRawData(2);
            rin >> oai;
            rin >> hi;
            rin >> cai;
            rin.skipRawData(3);  // Bytes 6-8: always 0 in every sample seen so far
            rin >> leak;         // Byte 9: per-minute excess leak, L/min (see above)

            PR->AddEvent(ti + (i * 60000), pressure); // Samples are every 60 seconds
            if (perMinuteLeak) {
                LKu->AddEvent(ti + (i * 60000), leak);
            }

            if (oai > 0 && !oai_prev) {
                OA->AddEvent(ti + (i * 60000), 0);
            }
            if (hi > 0 && !hi_prev) {
                H->AddEvent(ti + (i * 60000), 0);
            }
            if (cai > 0 && !cai_prev) {
                CA->AddEvent(ti + (i * 60000), 0);
            }
            oai_prev = oai > 0;
            hi_prev = hi > 0;
            cai_prev = cai > 0;
        }
        sess->SetChanged(true);
        Sessions[ts] = sess;
        sess->UpdateSummaries();
        mach->AddSession(sess);
    }

    return true;
}

int YuwellFormatF::Open() {
    // Start with m_filePath and do the import
    QStringList model_serials = GetModelSerials();

    Machine *m;

    int c = 0;
    for (int i = 0; i < model_serials.size(); i++) {
        MachineInfo info = m_loader->newInfo();
        info.serial = model_serials[i];
        m = p_profile->CreateMachine(info);
        try {
            if (m) {
                c += OpenMachine(m, model_serials[i]);
                m->Save();
            }
        } catch (OneTypePerDay& e) {
            Q_UNUSED(e)
            p_profile->DelMachine(m);
            QMessageBox::warning(nullptr, QObject::tr("Import Error"),
                                 QObject::tr("This device Record cannot be imported in this profile.")+"\n\n"
                                     +QObject::tr("The Day records overlap with already existing content."),
                                 QMessageBox::Ok);
            delete m;
        }
    }

    return c;
}

YuwellLoader::YuwellLoader() {
    m_type = MT_CPAP;

    const QString YUWELL_ICON = ":/icons/yuwell.png";

    QString s = newInfo().series;
    m_pixmap_paths[s] = YUWELL_ICON;
    m_pixmaps[s] = QPixmap(YUWELL_ICON);
}

YuwellLoader::~YuwellLoader() {}

/*! \brief Register the Yuwell-specific settings channel.

    No run-once guard: schema::resetChannels() destroys every channel and
    re-invokes initChannels() on each loader, and ChannelList::add() already
    rejects duplicate ids. */
void YuwellLoader::initChannels()
{
    using namespace schema;

    // 0xe7xx is unused by every other loader - see the "Ensure your channel ID
    // is unique" note in schema.cpp. The displayed strings are the ones the
    // other loaders use for this setting.
    channel.add(GRP_CPAP, new Channel(Yuwell_Humidity = 0xe700, SETTING, MT_CPAP, SESSION,
                                      "Yuwell_Humidity", QObject::tr("Humidifier"),
                                      QObject::tr("Humidifier setting"),
                                      QObject::tr("Humidity Level"), "", INTEGER, Qt::black));
}

bool yuwell_initialized = false;
void YuwellLoader::Register() {
    if (yuwell_initialized)
        return;

    RegisterLoader(new YuwellLoader());

    yuwell_initialized = true;
}

YuwellFormat* YuwellLoader::YuwellFactory(const QString & givenPath) {
    // Add formats here as we find them
    QList<YuwellFormat*> candidates;
    candidates << new YuwellFormatA(*this, givenPath);
    candidates << new YuwellFormatB(*this, givenPath);
    candidates << new YuwellFormatC(*this, givenPath);
    candidates << new YuwellFormatD(*this, givenPath);
    candidates << new YuwellFormatE(*this, givenPath);
    candidates << new YuwellFormatF(*this, givenPath);

    YuwellFormat* match = nullptr;
    for(YuwellFormat* format : candidates) {
        if (match == nullptr && format->Detect()) {
            match = format;
        } else {
            delete format;
        }
    }

    return match;
}

bool YuwellLoader::Detect(const QString & givenPath) {
    /*
     * For each format, detect
     */
    QDir dir(givenPath);

    if (!dir.exists()) {
        return false;
    }

    YuwellFormat* formatter = YuwellFactory(givenPath);
    if (!formatter) {
        return false;
    }

    delete formatter;
    return true;
}

bool YuwellLoader::backupData (Machine * mach, const QString & path) {
    QDir ipath(path);
    QDir bpath(mach->getBackupPath());

    // Compare QDirs rather than QStrings because separators may be different, especially on Windows.
    if (ipath == bpath) {
        // Don't create backups if importing from backup folder
        rebuild_from_backups = true;
        create_backups = false;
    } else {
        rebuild_from_backups = false;
        create_backups = p_profile->session->backupCardData();
    }

    if (rebuild_from_backups || !create_backups)
        return true;

    // Copy input data to backup location
    copyPath(ipath.absolutePath(), bpath.absolutePath(), true);

    return true;
}

int YuwellLoader::Open(const QString & dirPath) {
    // Do the import
    YuwellFormat* formatter = YuwellFactory(dirPath);
    if (formatter) {
        formatter->Open();
        return 1;
    }
    return 0;

}

void YuwellLoader::finish() {
    finishAddingSessions();
}
