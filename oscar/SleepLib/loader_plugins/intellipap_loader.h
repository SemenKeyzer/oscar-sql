/* Intellipap Loader Header
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (C) 2011-2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef INTELLIPAP_LOADER_H
#define INTELLIPAP_LOADER_H

#include "SleepLib/machine.h" // Base class: MachineLoader
#include "SleepLib/machine_loader.h"
#include "SleepLib/profiles.h"


//********************************************************************************************
/// IMPORTANT!!!
//********************************************************************************************
// Please INCREMENT the following value when making changes to this loaders implementation.
//
const int intellipap_data_version = 3;
//
//********************************************************************************************

/*! \class Intellipap
    \brief Intellipap customized device object
    */
class Intellipap: public CPAP
{
  public:
    Intellipap(Profile *, MachineID id = 0);
    virtual ~Intellipap();
};


const int intellipap_load_buffer_size = 1024 * 1024;

extern ChannelID INTP_SmartFlexMode;
extern ChannelID INTP_SmartFlexLevel;

const QString intellipap_class_name = STR_MACH_Intellipap;

/*! \name DV6 event types
    The event_type byte of an E.BIN record.
    @{ */
constexpr int DV6_EVENT_CentralApnea      = 1;
constexpr int DV6_EVENT_ObstructiveApnea  = 2;
constexpr int DV6_EVENT_Hypopnea          = 4;
constexpr int DV6_EVENT_RERA              = 5;
constexpr int DV6_EVENT_Snore             = 8;
constexpr int DV6_EVENT_ExhalePuff        = 9;
constexpr int DV6_EVENT_FlowLimitation    = 10;
constexpr int DV6_EVENT_PeriodicBreathing = 11;
constexpr int DV6_EVENT_LargeLeak         = 12;
constexpr int DV6_EVENT_PressureChange    = 13;
constexpr int DV6_EVENT_SessionStart      = 14;
/*! @} */

/*! \brief How far a DV6 apnea or hypopnea record runs behind the flow, in seconds.

    Measured on three machines (GitLab #462): the stretch of stopped or reduced breathing
    starts 38 to 41 s before the begin time of its E.BIN record and ends as long before the
    record's end, whatever the event's length.  Flow limitation and snore records are on
    time to the second.  See Notes/Investigations/EVENT_FLAG_TIME_SURVEY_2026-11-30.md. */
constexpr int DV6_RespiratoryEventLagSeconds = 40;

/*! \brief Where a DV6 event from E.BIN is flagged, in milliseconds since the Unix epoch.

    OSCAR flags an event at its end, with the duration as the flag's value.  That is the
    record's end time, less DV6_RespiratoryEventLagSeconds for apneas and hypopneas.

    \param eventType  The record's event_type (DV6_EVENT_...)
    \param begin      The record's begin time, Unix seconds
    \param end        The record's end time, Unix seconds
    \return The flag time */
qint64 dv6EventFlagTimeMs(int eventType, unsigned int begin, unsigned int end);

/*! \class IntellipapLoader
    \brief Loader for DeVilbiss Intellipap Auto data
    This is only relatively recent addition and still needs more work
    */
class IntellipapLoader : public CPAPLoader
{
  public:
    IntellipapLoader();
    virtual ~IntellipapLoader();

    //! \brief Detect if the given path contains a valid Folder structure
    virtual bool Detect(const QString & path);

    //! \brief Scans path for Intellipap data signature, and Loads any new data
    virtual int Open(const QString & path);
    //! \brief Scans path for Intellipap DV5 data signature, and Loads any new data
    virtual int OpenDV5(const QString & path);
    //! \brief Scans path for Intellipap DV6 data signature, and Loads any new data
    virtual int OpenDV6(const QString & path);

    //! \brief Returns SleepLib database version of this IntelliPap loader
    virtual int Version() { return intellipap_data_version; }

    //! \brief Returns the device class name of this IntelliPap, "Intellipap"
    virtual const QString &loaderName() { return intellipap_class_name; }

    //! \brief Creates a device object, indexed by serial number

    //! \brief Registers this MachineLoader with the master list, so Intellipap data can load
    static void Register();

    virtual MachineInfo newInfo() {
        return MachineInfo(MT_CPAP, 0, intellipap_class_name, QObject::tr("DeVilbiss"), QString(), QString(), QString(), QObject::tr("Intellipap"), QDateTime::currentDateTime(), intellipap_data_version);
    }
    virtual void initChannels();


    ////////////////////////////////////////////////////////////////////////////////////////////////////////////
    // Now for some CPAPLoader overrides
    ////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual QString presRelLabel() { return QObject::tr("SmartFlex Settings"); } // might not need this one

    virtual ChannelID presReliefMode() { return INTP_SmartFlexMode; }
    virtual ChannelID presRelLevel() { return INTP_SmartFlexLevel; }
    ////////////////////////////////////////////////////////////////////////////////////////////////////////////

  protected:
    QString last;

    unsigned char *m_buffer;
};


#endif // INTELLIPAP_LOADER_H
