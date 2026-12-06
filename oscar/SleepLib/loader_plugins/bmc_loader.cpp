#include <QCoreApplication>
#include <QString>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QDebug>
#include <QVector>
#include <QMap>
#include <QStringList>
#include <QMutexLocker>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <QMessageBox>
#include <QApplication>
#include <QElapsedTimer>
#include <memory>
#include "SleepLib/day.h"
#include "SleepLib/loader_plugins/bmcDataParsing.h"
#include "SleepLib/loader_plugins/bmc_archive.h"
#include "SleepLib/loader_plugins/bmc_loader.h"
#include "../../database/session_repository.h"
#include "mainwindow.h"

extern MainWindow *mainwin;


ChannelID BMC_MODE, BMC_RESLEX, BMC_HUMIDIFIER, BMC_SMARTA, BMC_SMARTC, BMC_SMARTB,
    BMC_AUTO_ON, BMC_AUTO_OFF, BMC_LEAK_ALERT, BMC_AIRTUBE_TYPE, BMC_MASKTYPE,
    BMC_HEATEDTUBE_LEVEL, BMC_RAMPTIME, BMC_RAMPTIME_AUTO,
    BMC_INITIALP, BMC_TREATP, BMC_MANUALP,
    BMC_MIN_APAP, BMC_MAX_APAP, BMC_SENSITIVITY,
    BMC_INITIAL_EPAP, BMC_EPAP, BMC_IPAP, BMC_ISENS, BMC_ESENS, BMC_RISE_TIME, BMC_TI_MIN, BMC_TI_MAX, BMC_BACKUP_RR,
    BMC_MIN_EPAP, BMC_MIN_IPAP, BMC_MAX_IPAP, BMC_SMART_EPAP, BMC_SMART_MIN_EPAP, BMC_SMART_MIN_IPAP, BMC_SMART_MAX_IPAP,
    BMC_PRES_RESPONSE;

ChannelID BMC_RESLEX_MODE, BMC_RESLEX_PATIENT;


const QDate baseDate(2010 , 1, 1);


void BmcKeepUserChoices(const Session *stored, Session *replacement)
{
    if (stored == nullptr || replacement == nullptr) {
        return;
    }
    // enabled(true) is the stored flag itself. Without the argument, Clinical Mode reports
    // every session as enabled, and a re-import in that mode would then lose the flag.
    replacement->setEnabled(stored->enabled(true));
}

BmcReplacementPlan BmcPlanNightReplacement(const QList<BmcSessionSpan> & incoming,
                                           const QList<BmcSessionSpan> & stored)
{
    BmcReplacementPlan plan;

    // How long the sessions that have waveform are, in each copy of the night.
    const auto waveformMs = [](const QList<BmcSessionSpan> & spans) {
        qint64 total = 0;
        for (const BmcSessionSpan & span : spans) {
            if (span.hasWaveform && span.endMs > span.startMs) {
                total += span.endMs - span.startMs;
            }
        }
        return total;
    };
    const qint64 incomingWaveformMs = waveformMs(incoming);

    if (incomingWaveformMs > 0) {
        // The card has waveform for this night. It replaces the stored night unless the
        // stored one clearly holds more (#472); then the stored night stays as it is,
        // whole, and nothing of the card's copy is imported.
        if (waveformMs(stored) > incomingWaveformMs + kBmcKeepStoredNightMarginMs) {
            for (const BmcSessionSpan & have : stored) {
                plan.keepStored.insert(have.id);
            }
            for (const BmcSessionSpan & in : incoming) {
                plan.skipIncoming.insert(in.id);
            }
        }
        return plan;
    }

    // The card has the night as events only (#419).
    for (const BmcSessionSpan & have : stored) {
        if (!have.hasWaveform) {
            continue;
        }
        plan.keepStored.insert(have.id);
        for (const BmcSessionSpan & in : incoming) {
            if (in.startMs <= have.endMs && have.startMs <= in.endMs) {
                plan.skipIncoming.insert(in.id);
            }
        }
    }
    return plan;
}


/*
  Import Task - This is the primary part of the loader: where sessions are added to OSCAR
    with machine settings, waveforms etc.
  Each day recorded by BMC may have multiple sessions. This method takes in a
  a day and creates a OSCAR session for each session in the recorded day.
*/
void BmcLoaderTask::run()
{
    try
    {
        BmcDateSession bmcDateSession = bmc->ReadDateSession(this->bmcLink->UsrSession.StartTimestamp.date());

        // The index lists this night, so it should hold at least one session with data. If
        // none could be read (most often a damaged or missing data file), say so: such
        // nights used to drop out of the import without a word.
        {
            bool anyUsable = false;
            for (const BmcSession* bmcSession : std::as_const(bmcDateSession.Sessions)) {
                if (bmcSession && !(bmcSession->Waveforms.isEmpty() &&
                                    bmcSession->RespiratoryEvents.isEmpty() &&
                                    bmcSession->PressureSnapshots.isEmpty())) {
                    anyUsable = true;
                    break;
                }
            }
            if (!anyUsable) {
                qWarning().noquote() << "BmcLoader: the night of"
                                     << this->bmcLink->UsrSession.StartTimestamp.date().toString(Qt::ISODate)
                                     << "is listed in the index but none of its data could be read; not imported";
            }
        }

        const auto computeSessionId = [this](BmcSession* bmcSession, int index) -> SessionID {
            const qint64 sessionStartSecs = bmcSession->StartTimestamp.toSecsSinceEpoch();
            if (sessionStartSecs > 0 &&
                sessionStartSecs <= static_cast<qint64>(std::numeric_limits<SessionID>::max())) {
                return static_cast<SessionID>(sessionStartSecs);
            }
            return (baseDate.daysTo(this->bmcLink->UsrSession.StartTimestamp.date()) * 64) + index;
        };

        // The night on the card must not replace a stored night that holds more of it: a
        // card that was formatted has the device's recent nights as events only (GitLab
        // #419), and a card whose ring has wrapped, or a copy cut short, has less waveform
        // than was imported before (GitLab #472). Work out which stored sessions stay and
        // which sessions on the card are left out.
        QList<BmcSessionSpan> incomingSpans;
        bool incomingHasWaveform = false;
        for (int j = 0; j < bmcDateSession.Sessions.length(); ++j) {
            BmcSession* bmcSession = bmcDateSession.Sessions.at(j);
            if (!bmcSession ||
                (bmcSession->Waveforms.isEmpty() &&
                 bmcSession->RespiratoryEvents.isEmpty() &&
                 bmcSession->PressureSnapshots.isEmpty())) {
                continue;
            }
            BmcSessionSpan span;
            span.id          = computeSessionId(bmcSession, j);
            span.startMs     = bmcSession->StartTimestamp.toMSecsSinceEpoch();
            span.endMs       = bmcSession->EndTimestamp.addSecs(-1).toMSecsSinceEpoch();
            span.hasWaveform = !bmcSession->Waveforms.isEmpty();
            incomingHasWaveform = incomingHasWaveform || span.hasWaveform;
            incomingSpans.append(span);
        }

        BmcReplacementPlan replacementPlan;
        if (!incomingSpans.isEmpty()) {
            qint64 nightStartMs = std::numeric_limits<qint64>::max();
            qint64 nightEndMs = std::numeric_limits<qint64>::min();
            for (const BmcSessionSpan & span : incomingSpans) {
                nightStartMs = std::min(nightStartMs, span.startMs);
                nightEndMs = std::max(nightEndMs, span.endMs);
            }

            QList<BmcSessionSpan> storedSpans;
            {
                QMutexLocker locker(&bmcLoader->sessionMutex);
                for (auto it = mach->sessionlist.constBegin(); it != mach->sessionlist.constEnd(); ++it) {
                    Session* stored = it.value();
                    if (!stored || stored->realFirst() <= 0 || stored->realLast() <= 0 ||
                        stored->realFirst() > nightEndMs || stored->realLast() < nightStartMs) {
                        continue;
                    }
                    BmcSessionSpan span;
                    span.id          = it.key();
                    span.startMs     = stored->realFirst();
                    span.endMs       = stored->realLast();
                    // The stored sample count of the flow channel: above zero means a
                    // waveform was imported (see BmcStoredNights()). No event data is loaded.
                    span.hasWaveform = stored->count(CPAP_FlowRate) > 0;
                    storedSpans.append(span);
                }
            }
            replacementPlan = BmcPlanNightReplacement(incomingSpans, storedSpans);
            if (!replacementPlan.keepStored.isEmpty()) {
                qDebug() << "BmcLoaderTask::run() -"
                         << this->bmcLink->UsrSession.StartTimestamp.date().toString(Qt::ISODate)
                         << (incomingHasWaveform ? "has less waveform on the card than is stored;"
                                                 : "is on the card as events only;")
                         << "kept" << replacementPlan.keepStored.size()
                         << "stored session(s), left out"
                         << replacementPlan.skipIncoming.size() << "session(s) from the card";
            }
        }

        qint64 importStartMs = std::numeric_limits<qint64>::max();
        qint64 importEndMs = std::numeric_limits<qint64>::min();
        QSet<SessionID> plannedSessionIds;
        for (int j = 0; j < bmcDateSession.Sessions.length(); ++j) {
            BmcSession* bmcSession = bmcDateSession.Sessions.at(j);
            if (!bmcSession) {
                continue;
            }
            if (bmcSession->Waveforms.isEmpty() &&
                bmcSession->RespiratoryEvents.isEmpty() &&
                bmcSession->PressureSnapshots.isEmpty()) {
                continue;
            }
            if (replacementPlan.skipIncoming.contains(computeSessionId(bmcSession, j))) {
                continue;
            }

            plannedSessionIds.insert(computeSessionId(bmcSession, j));
            importStartMs = std::min(importStartMs, bmcSession->StartTimestamp.toMSecsSinceEpoch());
            importEndMs = std::max(importEndMs, bmcSession->EndTimestamp.addSecs(-1).toMSecsSinceEpoch());
        }

        if (!plannedSessionIds.isEmpty() && importStartMs <= importEndMs) {
            QMutexLocker locker(&bmcLoader->sessionMutex);
            int removedOverlappingSessions = 0;
            int removedOverlappingDbSessions = 0;
            QSet<SessionID> removedSessionIds;

            if (mach->getDatabaseId() > 0) {
                SessionRepository sessionRepo;
                const QList<SessionData> existingDbSessions = sessionRepo.findByMachine(mach->getDatabaseId());
                for (const SessionData& dbSession : existingDbSessions) {
                    if (dbSession.id <= 0 || dbSession.startTime <= 0 || dbSession.endTime <= 0) {
                        continue;
                    }

                    const SessionID existingSessionId = static_cast<SessionID>(dbSession.sessionId);
                    const bool overlapsImportWindow = (dbSession.startTime <= importEndMs) && (importStartMs <= dbSession.endTime);
                    const bool isPlannedReplacement = plannedSessionIds.contains(existingSessionId);
                    if (!overlapsImportWindow || isPlannedReplacement) {
                        continue;
                    }
                    if (replacementPlan.keepStored.contains(existingSessionId)) {
                        continue;   // the stored night holds more than the card (#419, #472)
                    }

                    if (sessionRepo.remove(dbSession.id)) {
                        ++removedOverlappingDbSessions;
                    } else {
                        qWarning() << "BmcLoaderTask::run() - Failed to remove stale DB session row"
                                   << dbSession.id << "session_id" << dbSession.sessionId;
                    }

                    if (Session* existingSession = mach->SessionExists(existingSessionId)) {
                        if (mach->unlinkSession(existingSession)) {
                            ++removedOverlappingSessions;
                        }
                        removedSessionIds.insert(existingSessionId);
                    }
                }
            }

            const QDate cleanupStartDate = QDateTime::fromMSecsSinceEpoch(importStartMs).date().addDays(-1);
            const QDate cleanupEndDate = QDateTime::fromMSecsSinceEpoch(importEndMs).date().addDays(1);

            for (QDate day = cleanupStartDate; day <= cleanupEndDate; day = day.addDays(1)) {
                Day* oscarDay = p_profile->GetDay(day, MT_CPAP);
                if (!oscarDay || !oscarDay->hasMachine(mach)) {
                    continue;
                }

                const QList<Session*> existingSessions = oscarDay->getSessions(MT_CPAP, true);
                for (Session* existingSession : existingSessions) {
                    if (!existingSession || existingSession->machine() != mach) {
                        continue;
                    }
                    if (removedSessionIds.contains(existingSession->session())) {
                        continue;
                    }
                    if (replacementPlan.keepStored.contains(existingSession->session())) {
                        continue;   // the stored night holds more than the card (#419, #472)
                    }

                    const qint64 existingStartMs = existingSession->realFirst();
                    const qint64 existingEndMs = existingSession->realLast();
                    if (existingStartMs <= 0 || existingEndMs <= 0) {
                        continue;
                    }

                    const bool overlapsImportWindow = (existingStartMs <= importEndMs) && (importStartMs <= existingEndMs);
                    const bool isPlannedReplacement = plannedSessionIds.contains(existingSession->session());
                    if (overlapsImportWindow && !isPlannedReplacement) {
                        if (mach->unlinkSession(existingSession)) {
                            ++removedOverlappingSessions;
                            removedSessionIds.insert(existingSession->session());
                        }
                    }
                }
            }

            if (removedOverlappingSessions > 0 || removedOverlappingDbSessions > 0) {
                qDebug() << "BmcLoaderTask::run() - Removed overlapping stale sessions:"
                         << removedOverlappingSessions
                         << "db_rows"
                         << removedOverlappingDbSessions
                         << "range"
                         << QDateTime::fromMSecsSinceEpoch(importStartMs).toString(Qt::ISODate)
                         << "to"
                         << QDateTime::fromMSecsSinceEpoch(importEndMs).toString(Qt::ISODate);
            }
        }

        for (int j = 0; j < bmcDateSession.Sessions.length(); j++)
        {
            emit bmcLoader->setProgressValue(this->currentLinkIndex);
            emit bmcLoader->updateMessage(QString("Import day %1 of %2\n%3")
                                              .arg(this->currentLinkIndex+1)
                                              .arg(this->totalLinksToImport)
                                              .arg(this->bmcLink->UsrSession.StartTimestamp.date().toString("yyyy/MM/dd"))
                                          );
            QCoreApplication::processEvents();

            BmcSession* bmcSession = bmcDateSession.Sessions.at(j);
            if (!bmcSession) {
                continue;
            }
            SessionID sessionID = computeSessionId(bmcSession, j);

            if (bmcSession->Waveforms.isEmpty() &&
                bmcSession->RespiratoryEvents.isEmpty() &&
                bmcSession->PressureSnapshots.isEmpty())
                continue;

            // The stored night holds more than the card does (#419, #472).
            if (replacementPlan.skipIncoming.contains(sessionID))
                continue;

            //Import the session
            Session* session = new Session(mach, sessionID);

            bmcLoader->setSessionMachineSettings(&bmcDateSession, session);
            bmcLoader->setSessionRespiratoryEvents(bmcSession, session);
            bmcLoader->setSessionWaveforms(bmcSession, session);


            const qint64 sessionFirstMs = bmcLoader->findStableStartMs(bmcSession);
            const qint64 sessionLastMs  = bmcSession->EndTimestamp.addSecs(-1).toMSecsSinceEpoch();
            session->really_set_first(sessionFirstMs);
            session->really_set_last(sessionLastMs);

            // Populate a MaskOn slice so that session->hours() returns mask-on time
            // rather than total session length.  findStableEndMs() detects mask removal
            // via a sustained leak spike; if no mask-off is detected it returns the full
            // session end, making the slice cover the whole session (no change in hours).
            const qint64 maskOffMs = bmcLoader->findStableEndMs(bmcSession);
            session->m_slices.append(SessionSlice(sessionFirstMs, maskOffMs, MaskOn));

            session->SetChanged(true);
            session->setNoSettings(false);
            session->UpdateSummaries();

            // setSessionWaveforms() always creates Ti/Te lists, only so that the summary
            // pass above does not derive them from the flow waveform.  Where nothing filled
            // them (G3X: ExportTimingChannels() is false) drop them now that the summaries
            // are done: empty channels are not persisted, so keeping them would only show
            // "Plots Disabled" graphs until the profile is reloaded (GitLab #324).
            for (ChannelID code : {CPAP_Ti, CPAP_Te}) {
                const auto it = session->eventlist.constFind(code);
                if (it != session->eventlist.constEnd() &&
                    std::all_of(it->cbegin(), it->cend(),
                                [](const EventList* el) { return el->count() == 0; })) {
                    session->destroyEvent(code);
                }
            }

            QMutexLocker locker(&bmcLoader->sessionMutex);

            // We always re-import the final day since a session might still be in progress.
            // If this session id already exists for the day, remove it before adding replacement data.
            if (Session* existingSession = mach->SessionExists(sessionID)) {
                BmcKeepUserChoices(existingSession, session);   // keep it disabled if it was (#466)
                mach->unlinkSession(existingSession);
            }

            auto oscarDay = p_profile->GetDay(bmcSession->StartTimestamp.date(), MT_CPAP);
            if (oscarDay && oscarDay->hasMachine(mach))
            {
                auto oscarSessionToDelete = oscarDay->find(sessionID, MT_CPAP);
                if (oscarSessionToDelete)
                {
                    oscarDay->removeSession(oscarSessionToDelete);
                }
            }

            if (!session->Store(mach->getDataPath())) {
                qWarning() << "BmcLoaderTask::run() - Failed to store session" << sessionID;
            }
            if (!mach->AddSession(session)) {
                qWarning() << "BmcLoaderTask::run() - Failed to add session" << sessionID;
                delete session;
                continue;
            }

            bmcLoader->sessionsLoaded++;
        }
    }
    catch (std::bad_alloc& e)
    {
        qDebug() << "Bad memory allocation while loading a BMC session";
        QMessageBox::warning(nullptr, QObject::tr("Import Error - Out of Memory"),
                             QObject::tr("Additional memory could not be allocated during the import.")+"\n\n"+
                                 QObject::tr("Please try switching to 64-bit OSCAR or setting your preferences to ignore older sessions."),
                             QMessageBox::Ok);
        throw;
    }
    catch (...)
    {
        throw;
    }
}



/*
  Constructor. Tell OSCAR where to get icons for each machine series.
*/

BmcLoader::BmcLoader()
{
    const QString BMC_ICON = ":/icons/bmc.png";

    QString s = newInfo().series;
    m_pixmap_paths[s] = BMC_ICON;
    m_pixmaps[s] = QPixmap(BMC_ICON);
    m_type = MT_CPAP;
}

//Given a created session, we add the BMC machine settings to the OSCAR session
void BmcLoader::setSessionMachineSettings(BmcDateSession* bmcSession, Session* oscarSession)
{
    BmcMachineSettings machineSettings = bmcSession->MacineSettings;

    oscarSession->settings[BMC_MODE] = (int)machineSettings.Mode;

    if (machineSettings.Mode == BmcMode::CPAP)
    {
        oscarSession->settings[CPAP_Mode] = (int)CPAPMode::MODE_CPAP;
        oscarSession->settings[CPAP_Pressure] = machineSettings.CPAP_TreatP;

        oscarSession->settings[BMC_SMARTC] = machineSettings.CPAP_SmartC;
        oscarSession->settings[BMC_INITIALP] = machineSettings.CPAP_InitialP;
        oscarSession->settings[BMC_TREATP] = machineSettings.CPAP_TreatP;
        oscarSession->settings[BMC_MANUALP] = machineSettings.CPAP_ManualP;

    }

    if (machineSettings.Mode == BmcMode::AutoCPAP)
    {
        oscarSession->settings[CPAP_Mode] = (int)CPAPMode::MODE_APAP;
        oscarSession->settings[CPAP_PressureMin] = machineSettings.APAP_MinAPAP;
        oscarSession->settings[CPAP_PressureMax] = machineSettings.APAP_MaxAPAP;

        oscarSession->settings[BMC_SMARTA] = machineSettings.APAP_SmartA ? 1 : 0;
        oscarSession->settings[BMC_INITIALP] = machineSettings.APAP_IntialP;
        oscarSession->settings[BMC_MIN_APAP] = machineSettings.APAP_MinAPAP;
        oscarSession->settings[BMC_MAX_APAP] = machineSettings.APAP_MaxAPAP;
        oscarSession->settings[BMC_SENSITIVITY] = machineSettings.APAP_Sensitivity;
        if (machineSettings.PresResponse > 0)
            oscarSession->settings[BMC_PRES_RESPONSE] = machineSettings.PresResponse;

    }

    if (machineSettings.Mode == BmcMode::S)
    {
        oscarSession->settings[CPAP_Mode] = (int)CPAPMode::MODE_BILEVEL_FIXED;
        oscarSession->settings[CPAP_EPAP] = machineSettings.S_EPAP;
        oscarSession->settings[CPAP_IPAP] = machineSettings.S_IPAP;
        oscarSession->settings[CPAP_PS] = 0;

        oscarSession->settings[BMC_INITIAL_EPAP] = machineSettings.S_InitialEPAP;
        oscarSession->settings[BMC_EPAP] = machineSettings.S_EPAP;
        oscarSession->settings[BMC_IPAP] = machineSettings.S_IPAP;
        // -1 means the parser recovered no value; 0 is a real setting (Auto / minimum rise).
        if (machineSettings.S_ISENS >= 0)
            oscarSession->settings[BMC_ISENS] = machineSettings.S_ISENS;
        if (machineSettings.S_ESENS >= 0)
            oscarSession->settings[BMC_ESENS] = machineSettings.S_ESENS;
        if (machineSettings.S_RiseTime >= 0.0f)
            oscarSession->settings[BMC_RISE_TIME] = machineSettings.S_RiseTime;
        oscarSession->settings[BMC_TI_MIN] = machineSettings.S_TiMin;
        oscarSession->settings[BMC_TI_MAX] = machineSettings.S_TiMax;
        oscarSession->settings[BMC_BACKUP_RR] = machineSettings.S_BackupRR ? 1 : 0;
    }

    if (machineSettings.Mode == BmcMode::AutoS)
    {
        oscarSession->settings[CPAP_Mode] = (int)CPAPMode::MODE_BILEVEL_AUTO_FIXED_PS;
        oscarSession->settings[CPAP_EPAPLo] = machineSettings.AutoS_MinEPAP;
        oscarSession->settings[CPAP_IPAPHi] = machineSettings.AutoS_MaxIPAP;
        // AutoS is a *fixed* pressure-support mode, so report the configured PS rather
        // than a hard-coded zero.  Parsers that cannot recover PS leave it at 0, which
        // preserves the previous behaviour for them.
        oscarSession->settings[CPAP_PS] = machineSettings.AutoS_PS;

        oscarSession->settings[BMC_SMARTB] = machineSettings.AutoS_SmartB ? 1 : 0;
        oscarSession->settings[BMC_INITIAL_EPAP] = machineSettings.AutoS_InitialEPAP;
        // BMC_MIN_EPAP and BMC_MAX_IPAP are deliberately NOT written here: they carry the
        // same values as CPAP_EPAPLo / CPAP_IPAPHi above *and* the same labels ("Min EPAP",
        // "Max IPAP"), so writing both listed each setting twice in Daily's Device Settings.
        // BMC_MIN_IPAP has no standard-channel equivalent in use here, so it stays.
        oscarSession->settings[BMC_MIN_IPAP] = machineSettings.AutoS_MinIPAP;
        // Publish these only when a value was actually recovered.  -1 is the "not known"
        // sentinel; 0 is a real value (Auto sensitivity, minimum rise time), so the test is
        // >= 0 rather than > 0.
        if (machineSettings.AutoS_ISENS >= 0)
            oscarSession->settings[BMC_ISENS] = machineSettings.AutoS_ISENS;
        if (machineSettings.AutoS_ESENS >= 0)
            oscarSession->settings[BMC_ESENS] = machineSettings.AutoS_ESENS;
        if (machineSettings.AutoS_RiseTime >= 0.0f)
            oscarSession->settings[BMC_RISE_TIME] = machineSettings.AutoS_RiseTime;
        if (machineSettings.PresResponse > 0)
            oscarSession->settings[BMC_PRES_RESPONSE] = machineSettings.PresResponse;
    }

    //Comfort settings common to all machines
    if (machineSettings.RampTimeMinutes == 0xff)
        oscarSession->settings[BMC_RAMPTIME_AUTO] = 0;
    else
        oscarSession->settings[BMC_RAMPTIME] = machineSettings.RampTimeMinutes;

    oscarSession->settings[BMC_RESLEX] = machineSettings.Reslex;
    // Reslex Availability has a source only on legacy BMC (IDX byte 0x151 bit 7).
    // The G3X/E5 parser never sets it, so publishing it unconditionally reported the
    // struct default ("Clinician") as though the card had said so.  See GitLab #274.
    if (ExportReslexDetails())
        oscarSession->settings[BMC_RESLEX_PATIENT] = machineSettings.ReslexPatient ? 1 : 0;
    oscarSession->settings[BMC_AUTO_ON] = machineSettings.AutoOn;
    oscarSession->settings[BMC_AUTO_OFF] = machineSettings.AutoOff;
    oscarSession->settings[BMC_HUMIDIFIER] = machineSettings.HumidifierLevel;
    oscarSession->settings[BMC_MASKTYPE] = (int)machineSettings.MaskType;
    oscarSession->settings[BMC_LEAK_ALERT] = machineSettings.LeakAlert;

    // Air tube type is only published when the parser actually read one.  No offset for it
    // is known in the G3X TS block, and the field's default is itself a valid option
    // ("Normal 19mm") — publishing it regardless showed a guess as though it were a reading
    // (a device set to 15mm was reported as the standard hose).
    if (machineSettings.AirTubeTypeKnown) {
        oscarSession->settings[BMC_AIRTUBE_TYPE] = (int)machineSettings.AirTubeType;

        if (machineSettings.AirTubeType == BmcAirTubeType::Heated15mm || machineSettings.AirTubeType == BmcAirTubeType::Heated19mm){
            oscarSession->settings[BMC_HEATEDTUBE_LEVEL] = machineSettings.HeatedTubeLevel;
        }
    }

    // Reslex Mode is a constant, not a reading: legacy BMC Reslex only operates full
    // time, which is the channel's single registered option.  Suppressed on families
    // that have no Reslex Mode concept at all.  See GitLab #274.
    if (ExportReslexDetails())
        oscarSession->settings[BMC_RESLEX_MODE] = 0;

}

//Given a created session, we add the BMC respiratory events to the OSCAR session
void BmcLoader::setSessionRespiratoryEvents(BmcSession* bmcSession, Session* oscarSession)
{
    EventList* oscarOsaList  = oscarSession->AddEventList(CPAP_Obstructive, EVL_Event);
    EventList* oscarCsaList  = oscarSession->AddEventList(CPAP_ClearAirway, EVL_Event);
    EventList* oscarHypList  = oscarSession->AddEventList(CPAP_Hypopnea,    EVL_Event);
    // Only the G3X parser produces OH/CH; legacy BMC cards report a single
    // undifferentiated hypopnea. The lists are created on the first such event: an
    // empty list would be stored as a zero-count session_channels row and make the
    // device look able to score them (GitLab #261).
    EventList* oscarOhList   = nullptr;
    EventList* oscarChList   = nullptr;
    EventList* oscarUaList   = oscarSession->AddEventList(CPAP_Apnea,       EVL_Event);
    EventList* oscarPbList   = ExportPeriodicBreathing()
                               ? oscarSession->AddEventList(CPAP_PB, EVL_Event)
                               : nullptr;
    EventList* oscarReraList = oscarSession->AddEventList(CPAP_RERA,        EVL_Event);
    // Only the G3X parser produces snores (EVT type 0x0B, GitLab #398); created on the
    // first one for the same reason as OH/CH above.
    EventList* oscarSnoreList = nullptr;

    for (auto & bmcEvent : bmcSession->RespiratoryEvents)
    {
        switch (bmcEvent.EventType)
        {
        case BmcRespiratoryEventType::OSA:  oscarOsaList->AddEvent(bmcEvent.EndTime.toMSecsSinceEpoch(),   bmcEvent.DurationSeconds); break;
        case BmcRespiratoryEventType::CSA:  oscarCsaList->AddEvent(bmcEvent.EndTime.toMSecsSinceEpoch(),   bmcEvent.DurationSeconds); break;
        case BmcRespiratoryEventType::HYP:  oscarHypList->AddEvent(bmcEvent.EndTime.toMSecsSinceEpoch(),   bmcEvent.DurationSeconds); break;
        case BmcRespiratoryEventType::OH:
            if (!oscarOhList) oscarOhList = oscarSession->AddEventList(CPAP_ObstructiveHypopnea, EVL_Event);
            oscarOhList->AddEvent(bmcEvent.EndTime.toMSecsSinceEpoch(), bmcEvent.DurationSeconds); break;
        case BmcRespiratoryEventType::CH:
            if (!oscarChList) oscarChList = oscarSession->AddEventList(CPAP_CentralHypopnea, EVL_Event);
            oscarChList->AddEvent(bmcEvent.EndTime.toMSecsSinceEpoch(), bmcEvent.DurationSeconds); break;
        case BmcRespiratoryEventType::UA:   oscarUaList->AddEvent(bmcEvent.EndTime.toMSecsSinceEpoch(),    bmcEvent.DurationSeconds); break;
        case BmcRespiratoryEventType::PB:   if (oscarPbList) oscarPbList->AddEvent(bmcEvent.EndTime.toMSecsSinceEpoch(),   bmcEvent.DurationSeconds); break;
        case BmcRespiratoryEventType::RERA: oscarReraList->AddEvent(bmcEvent.EndTime.toMSecsSinceEpoch(),  bmcEvent.DurationSeconds); break;
        case BmcRespiratoryEventType::Snore:
            // A point flag at the record time; the device reports no usable duration.
            if (!oscarSnoreList) oscarSnoreList = oscarSession->AddEventList(CPAP_VSnore, EVL_Event);
            oscarSnoreList->AddEvent(bmcEvent.StartTime.toMSecsSinceEpoch(), 0); break;
        default: qDebug() << "Unknown BMC respiratory event type not added to OSCAR";
        }
    }

    if (!bmcSession->FlowLimitEvents.isEmpty()) {
        // EVL_Event preserves actual timestamps (avoids waveform compression).
        // Each event spans the device-reported breath duration (DurationMs, typically
        // 1.4–2.4 s for Kavolodin; same value2 convention as respiratory events).
        // The EVT timestamp marks the end of expiration / start of the next inspiration
        // (the trough in the flow waveform).  FL occurs during the subsequent inhalation,
        // so the bar runs forward from ts to ts+dur, covering the inspiratory peak.
        // A zero 100 ms before ts isolates the bar from the previous event.
        // setPhysMin/Max anchors the y-axis at 0–3 so mild (grade 1) bars are visible.
        EventList* oscarFlgList = oscarSession->AddEventList(CPAP_FLG, EVL_Event, 1.0, 0.0, 0.0, 0.0, 1000);
        for (const BmcFlowLimitEvent& flEvt : bmcSession->FlowLimitEvents) {
            const qint64 ts  = flEvt.Timestamp.toMSecsSinceEpoch();
            const qint64 dur = qMax(200LL, static_cast<qint64>(flEvt.DurationMs));
            oscarFlgList->AddEvent(ts - 100,       0);
            oscarFlgList->AddEvent(ts,             flEvt.Grade);
            oscarFlgList->AddEvent(ts + dur,       flEvt.Grade);
            oscarFlgList->AddEvent(ts + dur + 100, 0);
        }
        oscarSession->setPhysMin(CPAP_FLG, 0.0);
        oscarSession->setPhysMax(CPAP_FLG, 3.0);
    }
}

//Given a created session, we add the BMC waveforms for the session to the OSCAR session
void BmcLoader::setSessionWaveforms(BmcSession* bmcSession, Session* oscarSession)
{
    // ---- No-waveform path: pressure readings only ----
    // G3X fills PressureSnapshots from EVT 0x42; legacy BMC from the USR pressure trend
    // (GitLab #445).
    if (bmcSession->Waveforms.isEmpty() && !bmcSession->PressureSnapshots.isEmpty()) {
        // Snapshots are hundredths of cmH2O whatever the model family.
        const double pressureGain = kBmcSnapshotPressureGain;
        // Lists are made on the first reading: an empty one would be stored as a
        // zero-count channel (a legacy bilevel night has EPAP only).
        EventList* wPressure = nullptr;
        EventList* wIPAP = nullptr;
        EventList* wEPAP = nullptr;

        for (const BmcPressureSnapshot& snap : bmcSession->PressureSnapshots) {
            const qint64 ts = snap.Timestamp.toMSecsSinceEpoch();
            if (snap.IpapHundredths > 0) {
                if (!wPressure) {
                    wPressure = oscarSession->AddEventList(CPAP_Pressure, EVL_Event, pressureGain, 0.0, 0.0, 0.0, 1000);
                    wIPAP     = oscarSession->AddEventList(CPAP_IPAP,     EVL_Event, pressureGain, 0.0, 0.0, 0.0, 1000);
                }
                wPressure->AddEvent(ts, static_cast<qint16>(snap.IpapHundredths));
                wIPAP->AddEvent(ts,     static_cast<qint16>(snap.IpapHundredths));
            }
            if (snap.EpapHundredths > 0) {
                if (!wEPAP)
                    wEPAP = oscarSession->AddEventList(CPAP_EPAP, EVL_Event, pressureGain, 0.0, 0.0, 0.0, 1000);
                wEPAP->AddEvent(ts, static_cast<qint16>(snap.EpapHundredths));
            }
        }
        return; // No flow, no mask pressure, no other channels without a waveform.
    }
    // ---- Normal waveform path continues below ----

    const double waveformSampleIntervalMs = WaveformSampleIntervalMs();
    const int waveformSamplesPerPacket = WaveformSamplesPerPacket();
    const qint64 waveformPacketDurationMs = WaveformPacketDurationMs();

    const double pressureGain = PressureChannelGain();
    auto wPressure = oscarSession->AddEventList(CPAP_Pressure, EVL_Event, pressureGain, 0.0, 0.0, 0.0, 1000);
    auto wIPAP = oscarSession->AddEventList(CPAP_IPAP, EVL_Event, pressureGain, 0.0, 0.0, 0.0, 1000);
    auto wEPAP = oscarSession->AddEventList(CPAP_EPAP, EVL_Event, pressureGain, 0.0, 0.0, 0.0, 1000);

    // G2S stores the pressure wave as a raw sensor reading, not tenths of cmH2O.  Its
    // samples are converted one by one in the packet loop below, to hundredths of cmH2O,
    // so the event lists take that gain instead of the model family's (GitLab #393).
    const Machine* machine = oscarSession->machine();
    const bool g2sPressureWave = machine && UsesG2sPressureWave(machine->model());
    const double pressureWaveGain = g2sPressureWave ? kBmcG2sPressureWaveGain : PressureWaveformGain();

    auto wFlow = oscarSession->AddEventList(CPAP_FlowRate, EVL_Waveform, FlowWaveformGain(), 0.0, 0.0, 0.0, waveformSampleIntervalMs);
    EventList* wPressureWave = nullptr;
    EventList* wFlowAbnormality = nullptr;
    if (ExportPressureWaveform()) {
        wPressureWave = oscarSession->AddEventList(BMC_PressureWave,
                                                   EVL_Waveform,
                                                   pressureWaveGain,
                                                   0.0, 0.0, 0.0,
                                                   waveformSampleIntervalMs);
    }
    if (ExportFlowAbnormalityWaveform()) {
        wFlowAbnormality = oscarSession->AddEventList(BMC_FlowAbnormality,
                                                      EVL_Waveform,
                                                      FlowAbnormalityWaveformGain(),
                                                      0.0, 0.0, 0.0,
                                                      waveformSampleIntervalMs);
    }
    // Mask pressure waveform. Both legacy BMC and G3X source from Raw.PressureWave.
    // Legacy BMC: PressureWave[25] at packet offset 0x08 (gain 0.1 → cmH2O; G2S converted, see above).
    // G3X: waveform offset 0x380, 50 samples/packet (confirmed correct; 0x24A was tried but noisy).
    auto wMaskPressure = oscarSession->AddEventList(CPAP_MaskPressure, EVL_Waveform, pressureWaveGain, 0.0, 0.0, 0.0, waveformSampleIntervalMs);

    // A leak reading of zero is a *valid measurement* — it means the mask is sealing
    // perfectly — so zero samples must be stored like any other.  Dropping them per-sample
    // (as this code previously did with a "Raw.Leak > 0" test) censors the channel: on the
    // E5 B25A Plus reference card 66.9% of samples read zero, so every leak statistic was
    // computed over only the worst third of the night.  That inflated median leak to
    // 3.7 L/min against PAP-Link's 0.0, and 95th percentile to 12.5 against 3.0.
    //
    // What that test was really guarding against is firmware that never populates the leak
    // field at all, where an all-zero channel would falsely advertise a perfect seal.  Test
    // that once per session instead, so a genuinely dead field still yields no channel.
    const bool hasLeakData = std::any_of(
        bmcSession->Waveforms.cbegin(), bmcSession->Waveforms.cend(),
        [](const BmcWaveformPacket& packet) { return packet.Raw.Leak > 0; });
    EventList* wLeak = (ExportLeakRate() && hasLeakData)
                           ? oscarSession->AddEventList(CPAP_Leak, EVL_Event, 0.1, 0.0, 0.0, 0.0, 1000)
                           : nullptr;
    auto wTidalVolume = oscarSession->AddEventList(CPAP_TidalVolume, EVL_Event, 1.0, 0.0, 0.0, 0.0, 1000);
    auto wMinuteVentilation = oscarSession->AddEventList(CPAP_MinuteVent, EVL_Event, 0.1, 0.0, 0.0, 0.0, 1000);
    auto wRespiratoryRate = oscarSession->AddEventList(CPAP_RespRate, EVL_Event, 1.0, 0.0, 0.0, 0.0, 1000);
    EventList* wIEValue = ExportTimingChannels() ? oscarSession->AddEventList(CPAP_IE,       EVL_Event, 0.001, 0.0, 0.0, 0.0, 1000) : nullptr;
    EventList* wIERatio = ExportTimingChannels() ? oscarSession->AddEventList(BMC_IE_Ratio,  EVL_Event, 0.1,   0.0, 0.0, 0.0, 1000) : nullptr;
    EventList* wSpO2 = nullptr;
    EventList* wPulse = nullptr;
    EventStoreType lastSpO2 = 0;
    EventStoreType lastPulse = 0;
    // Always create Ti/Te event lists so calcs.cpp doesn't attempt to derive them
    // from the flow waveform (which fails for BMC due to the non-zero baseline).
    // Events are only populated when ExportTimingChannels() confirms the source
    // data is valid; otherwise the lists remain empty and display nothing.
    EventList* wInspTime = oscarSession->AddEventList(CPAP_Ti, EVL_Event, 0.001, 0.0, 0.0, 0.0, 1000);
    EventList* wExpTime  = oscarSession->AddEventList(CPAP_Te, EVL_Event, 0.001, 0.0, 0.0, 0.0, 1000);

    qint16 rawIpapMin = std::numeric_limits<qint16>::max();
    qint16 rawIpapMax = std::numeric_limits<qint16>::min();
    qint16 rawEpapMin = std::numeric_limits<qint16>::max();
    qint16 rawEpapMax = std::numeric_limits<qint16>::min();
    quint16 rawLeakMin = std::numeric_limits<quint16>::max();
    quint16 rawLeakMax = std::numeric_limits<quint16>::min();
    qint16 rawTvMin = std::numeric_limits<qint16>::max();
    qint16 rawTvMax = std::numeric_limits<qint16>::min();
    qint16 rawMvMin = std::numeric_limits<qint16>::max();
    qint16 rawMvMax = std::numeric_limits<qint16>::min();
    quint16 rawRrMin = std::numeric_limits<quint16>::max();
    quint16 rawRrMax = std::numeric_limits<quint16>::min();
    int pressureEventCount = 0;

    for (auto & bmcWaveform : bmcSession->Waveforms)
    {
        qint64 timestamp = bmcWaveform.Timestamp.toMSecsSinceEpoch();

        wFlow->AddWaveform(timestamp, bmcWaveform.Raw.Flow, waveformSamplesPerPacket, waveformPacketDurationMs);

        qint16 g2sPressureWaveSamples[kBmcExtendedWaveformSamples];
        qint16* pressureWaveSamples = bmcWaveform.Raw.PressureWave;
        if (g2sPressureWave) {
            const int sampleCount = std::min(waveformSamplesPerPacket, kBmcExtendedWaveformSamples);
            for (int i = 0; i < sampleCount; ++i) {
                g2sPressureWaveSamples[i] = BmcG2sPressureWaveToHundredths(bmcWaveform.Raw.PressureWave[i]);
            }
            pressureWaveSamples = g2sPressureWaveSamples;
        }
        if (wPressureWave) {
            wPressureWave->AddWaveform(timestamp, pressureWaveSamples, waveformSamplesPerPacket, waveformPacketDurationMs);
        }
        wMaskPressure->AddWaveform(timestamp, pressureWaveSamples, waveformSamplesPerPacket, waveformPacketDurationMs);
        if (wFlowAbnormality) {
            wFlowAbnormality->AddWaveform(timestamp, bmcWaveform.Raw.FlowAbnormality, waveformSamplesPerPacket, waveformPacketDurationMs);
        }

        if (bmcWaveform.Raw.IPAP > 0) {
            wPressure->AddEvent(timestamp, bmcWaveform.Raw.IPAP);
            wIPAP->AddEvent(timestamp, bmcWaveform.Raw.IPAP);
        }
        if (bmcWaveform.Raw.EPAP > 0)
            wEPAP->AddEvent(timestamp, bmcWaveform.Raw.EPAP);
        rawIpapMin = std::min<qint16>(rawIpapMin, bmcWaveform.Raw.IPAP);
        rawIpapMax = std::max<qint16>(rawIpapMax, bmcWaveform.Raw.IPAP);
        rawEpapMin = std::min<qint16>(rawEpapMin, bmcWaveform.Raw.EPAP);
        rawEpapMax = std::max<qint16>(rawEpapMax, bmcWaveform.Raw.EPAP);
        rawLeakMin = std::min<quint16>(rawLeakMin, bmcWaveform.Raw.Leak);
        rawLeakMax = std::max<quint16>(rawLeakMax, bmcWaveform.Raw.Leak);
        rawTvMin = std::min<qint16>(rawTvMin, bmcWaveform.Raw.TidalVolume);
        rawTvMax = std::max<qint16>(rawTvMax, bmcWaveform.Raw.TidalVolume);
        rawMvMin = std::min<qint16>(rawMvMin, bmcWaveform.Raw.MinuteVentilation);
        rawMvMax = std::max<qint16>(rawMvMax, bmcWaveform.Raw.MinuteVentilation);
        rawRrMin = std::min<quint16>(rawRrMin, bmcWaveform.Raw.RespiratoryRate);
        rawRrMax = std::max<quint16>(rawRrMax, bmcWaveform.Raw.RespiratoryRate);
        ++pressureEventCount;
        if (wLeak)
            wLeak->AddEvent(timestamp, bmcWaveform.Raw.Leak);
        if (bmcWaveform.Raw.TidalVolume > 0)
            wTidalVolume->AddEvent(timestamp, bmcWaveform.Raw.TidalVolume);
        if (bmcWaveform.Raw.MinuteVentilation > 0)
            wMinuteVentilation->AddEvent(timestamp, bmcWaveform.Raw.MinuteVentilation);
        AddOximeterReading(oscarSession, wSpO2, lastSpO2, OXI_SPO2, timestamp,
                           bmcWaveform.Raw.SpO2Pct, 1, 100);
        AddOximeterReading(oscarSession, wPulse, lastPulse, OXI_Pulse, timestamp,
                           bmcWaveform.Raw.PulseRate, 25, 250);
        if (bmcWaveform.Raw.RespiratoryRate > 0)
            wRespiratoryRate->AddEvent(timestamp, bmcWaveform.Raw.RespiratoryRate);
        if (wIEValue || wIERatio) {
            const int ieMapped = bmcWaveform.Raw.IERatioMapped;
            const bool ieMappedPermille = (ieMapped > 100);
            if (wIEValue) {
                if (ieMapped > 0) {
                    const double ieNumerator = ieMappedPermille ? 1000.0 : 100.0;
                    const qint16 ieValue = static_cast<qint16>(
                        1000.0 * (ieNumerator - ieMapped) / ieMapped);
                    wIEValue->AddEvent(timestamp, ieValue);
                } else {
                    wIEValue->AddEvent(timestamp, 0);
                }
            }
            if (wIERatio) {
                const qint16 ieRatioDisplayValue = static_cast<qint16>(
                    ieMappedPermille ? qRound(static_cast<double>(ieMapped) / 10.0) : ieMapped);
                wIERatio->AddEvent(timestamp, ieRatioDisplayValue);
            }
        }

        /* Compute Ti/Te from I:E ratio and respiratory rate so OSCAR doesn't
         * need to estimate them from flow waveform peaks.  Only populated when
         * ExportTimingChannels() is true and the source data is confirmed valid. */
        if (ExportTimingChannels() && bmcWaveform.RespiratoryRate > 0) {
            double respTime = 60.0 / bmcWaveform.RespiratoryRate;
            double inspTime = respTime * (bmcWaveform.Raw.IERatioMapped / 100.0);
            double expTime  = respTime * ((100 - bmcWaveform.Raw.IERatioMapped) / 100.0);
            qint16 inspMs = static_cast<qint16>(inspTime * 1000);
            qint16 expMs  = static_cast<qint16>(expTime * 1000);
            if (wInspTime && inspMs > 0)
                wInspTime->AddEvent(timestamp, inspMs);
            if (wExpTime && expMs > 0)
                wExpTime->AddEvent(timestamp, expMs);
        }

    }

#ifdef BMCDEBUG
    if (pressureEventCount > 0) {
        qDebug() << "BmcLoader::setSessionWaveforms pressure export"
                 << "events" << pressureEventCount
                 << "raw_ipap_min" << rawIpapMin
                 << "raw_ipap_max" << rawIpapMax
                 << "raw_epap_min" << rawEpapMin
                 << "raw_epap_max" << rawEpapMax
                 << "raw_leak_min_tenths" << rawLeakMin
                 << "raw_leak_max_tenths" << rawLeakMax
                 << "raw_tv_min_ml" << rawTvMin
                 << "raw_tv_max_ml" << rawTvMax
                 << "raw_mv_min_tenths" << rawMvMin
                 << "raw_mv_max_tenths" << rawMvMax
                 << "raw_rr_min_bpm" << rawRrMin
                 << "raw_rr_max_bpm" << rawRrMax;
    }
#endif // BMCDEBUG
}



//****************************************************************************************
//* All below are implementations of virtual methods of MachineLoader and derived CpapLoader
//****************************************************************************************


/*
  Base Class Implementation. Checks if a path contains data that this loader can import
*/
bool BmcLoader::Detect(const QString & givenpath)
{
    QDir dir(givenpath);

    if (!dir.exists()) {
        return false;
    }

    return BmcData::DirectoryHasBmcData(givenpath);
}

/*
  Base Class Implementation. While importing data, the machine's info and icon is displayed
*/
MachineInfo BmcLoader::PeekInfo(const QString & path)
{
    if (!Detect(path)) {
        return MachineInfo();
    }

    auto parser = std::make_unique<BmcData>(path);
    auto bmcMachineInfo = parser->ReadMachineInfo();

    MachineInfo info = newInfo();
    info.type = MachineType::MT_CPAP;
    info.brand = "BMC";
    info.model = bmcMachineInfo.Model;
    info.modelnumber = bmcMachineInfo.Model;
    info.series = "BMC";
    info.serial = bmcMachineInfo.SerialNumber;
    info.version = bmc_version;

    return info;
}

/*
  Base Class Implementation. Create all the settings that will be displayed to the user in "Device Settings"
*/
// NOTE: deliberately no run-once guard here.  schema::resetChannels() destroys every
// registered channel via done() and then re-invokes initChannels() on each loader to
// rebuild them; that happens whenever a profile is created and when the user clicks
// "reset channel defaults".  A static "already initialised" flag made this function a
// no-op on that second call, so the BMC channels were deleted and never recreated: for
// the rest of the session schema::channel had no entry for 0xe930-0xe951, every BMC
// setting resolved to a null channel with an empty label, and Daily's Device Settings —
// which keys its list on the channel label — collapsed all of them onto a single blank
// row.  The profile then persisted the truncated channel list.  No other loader guards
// initChannels(), and ChannelList::add() already rejects duplicate ids.
void BmcLoader::initChannels()
{
    using namespace schema;

    const int BMC_CHANNEL_IDX = 0xe930;

    //Mode
    //---------------------------------------------------------------------------
    Channel * chan = new Channel(BMC_MODE = BMC_CHANNEL_IDX + 0, SETTING, MT_CPAP, SESSION,
                                "BMC_Mode", QObject::tr("BMC Mode"), QObject::tr("BMC Mode"), QObject::tr("BMC Mode"), "", LOOKUP, Qt::green);
    channel.add(GRP_CPAP, chan);
    chan->addOption(0, QObject::tr("CPAP"));
    chan->addOption(1, QObject::tr("AutoCPAP"));
    chan->addOption(2, QObject::tr("S"));
    chan->addOption(3, QObject::tr("S/T"));
    chan->addOption(4, QObject::tr("T"));
    chan->addOption(5, QObject::tr("Titration"));
    chan->addOption(6, QObject::tr("AutoS"));
    chan->addOption(7, QObject::tr("Unknown"));


    channel.add(GRP_CPAP, chan = new Channel(BMC_RESLEX = BMC_CHANNEL_IDX + 1, SETTING, MT_CPAP,   SESSION,
                                             "Reslex", QObject::tr("Reslex"), QObject::tr("BMC Reslex is an exhalation pressure relief feature"), QObject::tr("Reslex"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, QObject::tr("1"));
    chan->addOption(2, QObject::tr("2"));
    chan->addOption(3, QObject::tr("3"));
    chan->addOption(4, QObject::tr("Patient"));


    channel.add(GRP_CPAP, chan = new Channel(BMC_RESLEX_MODE = BMC_CHANNEL_IDX + 2, SETTING, MT_CPAP,   SESSION,
                                             "ReslexMode", QObject::tr("Reslex Mode"), QObject::tr("Reslex Mode"), QObject::tr("Reslex Mode"), "", LOOKUP, Qt::green));
    chan->addOption(0, QObject::tr("Full Time"));

    channel.add(GRP_CPAP, chan = new Channel(BMC_HUMIDIFIER = BMC_CHANNEL_IDX + 3, SETTING, MT_CPAP,   SESSION,
                                             // Displayed label standardised across loaders — see GitLab #263.
                                             "Humidifier", QObject::tr("Humidifier"), QObject::tr("Humidifier"), QObject::tr("Humidity Level"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, QObject::tr("1"));
    chan->addOption(2, QObject::tr("2"));
    chan->addOption(3, QObject::tr("3"));
    chan->addOption(4, QObject::tr("4"));
    chan->addOption(5, QObject::tr("5"));
    chan->addOption(6, STR_TR_Auto);

    channel.add(GRP_CPAP, chan = new Channel(BMC_SMARTA = BMC_CHANNEL_IDX + 4, SETTING, MT_CPAP,   SESSION,
                                             "SmartA", QObject::tr("SmartA"), QObject::tr("SmartA"), QObject::tr("SmartA"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, STR_TR_On);

    channel.add(GRP_CPAP, chan = new Channel(BMC_SMARTB = BMC_CHANNEL_IDX + 5, SETTING, MT_CPAP,   SESSION,
                                             "SmartB", QObject::tr("SmartB"), QObject::tr("SmartB"), QObject::tr("SmartB"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, STR_TR_On);

    channel.add(GRP_CPAP, chan = new Channel(BMC_SMARTC = BMC_CHANNEL_IDX + 6, SETTING, MT_CPAP,   SESSION,
                                             "SmartC", QObject::tr("SmartC"), QObject::tr("SmartC"), QObject::tr("SmartC"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, STR_TR_On);

    channel.add(GRP_CPAP, chan = new Channel(BMC_AUTO_ON = BMC_CHANNEL_IDX + 7, SETTING, MT_CPAP,   SESSION,
                                             "AutoOn", QObject::tr("Auto On"), QObject::tr("Auto On"), QObject::tr("Auto On"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, STR_TR_On);

    channel.add(GRP_CPAP, chan = new Channel(BMC_AUTO_OFF = BMC_CHANNEL_IDX + 8, SETTING, MT_CPAP,   SESSION,
                                             "AutoOff", QObject::tr("Auto Off"), QObject::tr("Auto Off"), QObject::tr("Auto Off"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, STR_TR_On);

    channel.add(GRP_CPAP, chan = new Channel(BMC_LEAK_ALERT = BMC_CHANNEL_IDX + 9, SETTING, MT_CPAP,   SESSION,
                                             "LeakAlert", QObject::tr("Leak Alert"), QObject::tr("Leak Alert"), QObject::tr("Leak Alert"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, STR_TR_On);

    channel.add(GRP_CPAP, chan = new Channel(BMC_AIRTUBE_TYPE = BMC_CHANNEL_IDX + 10, SETTING, MT_CPAP,   SESSION,
                                             "AirTubeType", QObject::tr("Air Tube Type"), QObject::tr("Air Tube Type"), QObject::tr("Air Tube Type"), "", LOOKUP, Qt::green));
    // Sizes follow what the device itself reports.  BMC states 19mm in its settings screen
    // and manuals, so that is what OSCAR shows, even though the tube carries 22mm end
    // connectors and other vendors label the same physical hose 22mm (Philips reports 22mm,
    // and PRS1_HoseDiam is labelled to match).  See GitLab #256.
    chan->addOption(0, QObject::tr("Normal 19mm"));
    chan->addOption(1, QObject::tr("Normal 15mm"));
    chan->addOption(2, QObject::tr("Heated 19mm"));
    chan->addOption(3, QObject::tr("Heated 15mm"));   // was a duplicate of option 2; the
                                                      // BmcAirTubeType enum agrees it is 15mm

    channel.add(GRP_CPAP, chan = new Channel(BMC_MASKTYPE = BMC_CHANNEL_IDX + 11, SETTING, MT_CPAP,   SESSION,
                                             "MaskType", QObject::tr("Mask"), QObject::tr("Mask"), QObject::tr("Mask"), "", LOOKUP, Qt::green));
    chan->addOption(0, QObject::tr("Full Face"));
    chan->addOption(1, QObject::tr("Nasal"));
    chan->addOption(2, QObject::tr("Nasal Pillows"));
    chan->addOption(3, QObject::tr("Unknown"));


    channel.add(GRP_CPAP, chan = new Channel(BMC_HEATEDTUBE_LEVEL = BMC_CHANNEL_IDX + 12, SETTING, MT_CPAP,   SESSION,
                                             "HeatedTubeLevel", QObject::tr("Heated Tube Level"), QObject::tr("Heated Tube Level"), QObject::tr("Heated Tube Level"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, QObject::tr("1"));
    chan->addOption(2, QObject::tr("2"));
    chan->addOption(3, QObject::tr("3"));
    chan->addOption(4, QObject::tr("4"));
    chan->addOption(5, QObject::tr("5"));
    chan->addOption(6, STR_TR_Auto);


    channel.add(GRP_CPAP, chan = new Channel(BMC_RAMPTIME = BMC_CHANNEL_IDX + 13, SETTING, MT_CPAP,   SESSION,
                                             "BmcRampTime", QObject::tr("Ramp Time"), QObject::tr("Ramp Time"), QObject::tr("Ramp Time"), STR_UNIT_Minutes, INTEGER, Qt::green));
    // A ramp of zero minutes means ramp is disabled; PAP-Link reports it as "Off" and
    // "0 Minutes" reads as though a ramp were configured.  Other values fall through to
    // the normal "<n> Minutes" rendering.  The 0xFF (Auto) case is carried separately by
    // BMC_RAMPTIME_AUTO, which shares this label.
    chan->addOption(0, STR_TR_Off);

    channel.add(GRP_CPAP, chan = new Channel(BMC_RAMPTIME_AUTO = BMC_CHANNEL_IDX + 14, SETTING, MT_CPAP,   SESSION,
                                             "BmcRampAuto", QObject::tr("Ramp Time"), QObject::tr("Ramp Time"), QObject::tr("Ramp Time"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Auto);


    channel.add(GRP_CPAP, chan = new Channel(BMC_INITIALP = BMC_CHANNEL_IDX + 15, SETTING, MT_CPAP,   SESSION,
                                             "InitialP", QObject::tr("Initial P"), QObject::tr("Initial P"), QObject::tr("Initial P"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_TREATP = BMC_CHANNEL_IDX + 16, SETTING, MT_CPAP,   SESSION,
                                             "TreatP", QObject::tr("Treat P"), QObject::tr("Treat P"), QObject::tr("Treat P"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_MANUALP = BMC_CHANNEL_IDX + 17, SETTING, MT_CPAP,   SESSION,
                                             "ManualP", QObject::tr("Manual P"), QObject::tr("Manual P"), QObject::tr("Manual P"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_MIN_APAP = BMC_CHANNEL_IDX + 18, SETTING, MT_CPAP,   SESSION,
                                             "MinAPAP", QObject::tr("Min APAP"), QObject::tr("Min APAP"), QObject::tr("Min APAP"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_MAX_APAP = BMC_CHANNEL_IDX + 19, SETTING, MT_CPAP,   SESSION,
                                             "MaxAPAP", QObject::tr("Max APAP"), QObject::tr("Max APAP"), QObject::tr("Max APAP"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_SENSITIVITY = BMC_CHANNEL_IDX + 20, SETTING, MT_CPAP,   SESSION,
                                             "Sensitivity", QObject::tr("Sensitivity"), QObject::tr("Sensitivity"), QObject::tr("Sensitivity"), "", INTEGER, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_INITIAL_EPAP = BMC_CHANNEL_IDX + 21, SETTING, MT_CPAP,   SESSION,
                                             "InitialEPAP", QObject::tr("Initial EPAP"), QObject::tr("Initial EPAP"), QObject::tr("Initial EPAP"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_EPAP = BMC_CHANNEL_IDX + 22, SETTING, MT_CPAP,   SESSION,
                                             "BmcEPAP", QObject::tr("EPAP"), QObject::tr("EPAP"), QObject::tr("EPAP"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_IPAP = BMC_CHANNEL_IDX + 23, SETTING, MT_CPAP,   SESSION,
                                             "BmcIPAP", QObject::tr("IPAP"), QObject::tr("IPAP"), QObject::tr("IPAP"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    // Trigger sensitivities are LOOKUP rather than INTEGER so the named levels and the
    // "Auto" state can be shown.  The legacy IDX parser stores a 1-8 index whose labels are
    // not confirmed; values with no option registered still render as a bare number, so
    // legacy devices are unaffected.
    channel.add(GRP_CPAP, chan = new Channel(BMC_ISENS = BMC_CHANNEL_IDX + 24, SETTING, MT_CPAP,   SESSION,
                                             "ISens", QObject::tr("I Sens"), QObject::tr("I Sens"), QObject::tr("I Sens"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Auto);
    chan->addOption(1, QObject::tr("Very Low"));
    chan->addOption(2, QObject::tr("Low"));
    chan->addOption(3, QObject::tr("Medium Low"));
    chan->addOption(4, QObject::tr("Medium"));
    chan->addOption(5, QObject::tr("Medium High"));
    chan->addOption(6, QObject::tr("High"));
    chan->addOption(7, QObject::tr("Very High"));

    channel.add(GRP_CPAP, chan = new Channel(BMC_ESENS = BMC_CHANNEL_IDX + 25, SETTING, MT_CPAP,   SESSION,
                                             "ESens", QObject::tr("E Sens"), QObject::tr("E Sens"), QObject::tr("E Sens"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Auto);
    chan->addOption(1, QObject::tr("Very Low"));
    chan->addOption(2, QObject::tr("Low"));
    chan->addOption(3, QObject::tr("Medium Low"));
    chan->addOption(4, QObject::tr("Medium"));
    chan->addOption(5, QObject::tr("Medium High"));
    chan->addOption(6, QObject::tr("High"));
    chan->addOption(7, QObject::tr("Very High"));

    channel.add(GRP_CPAP, chan = new Channel(BMC_RISE_TIME = BMC_CHANNEL_IDX + 26, SETTING, MT_CPAP,   SESSION,
                                             "RiseTime", QObject::tr("Rise Time"), QObject::tr("Rise Time"), QObject::tr("Rise Time"), STR_UNIT_Seconds, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_TI_MIN = BMC_CHANNEL_IDX + 27, SETTING, MT_CPAP,   SESSION,
                                             "TiMin", QObject::tr("Ti Min"), QObject::tr("Ti Min"), QObject::tr("Ti Min"), STR_UNIT_Seconds, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_TI_MAX = BMC_CHANNEL_IDX + 28, SETTING, MT_CPAP,   SESSION,
                                             "TiMax", QObject::tr("Ti Max"), QObject::tr("Ti Max"), QObject::tr("Ti Max"), STR_UNIT_Seconds, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_BACKUP_RR = BMC_CHANNEL_IDX + 29, SETTING, MT_CPAP,   SESSION,
                                             "BackupRR", QObject::tr("Backup RR"), QObject::tr("Backup RR"), QObject::tr("Backup RR"), "", LOOKUP, Qt::green));
    chan->addOption(0, STR_TR_Off);
    chan->addOption(1, STR_TR_On);

    channel.add(GRP_CPAP, chan = new Channel(BMC_MIN_EPAP = BMC_CHANNEL_IDX + 30, SETTING, MT_CPAP,   SESSION,
                                             "MinEPAP", QObject::tr("Min EPAP"), QObject::tr("Min EPAP"), QObject::tr("Min EPAP"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_MIN_IPAP = BMC_CHANNEL_IDX + 31, SETTING, MT_CPAP,   SESSION,
                                             "MinIPAP", QObject::tr("Min IPAP"), QObject::tr("Min IPAP"), QObject::tr("Min IPAP"), STR_UNIT_CMH2O, DOUBLE, Qt::green));

    channel.add(GRP_CPAP, chan = new Channel(BMC_MAX_IPAP = BMC_CHANNEL_IDX + 32, SETTING, MT_CPAP,   SESSION,
                                             "BmcMaxIPAP", QObject::tr("Max IPAP"), QObject::tr("Max IPAP"), QObject::tr("Max IPAP"), STR_UNIT_CMH2O, DOUBLE, Qt::green));


    channel.add(GRP_CPAP, chan = new Channel(BMC_RESLEX_PATIENT = BMC_CHANNEL_IDX + 33, SETTING, MT_CPAP,   SESSION,
                                             "ReslexAvailability", QObject::tr("Reslex Availability"), QObject::tr("Reslex setting can be restricted to only clinician menu or may be made available for the user to change"), QObject::tr("Reslex Availability"), "", LOOKUP, Qt::green));
    chan->addOption(0, QObject::tr("Clinician"));
    chan->addOption(1, QObject::tr("Patient"));

    channel.add(GRP_CPAP, chan = new Channel(BMC_PRES_RESPONSE = BMC_CHANNEL_IDX + 34, SETTING, MT_CPAP,   SESSION,
                                             "PresResponse", QObject::tr("Pres. Response"), QObject::tr("Shape of the pressure change the device applies as it adjusts"), QObject::tr("Pres. Response"), "", LOOKUP, Qt::green));
    chan->addOption(1, QObject::tr("Standard"));
    chan->addOption(2, QObject::tr("Soft"));
    chan->addOption(3, QObject::tr("Fast"));
}

/*
  Base Class Implementation. Returns various channels and names for mapping in OSCAR.
*/

QString BmcLoader::PresReliefLabel() { return QString("Reslex"); }
ChannelID BmcLoader::PresReliefMode() { return BMC_RESLEX_MODE; }
ChannelID BmcLoader::PresReliefLevel() { return BMC_RESLEX; }
ChannelID BmcLoader::CPAPModeChannel() { return BMC_MODE; }

/*
  Base Class Implementation. "Open" is called to import all data.
  The loader must create the machine, add new sessions with settings, waveforms etc to the profile
  Perform a backup of the SD card if enabled
  The methodology was changed to allow for multithreaded importing so the importing of sessions
  is now added as tasks which are all run by OSCAR's machine class instance.
*/
int BmcLoader::Open(const QString & dirpath)
{
    this->sessionsLoaded = 0;

    const auto machine_info = PeekInfo(dirpath);


    //#region Find or create the OSCAR machine and determine the date to import from
    //******************************************************************************

    QCoreApplication::processEvents();
    emit updateMessage(QObject::tr("Find sessions to import..."));
    QCoreApplication::processEvents();

    QDate firstImportDay = QDate(2000,1,1);

    Machine *mach = p_profile->lookupMachine(machine_info.serial, machine_info.loadername);
    if ( mach ) {       // we have seen this device
        qDebug() << "We have imported data for this machine before";
        mach->setInfo( machine_info );                      // update info
        QDate lastDate = mach->LastDay();           // use the last day for this device
        firstImportDay = lastDate;                  // re-import the last day, to  pick up partial days
        QDate purgeDate = mach->purgeDate();
        if (purgeDate.isValid()) {
            firstImportDay = min(firstImportDay, purgeDate);
        }
    } else {            // Starting from new beginnings - new or purged
        qDebug() << "We haven't imported data for this machine before";
        mach = p_profile->CreateMachine( machine_info );
    }
    QDateTime ignoreBefore = p_profile->session->ignoreOlderSessionsDate();
    bool ignoreOldSessions = p_profile->session->ignoreOlderSessions();

    if (ignoreOldSessions && (ignoreBefore.date() > firstImportDay))
        firstImportDay = ignoreBefore.date();
    qDebug() << "First day to import: " << firstImportDay.toString();

    // Session::Store() requires a machine database id. Ensure the machine row exists
    // before import tasks start storing session/event data.
    if (mach->getDatabaseId() == 0) {
        qDebug() << "BmcLoader::Open: Saving machine to database before runTasks()";
        if (!mach->SaveToDatabase()) {
            qWarning() << "BmcLoader::Open: Failed to save machine to database - session/event tables may stay empty";
        } else {
            qDebug() << "BmcLoader::Open: Machine saved to database with ID" << mach->getDatabaseId();
        }
    }
    //******************************************************************************
    //#endregion

    return importFromFolder(dirpath, mach, firstImportDay);
}

/*
  Base Class Implementation. What a rebuild from this device's backup would lose.

  A rebuild purges the database and imports the backup. The backup can only restore the
  waveforms it holds, so nights whose waveform was overwritten on the card before the
  night archive existed would come back as events and statistics only. The rebuild
  prompts show this text so that is known before the purge, not discovered after it.
*/
QString BmcLoader::rebuildLossWarning(Machine *mach)
{
    if (mach == nullptr) {
        return QString();
    }
    const QString backupDir = mach->getBackupPath();
    if (!QDir(backupDir).exists() || !Detect(backupDir)) {
        return QString();       // no usable backup: the existing prompts already say so
    }

    const std::unique_ptr<BmcDataParser> probe = createParser(backupDir);
    CardArchive archive(backupDir);
    archive.load();
    archive.setReadOnly(true);      // this only asks; it must not change the backup

    // A backup that holds ring files whose conversion has not finished is a full copy of
    // the card as it was at the last import. What it lacks cannot be listed cheaply.
    if (!CardArchive::isArchive(backupDir)
        || (probe && BmcHasRingFiles(*probe, backupDir) && !archive.conversionComplete())) {
        return BmcRebuildCardCopyText();
    }
    if (probe) {
        // Count segments whose manifest entry was lost as held: the rebuild will too.
        const BmcDataParser* describer = probe.get();
        archive.adoptOrphans(describer->PacketSize(),
            [describer](const QByteArray& packets, QDateTime& first, QDateTime& last) {
                return describer->DescribePackets(packets, first, last);
            });
    }
    if (mach->day.isEmpty()) {
        // The device's sessions are not loaded: the upgrade prompt asks before loading
        // them. Say what the archive alone shows.
        return BmcRebuildLossTextFromArchive(archive);
    }
    return BmcRebuildLossText(BmcNightsNotInArchive(BmcStoredNights(mach), archive));
}

/*
  Makes the parser for a folder of this loader's card data. The G3X loader overrides it.
*/
std::unique_ptr<BmcDataParser> BmcLoader::createParser(const QString & dirpath) const
{
    return std::make_unique<BmcData>(dirpath);
}

/*
  The part of Open() that the legacy and G3X loaders share: read the folder, import its
  nights, and bring the device's backup up to date.

  The folder is either a card or a night archive (OSCAR's own backup of the card, or a copy
  of one). An archive may hold more than one set of index files; each has its own parser,
  and a night is imported from the first set that lists it.

  The methodology was changed to allow for multithreaded importing so the importing of
  sessions is added as tasks which are all run by OSCAR's machine class instance.

  Backup (GitLab #380): the card is no longer copied whole on every import. Only nights the
  backup does not yet hold are stored, each as its own segment, so a rebuild from backup
  restores every night ever captured and not just those still on the card. A backup left
  by an earlier version as a full card copy is converted the first time through.
*/
int BmcLoader::importFromFolder(const QString & dirpath, Machine * mach, const QDate & firstImportDay)
{
    const QString backupPath = mach->getBackupPath();
    // Compare QDirs rather than strings: separators and a trailing slash may differ.
    const bool sourceIsBackup = (QDir(dirpath) == QDir(backupPath));
    const BmcParserFactory factory = [this](const QString & dir) { return createParser(dir); };


    //#region Open the BMC data files and read them
    //******************************************************************************
    QCoreApplication::processEvents();
    emit updateMessage(QObject::tr("Reading data..."));
    QCoreApplication::processEvents();

    BmcImportSource source = BmcOpenImportSource(dirpath, sourceIsBackup, factory);
    if (source.parsers.empty()) {
        // An error, not "nothing new": a missing or unreadable index used to return 0, so the
        // GUI said "Already up to date" and a batch import reported success with no data.
        qWarning() << "BmcLoader: no readable BMC data in" << dirpath;
        return -1;
    }
    if (source.isArchive) {
        qDebug() << "BmcLoader: importing from a night archive with" << source.parsers.size() << "index set(s)";
    }
    //******************************************************************************
    //#endregion


    //#region Determine the set of sessions to import and set the progress bar values
    //******************************************************************************

    // One task per night. With more than one index set, a night already taken from an
    // earlier set is not imported again from a later one.
    QList<BmcDataLink> linksToImport;
    QList<BmcDataParser*> linkParsers;
    QSet<QDate> datesFromEarlierSets;
    for (const auto & parser : source.parsers)
    {
        QSet<QDate> datesFromThisSet;
        const QList<BmcDataLink>& parserLinks = parser->GetSessionLinks();
        for (const auto & link : parserLinks)
        {
            const QDate date = link.UsrSession.StartTimestamp.date();
            if (date >= firstImportDay && !datesFromEarlierSets.contains(date)){
                linksToImport.append(link);
                linkParsers.append(parser.get());
                datesFromThisSet.insert(date);
            }
        }
        datesFromEarlierSets.unite(datesFromThisSet);
    }

    emit updateMessage(QObject::tr("Starting import..."));
    emit setProgressMax(linksToImport.length());    // add one to include Save in progress.
    emit setProgressValue(0);
    QCoreApplication::processEvents();

    //******************************************************************************
    //#endregion

    // For each BMC session, create and queue an import task that will transform
    // our BMC session into an OSCAR session.
    for (int i = 0; i < linksToImport.length(); i++){

        BmcDataLink *link;
        link = (BmcDataLink*)&linksToImport.at(i);

        queTask(new BmcLoaderTask(this, mach, linkParsers.at(i), link, linksToImport.length(), i));
    }


    runTasks();


    //#region After an import from an archive, say what it could not supply
    //******************************************************************************
    if (source.isArchive && !isAborted()) {
        // Nights whose segment is damaged came in without waveform, and a segment no
        // index lists was not imported at all. Neither may pass silently: after a rebuild
        // the archive is the only copy there is.
        const BmcArchiveReadReport report = BmcFinishArchiveImport(source);
        const QString warning = BmcArchiveReadWarning(report);
        if (!warning.isEmpty()) {
            qWarning().noquote() << "BmcLoader: backup read check:" << warning;
            if (!(mainwin && mainwin->isBatchMode())) {
                QMessageBox::warning(QApplication::activeWindow(), QObject::tr("BMC Backup"),
                                     warning, QMessageBox::Ok);
            }
        }
    }
    //******************************************************************************
    //#endregion


    //#region Bring the backup up to date
    //******************************************************************************
    if (sourceIsBackup) {
        qDebug() << "BmcLoader: input is the backup directory, nothing to back up";
    } else if (!p_profile->session->backupCardData()) {
        // User turned off "Create SD Card Backups during Import"; leave any existing backup as is.
        qDebug() << "BmcLoader: SD card backups disabled in preferences, skipping backup";
    } else if (isAborted()) {
        qDebug() << "BmcLoader: import cancelled, skipping backup";
    } else {
        emit updateMessage(QObject::tr("Backing up new nights..."));
        emit setProgressMax(1);
        emit setProgressValue(0);
        QCoreApplication::processEvents();

        QElapsedTimer sinceEvents;
        sinceEvents.start();
        BmcBackupOutcome outcome = BmcBackUpImportSource(
            source, backupPath, factory,
            [this](const QString & dir) { return Detect(dir); },
            loaderName(),
            [this](int done, int total) {
                // Processing events here is what lets a click on Cancel be seen.
                emit setProgressMax(std::max(total, 1));
                emit setProgressValue(done);
                QCoreApplication::processEvents();
            },
            [this, &sinceEvents]() {
                // The reads poll this every few megabytes. Cancel only registers when
                // events are processed, so do that here too, but not on every poll.
                if (sinceEvents.elapsed() > 100) {
                    QCoreApplication::processEvents();
                    sinceEvents.restart();
                }
                return isAborted();
            });

        outcome.cancelledByUser = isAborted();
        // Tell the user, not only the log: the card goes on overwriting its oldest nights,
        // so a backup that keeps failing has to be seen.
        const QString backupWarning = BmcBackupWarning(outcome);
        if (!backupWarning.isEmpty()) {
            qWarning().noquote() << "BmcLoader: backup warning:" << backupWarning;
            if (!(mainwin && mainwin->isBatchMode())) {
                QMessageBox::warning(QApplication::activeWindow(), QObject::tr("BMC Backup"),
                                     backupWarning, QMessageBox::Ok);
            }
        }
        if (!outcome.ok()) {
            // The import itself succeeded; only the backup is behind. It catches up on
            // the next import, since nights already stored are not read again.
            qWarning() << "BmcLoader: the backup is not up to date -"
                       << "converted old copy:" << outcome.migrated
                       << "(failed" << outcome.migration.failed << "cancelled" << outcome.migration.aborted << ")"
                       << "card: stored" << outcome.capture.stored << "failed" << outcome.capture.failed
                       << "cancelled or held back" << outcome.capture.aborted;
        }
    }
    //******************************************************************************
    //#endregion


    //When everything is imported, we can finish up and return the number of new sessions imported.

    // The purge date made this import start at a purged day. That is done now, so later
    // imports start at the last day again. It is kept after a cancelled import, which may
    // not have reached the purged day. The date is stored with the device (GitLab #415),
    // so leaving it set would make every later import start there. (Shared with BMC G3X.)
    if (!isAborted()) {
        mach->clearPurgeDate();
    }

    mach->Save();

    QCoreApplication::processEvents();

    return this->sessionsLoaded;
}

/*
  Base Class Implementation. Register this loader with OSCAR
*/

bool bmc_initialized = false;
void BmcLoader::Register()
{
    if (bmc_initialized) { return; }

    qDebug() << "Registering BMC Loader";
    RegisterLoader(new BmcLoader());

    bmc_initialized = true;
}

