#include "bmcDataParsing.h"
#include <QDataStream>
#include <QFile>
#include <QDir>
#include <QBuffer>
#include <QFileInfo>
#include <QMutexLocker>
#include <QtEndian>

#include <QDebug>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>


#ifdef DEBUG_BMC
#include <qtextstream.h>
QTextStream qout2(stdout);
#endif



namespace {

/// G2S pressure-wave fit: raw sensor units per cmH2O (GitLab #393).
constexpr double kG2sPressureWaveRawPerCmH2O = 22.84;
/// G2S pressure-wave fit: raw reading at 0 cmH2O (GitLab #393).
constexpr double kG2sPressureWaveRawAtZero = 111.5;

} // namespace

bool BmcModelUsesG2sPressureWave(const QString& model)
{
    return model.trimmed().startsWith(QLatin1String("G2S"), Qt::CaseInsensitive);
}

qint16 BmcG2sPressureWaveToHundredths(qint16 raw)
{
    const double hundredths =
        (raw - kG2sPressureWaveRawAtZero) * 100.0 / kG2sPressureWaveRawPerCmH2O;
    return static_cast<qint16>(
        qBound(0.0, std::round(hundredths),
               static_cast<double>(std::numeric_limits<qint16>::max())));
}


QList<BmcSession*> BmcBuildTrendSessions(const BmcUsrSession& usr, bool singleLevel)
{
    QList<BmcSession*> sessions;
    const QDateTime& noon = usr.StartTimestamp;
    if (!noon.isValid())
        return sessions;

    // Stretches of use: consecutive non-zero pressure runs, as [first, end) in minutes.
    struct Span
    {
        int first = 0;
        int end = 0;
        QList<BmcTrendRun> runs;
    };
    QList<Span> spans;
    bool inUse = false;
    for (const BmcTrendRun& run : usr.PressureTrend) {
        // A corrupt record must not stretch a session across days (see
        // kBmcMaxSessionDurationMinutes); the trend never runs past the next noon.
        if (run.StartMinute + run.Minutes > kBmcMaxSessionDurationMinutes)
            break;
        if (run.Minutes <= 0)
            continue;
        if (run.Value == 0) {
            inUse = false;
            continue;
        }
        if (!inUse) {
            Span span;
            span.first = run.StartMinute;
            spans.append(span);
            inUse = true;
        }
        spans.last().end = run.StartMinute + run.Minutes;
        spans.last().runs.append(run);
    }

    for (const Span& span : spans) {
        auto* session = new BmcSession();
        session->StartTimestamp = noon.addSecs(static_cast<qint64>(span.first) * 60);
        session->EndTimestamp = noon.addSecs(static_cast<qint64>(span.end) * 60);

        // One reading per minute, so count-based and time-weighted statistics agree.
        for (const BmcTrendRun& run : span.runs) {
            const int hundredths = run.Value * 50;     // half cmH2O to hundredths
            for (int m = 0; m < run.Minutes; ++m) {
                BmcPressureSnapshot snap;
                snap.Timestamp = noon.addSecs(static_cast<qint64>(run.StartMinute + m) * 60);
                snap.EpapHundredths = hundredths;
                snap.IpapHundredths = singleLevel ? hundredths : 0;
                session->PressureSnapshots.append(snap);
            }
        }
        BmcPressureSnapshot lastPressure = session->PressureSnapshots.last();
        lastPressure.Timestamp = session->EndTimestamp.addSecs(-1);
        session->PressureSnapshots.append(lastPressure);

        sessions.append(session);
    }

    // Each event goes to the session holding its start, or else the nearest one, which is
    // widened so that the event lies inside it.
    for (const BmcRespiratoryEvent& evt : usr.RespiratoryEvents) {
        BmcSession* best = nullptr;
        qint64 bestDistance = std::numeric_limits<qint64>::max();
        for (BmcSession* session : sessions) {
            qint64 distance = 0;
            if (evt.StartTime < session->StartTimestamp)
                distance = evt.StartTime.secsTo(session->StartTimestamp);
            else if (evt.StartTime > session->EndTimestamp)
                distance = session->EndTimestamp.secsTo(evt.StartTime);
            if (distance < bestDistance) {
                best = session;
                bestDistance = distance;
            }
        }
        if (best == nullptr)
            break;
        if (evt.StartTime < best->StartTimestamp)
            best->StartTimestamp = evt.StartTime;
        // The loader stores an event at its end and the session's last second is one
        // before EndTimestamp.
        const QDateTime needEnd = evt.EndTime.addSecs(1);
        if (best->EndTimestamp < needEnd)
            best->EndTimestamp = needEnd;
        best->RespiratoryEvents.append(evt);
    }

    return sessions;
}


QDateTime BmcEncodedDate::DecodeDate(quint16 encodedDate)
{
    int year = (encodedDate >> 9);
    year += 2000;
    int month = (encodedDate >> 5) & 0x0f;
    int day = encodedDate & 0x1f;
    return QDateTime(QDate(year, month, day), QTime(12, 0, 0), Qt::LocalTime);
}


BmcUsrSession::BmcUsrSession()
{

}

BmcUsrSession::BmcUsrSession(QDataStream* strm, bool InProgressSession) : BmcUsrSession()
{
    if (InProgressSession)
        this->ReadInProgressSession(strm);
    else
        this->ReadHistoricSession(strm);
}


quint32 BmcUsrSession::NextHistoricSessionOffset(const QByteArray& usr, qint64 pos)
{
    if (pos + 5 > usr.size())
        return 0;

    // 0, 0xFFFFFFFF, or anything before this record or past the end of the file is unset.
    const quint32 next = qFromLittleEndian<quint32>(usr.constData() + pos + 1);
    if (next <= pos || next > usr.size())
        return 0;
    return next;
}


bool BmcUsrSession::IsHistoricSessionStart(const QByteArray& usr, qint64 pos)
{
    if (pos + 0x09 > usr.size() || static_cast<quint8>(usr.at(pos)) != 0xE1)
        return false;
    const quint16 encodedDate = qFromLittleEndian<quint16>(usr.constData() + pos + 0x07);
    return BmcEncodedDate::DecodeDate(encodedDate).isValid();
}


qint64 BmcUsrSession::FindHistoricSession(const QByteArray& usr, qint64 from)
{
    // A stray 0xE1 inside session data would also need a valid date and a 'next' pointer
    // that lands inside the rest of the file to be taken for a header.
    for (qint64 pos = from; pos < usr.size(); pos++) {
        if (IsHistoricSessionStart(usr, pos) && NextHistoricSessionOffset(usr, pos) != 0)
            return pos;
    }
    return usr.size();
}


void BmcUsrSession::ReadInProgressSession(QDataStream* strm)
{
    quint16 tmp16;
    strm->device()->seek(0x431);
    *strm >> tmp16;
    this->StartTimestamp = BmcEncodedDate::DecodeDate(tmp16);
    this->EndTimestamp = QDateTime(this->StartTimestamp.date().addDays(1),
                                   this->StartTimestamp.time(), this->StartTimestamp.timeSpec());
    strm->device()->seek(0x441);

    // The messages end at 0xFF.  A file cut off before it ends at the last complete
    // message: reading on past the end would return zeros for ever.
    while (true)
    {
        quint8 msgType;
        *strm >> msgType;

        if (strm->status() != QDataStream::Ok || msgType == 0xff) break;

        quint8 datalen = 3;

        if (msgType != 0x02)
        {
            *strm >> datalen;
            if (strm->status() != QDataStream::Ok) break;
        }

        std::vector<char> msgBytes(datalen);
        if (strm->readRawData(msgBytes.data(), datalen) != datalen) break;

        // An event needs three bytes: hours, minutes and duration.
        if (datalen >= 3 && (msgType == 0x07 || msgType == 0x08 || msgType == 0x09))
        {
            BmcRespiratoryEvent evt;
            switch (msgType){
            case 0x07: evt.EventType = BmcRespiratoryEventType::CSA; break;
            case 0x08: evt.EventType = BmcRespiratoryEventType::OSA; break;
            case 0x09: evt.EventType = BmcRespiratoryEventType::HYP; break;
            }

            evt.StartTime = this->StartTimestamp.addSecs(60 * 60 * msgBytes[0]).addSecs(60 * msgBytes[1]);
            evt.DurationSeconds = msgBytes[2];
            evt.EndTime = evt.StartTime.addSecs(evt.DurationSeconds);

            this->RespiratoryEvents.append(evt);

        }
    }
}

void BmcUsrSession::ReadHistoricSession(QDataStream* strm)
{
    quint32 tmp32;
    quint16 tmp16;
    quint8 b;

    *strm >> b;
    if (b != 0xE1)
        throw std::invalid_argument("BmcUsrSession: Session header error");

    strm->device()->seek(0x07);

    *strm >> tmp16;
    this->StartTimestamp = BmcEncodedDate::DecodeDate(tmp16);
    this->EndTimestamp = QDateTime(this->StartTimestamp.date().addDays(1),
                                   this->StartTimestamp.time(), this->StartTimestamp.timeSpec());

    strm->device()->seek(0x0f);
    *strm >> tmp16;
    this->DurationMinutes = tmp16;


    // The list ends at 0xFF; in a record cut off before it, at the end of the record.
    strm->device()->seek(0x45);
    while (true)
    {
        *strm >> b;
        *strm >> tmp32;
        if (b == 0xff || strm->status() != QDataStream::Ok)
            break;

        MessageItem32 msg(b, tmp32);
        this->MessagesOffset45.append(msg);
    }

    tmp32 = strm->device()->pos();

    // Typed arrays follow until the end of the record.  In a record cut off inside an
    // array, the items read completely before the cut are kept and the partial one is not.
    while (strm->device()->pos() < strm->device()->size()
           && strm->status() == QDataStream::Ok)
    {
        quint8 msgType;
        quint16 count;
        *strm >> msgType;
        *strm >> count;
        *strm >> tmp16; //Discard next byte
        if (strm->status() != QDataStream::Ok)
            break;

        switch (msgType)
        {
        case 0x86:
        case 0x82:
        {
            for (int i = 0; i < count; i++)
            {
                *strm >> tmp32;
                if (strm->status() != QDataStream::Ok)
                    break;
                MessageItem32 msg(msgType, tmp32);
                this->DataMessages32.append(msg);
            }
            break;
        }

        case 0x83:
        case 0x84:
        case 0x87:
        {
            for (int i = 0; i < count; i++)
            {
                quint8 b1, b2, b3;
                *strm >> b1;
                *strm >> b2;
                *strm >> b3;
                if (strm->status() != QDataStream::Ok)
                    break;
                MessageItem24 msg(msgType, b1, b2, b3);
                this->DataMessages24.append(msg);
            }
            break;
        }

        default:
        {
            for (int i = 0; i < count; i++)
            {
                *strm >> tmp16;
                if (strm->status() != QDataStream::Ok)
                    break;
                MessageItem16 msg(msgType, tmp16);
                this->DataMessages16.append(msg);
            }
            break;
        }
        }
    }

    for (auto &msg : this->DataMessages24)
    {
        BmcRespiratoryEvent evt;
        switch (msg.MessageType){
        case 0x83: evt.EventType = BmcRespiratoryEventType::OSA; break;
        case 0x84: evt.EventType = BmcRespiratoryEventType::HYP; break;
        case 0x87: evt.EventType = BmcRespiratoryEventType::CSA; break;
        }

        evt.StartTime = this->StartTimestamp.addSecs(60 * 60 * msg.Data1).addSecs(60 * msg.Data2);
        evt.DurationSeconds = msg.Data3;
        evt.EndTime = evt.StartTime.addSecs(evt.DurationSeconds);

        this->RespiratoryEvents.append(evt);
    }

    // Trend arrays (GitLab #445).  0x81 items are byte pairs (value, minutes) read here as
    // little-endian uint16, so the value is the low byte; each run follows the last, from
    // noon.  0x86 items are uint16 start minute, uint8 value, uint8 minutes.
    int minute = 0;
    for (const auto &msg : this->DataMessages16)
    {
        if (msg.MessageType != 0x81)
            continue;
        BmcTrendRun run;
        run.StartMinute = minute;
        run.Value = msg.Data & 0xFF;
        run.Minutes = msg.Data >> 8;
        minute += run.Minutes;
        this->PressureTrend.append(run);
    }
    for (const auto &msg : this->DataMessages32)
    {
        if (msg.MessageType != 0x86)
            continue;
        BmcTrendRun run;
        run.StartMinute = msg.Data & 0xFFFF;
        run.Value = (msg.Data >> 16) & 0xFF;
        run.Minutes = msg.Data >> 24;
        this->LeakTrend.append(run);
    }
}


BmcIdxEntry::BmcIdxEntry()
{

}

BmcIdxEntry::BmcIdxEntry(QDataStream* strm) : BmcIdxEntry()
{
    quint16 header;
    *strm >> header; //0x000

    if (header != 0xAAAA)
        throw std::invalid_argument("IDX file header error");

    quint16 idx;
    *strm >> idx; //0x002

    quint8 year, month, day;
    *strm >> year >> month >> day;   //0x004,5,6

    Timestamp = QDateTime(QDate(year + 2000, month, day), QTime(0,0,0));

    strm->skipRawData(6); //0x007

    *strm >> this->StartOffsetPacket; //0x00d
    *strm >> this->StartFileIndex; //0x00f
    *strm >> this->NextOffsetPacket; //0x011
    *strm >> this->NextFileIndex; //0x013

    if (StartFileIndex > 999){
        throw std::invalid_argument("Invalid nnn waveform file index");
    }

    this->HasValidNext = this->NextFileIndex != 0xff;

    header++;

}

size_t BmcIdxEntry::StartOffsetByte()
{
    return this->StartOffsetPacket * 0x100;
}

QString BmcIdxEntry::StartFileExtension()
{
    return QString(".%1").arg(this->StartFileIndex, 3, 10, QLatin1Char('0'));
}

size_t BmcIdxEntry::NextOffsetByte()
{
    return this->NextOffsetPacket * 0x100;
}

QString BmcIdxEntry::NextFileExtension()
{
    return QString(".%1").arg(this->NextFileIndex, 3, 10, QLatin1Char('0'));
}



BmcMachineSettings::BmcMachineSettings()
{

}

BmcMachineSettings::BmcMachineSettings(QDataStream* strm) : BmcMachineSettings()
{
    if (strm->device()->size() < 0x200)
        throw std::invalid_argument("BmcMachineSettings: IDX packet is too short");

    quint16 header;
    *strm >> header; //0x000

    if (header != 0xAAAA)
        throw std::invalid_argument("BmcMachineSettings: IDX file header error");

    quint16 idx;
    *strm >> idx; //0x002

    quint8 year, month, day;
    *strm >> year >> month >> day;   //0x004,5,6

    Timestamp = QDate(year + 2000, month, day);

    strm->device()->seek(0x140);

    quint8 b;

    *strm >> b; //0x140
    this->APAP_IntialP = this->CPAP_InitialP = this->S_InitialEPAP = this->AutoS_InitialEPAP = (float)b / 2.0f;

    *strm >> b; //0x141
    this->CPAP_TreatP = this->APAP_MinAPAP = this->S_EPAP = this->AutoS_MinEPAP = (float)b / 2.0f;

    *strm >> this->RampTimeMinutes;  //142

    strm->skipRawData(1); //143

    *strm >> b; //0x144
    this->CPAP_ManualP = (float)b / 2.0f;

    *strm >> b; //145
    this->S_BackupRR = (b & 0x80) != 0;

    *strm >> this->HumidifierLevel; //146

    *strm >> b; //147
    this->LeakAlert = (b & 0x40) != 0;
    this->AutoOff = (b & 0x02) != 0;
    this->AutoOn = (b & 0x01) != 0;

    *strm >> b; //148
    this->Reslex= b & 0x03;
    float f = (float)(b >> 2) / 2.0f;
    this->S_IPAP = this->S_EPAP + f;
    this->AutoS_MinIPAP = this->AutoS_MinEPAP + f;

    *strm >> b; //149
    this->AutoS_ISENS = this->S_ISENS = 1 + (b & 0x07);
    this->AutoS_ESENS = this->S_ESENS = 1 + ((b >> 3) & 0x07);

    *strm >> b; //14a
    *strm >> b; //14b

    *strm >> b; //0x14c
    this->APAP_MaxAPAP = this->AutoS_MaxIPAP = (float)b / 2.0f;

    *strm >> b; //0x14d
    this->Mode = (BmcMode)(b >> 4);
    this->APAP_Sensitivity = b & 0x0f;

    *strm >> b; //14e

    *strm >> b; //14f
    this->AutoS_RiseTime = this->S_RiseTime = 1 + (b >> 6);

    *strm >> b; //150

    *strm >> b; //151
    this->ReslexPatient = (b & 0x80) != 0;

    *strm >> b; //152
    this->S_TiMin = (float)b / 10.0f;

    *strm >> b; //153
    this->S_TiMax = (float)b / 10.0f;

    strm->skipRawData(0x0c); //154 - 160

    *strm >> b; //160
    this->MaskType = (BmcMaskType)b;

    *strm >> b; //161

    *strm >> b; //162
    this->AirTubeType = (BmcAirTubeType)b;
    this->AirTubeTypeKnown = true;   // legacy IDX carries a real air-tube field here

    *strm >> b; //163

    *strm >> b; //164
    this->HeatedTubeLevel = b;

    *strm >> b; //165
    this->APAP_SmartA = (b & 0x02) != 0;
    this->CPAP_SmartC = (b & 0x01) != 0;
    this->AutoS_SmartB = (b & 0x04) != 0;

}

BmcWaveformPacket::BmcWaveformPacket(char* buffer)
{
    BmcWaveformPacketStruct* packetStruct = (BmcWaveformPacketStruct*)buffer;

    // Every sample array must be zeroed here.  Legacy packets carry only
    // kBmcLegacyWaveformSamples of real data, and G3X fills these from
    // ApplyFlowWaveformFromG3xPacket() -- which returns early on a short packet and is
    // not called at all for the synthetic fallback packet -- so anything left out stays
    // indeterminate.  MaskPressure has no reader today; zero it so it cannot become one
    // the moment a channel is wired up to it.
    std::fill_n(this->Flow, kBmcExtendedWaveformSamples, 0.0f);
    std::fill_n(this->PressureWave, kBmcExtendedWaveformSamples, 0);
    std::fill_n(this->MaskPressure, kBmcExtendedWaveformSamples, 0);
    std::fill_n(this->FlowAbnormality, kBmcExtendedWaveformSamples, 0);
    std::fill_n(this->Raw.Flow, kBmcExtendedWaveformSamples, 0);
    std::fill_n(this->Raw.PressureWave, kBmcExtendedWaveformSamples, 0);
    std::fill_n(this->Raw.MaskPressure, kBmcExtendedWaveformSamples, 0);
    std::fill_n(this->Raw.FlowAbnormality, kBmcExtendedWaveformSamples, 0);

    this->EPAP = packetStruct->EPAP / 2.0f;
    this->IPAP = packetStruct->IPAP / 2.0f;

    for (int i = 0; i < kBmcLegacyWaveformSamples; i++)
    {
        this->Flow[i] = packetStruct->Flow[i] / 10.0f;
        this->PressureWave[i] = packetStruct->PressureWave[i];
        this->FlowAbnormality[i] = packetStruct->FlowAbnormality[i];
    }

    this->Leak = packetStruct->Leak / 10.f;
    this->TidalVolume = packetStruct->TidalVolume;
    this->MinuteVentilation = packetStruct->MinuteVentilation / 10.0f;
    this->RespiratoryRate = packetStruct->RespiratoryRate;
    // The table covers raw values 0 to 99, all that the cards checked hold; any other
    // value reads as 0 rather than past the table.
    const bool ieInTable = packetStruct->IERatio >= 0
                           && packetStruct->IERatio < static_cast<int>(std::size(IERatioLookup));
    this->IERatio = ieInTable ? 100 - IERatioLookup[packetStruct->IERatio] : 0;
    this->Timestamp = QDateTime(QDate(packetStruct->Year, packetStruct->Month, packetStruct->Day), QTime(packetStruct->Hour, packetStruct->Minute, packetStruct->Second));


    this->Raw.EPAP = packetStruct->EPAP;
    this->Raw.IPAP = packetStruct->IPAP;

    for (int i = 0; i < kBmcLegacyWaveformSamples; i++)
    {
        this->Raw.Flow[i] = packetStruct->Flow[i];
        this->Raw.PressureWave[i] = packetStruct->PressureWave[i];
        this->Raw.FlowAbnormality[i] = packetStruct->FlowAbnormality[i];
    }

    this->Raw.Leak = packetStruct->Leak;
    this->Raw.TidalVolume = packetStruct->TidalVolume;
    // SpO2 (0xCC) and pulse rate (0xCE) are populated by an optional oximeter accessory.
    // Both will be 0 when the accessory is absent or not in use; they are expected to be
    // present or absent together.
    this->Raw.SpO2Pct   = packetStruct->SpO2Pct;
    this->Raw.PulseRate = packetStruct->PulseRate;
    this->Raw.MinuteVentilation = packetStruct->MinuteVentilation;
    this->Raw.RespiratoryRate = packetStruct->RespiratoryRate;
    this->Raw.IERatioMapped = static_cast<qint16>(
                ieInTable
                              ? 100 - IERatioLookup[packetStruct->IERatio]
                                  : 0);
    this->Raw.Timestamp = QDateTime(QDate(packetStruct->Year, packetStruct->Month, packetStruct->Day), QTime(packetStruct->Hour, packetStruct->Minute, packetStruct->Second));

}


BmcDateSession::~BmcDateSession()
{
    qDeleteAll(this->Sessions.begin(), this->Sessions.end());
}


BmcData::BmcData() { }

BmcData::BmcData(const QString& path) : BmcData()
{
    QString tmpPath(path);
    if (!tmpPath.endsWith(QDir::separator()))
        tmpPath.append(QDir::separator());

    this->dirPath = tmpPath;
    this->usrFilePath = GetUsrFilePath(tmpPath);
}



bool BmcData::DirectoryHasBmcData(const QString& path)
{
    QString tmpPath(path);
    QDir dir(tmpPath);
    if (!dir.exists(tmpPath))
        throw std::invalid_argument("Path does not exist");

    if (!tmpPath.endsWith(QDir::separator()))
        tmpPath.append(QDir::separator());

    QString usrFile = GetUsrFilePath(tmpPath);
    if (usrFile == nullptr || !QFile::exists(usrFile)){
        return false;
    }

    if (!QFile::exists(ChangeFileExtension(usrFile, ".idx"))){
        return false;
    }

    // The waveform data is either the card's ring files, or, in OSCAR's own backup of the
    // card, a night archive that holds each night's packets as a segment (GitLab #380).
    // An archive written by a later version of OSCAR is not something this build can read.
    if (CardArchive::isArchive(tmpPath) && CardArchive::isNewerFormat(tmpPath)){
        return false;
    }
    if (!QFile::exists(ChangeFileExtension(usrFile, ".000")) && !CardArchive::isArchive(tmpPath)){
        return false;
    }

    return true;

}


int BmcData::ReadDataCount()
{
    QFile file(this->usrFilePath);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(0x102338)) return 0;
    QDataStream stream(&file);
    stream.setByteOrder(QDataStream::LittleEndian);
    quint16 count = 0;
    stream >> count;
    return stream.status() == QDataStream::Ok ? count : 0;
}

void BmcData::ReadData()
{
    this->ReadIdxFile();
    this->ReadAllSessions();
    // In archive mode there are no ring files to sample: each night's packets come whole
    // from its archive segment, so no crumbs are needed to find where a night starts.
    if (this->archive == nullptr)
        this->BuildWaveformCrumbs();
    this->FindValidSessions();
}


BmcMachineInfo BmcData::ReadMachineInfo()
{
   BmcMachineInfo info;

   QFile usrFile(this->usrFilePath);
   if (!usrFile.open(QIODevice::ReadOnly))
       return info;

   // Each field is 32 bytes, text up to the first NUL.  A field filled to the end has no
   // NUL, so the text stops at the field's end; a file too short for the field gives none.
   const auto readField = [&usrFile](qint64 offset) {
       if (!usrFile.seek(offset))
           return QString();
       QByteArray field = usrFile.read(32);
       if (field.size() != 32)
           return QString();
       const qsizetype nul = field.indexOf('\0');
       if (nul >= 0)
           field.truncate(nul);
       return QString::fromLatin1(field).trimmed();
   };

   info.SerialNumber = readField(0x2d);
   info.Model = readField(0x2296);

   return info;
}


BmcDateSession BmcData::ReadDateSession(QDate aDate)
{
    BmcDataLink* foundLink = NULL;
    for (auto &link: this->SessionLinks)
    {
        if (link.UsrSession.StartTimestamp.date() == aDate)
        {
            foundLink = &link;
            break;
        }
    }

    if (foundLink == NULL)
        throw std::invalid_argument("No session with that date could be found");

    // Reject an implausible USR duration before it can widen a session window.  The
    // in-progress session has no duration field, and a corrupt historic record can hold
    // anything; either way an out-of-range value would stretch EndTimestamp by centuries.
    int usrDurationMinutes = foundLink->UsrSession.DurationMinutes;
    if (usrDurationMinutes < 0 || usrDurationMinutes > kBmcMaxSessionDurationMinutes) {
        qWarning() << "BmcData::ReadDateSession: ignoring implausible USR duration"
                   << usrDurationMinutes << "minutes for"
                   << foundLink->UsrSession.StartTimestamp.date().toString(Qt::ISODate);
        usrDurationMinutes = 0;
    }

    BmcDateSession dateSession;
    dateSession.StartTime = foundLink->UsrSession.StartTimestamp;
    dateSession.DurationMinutes = usrDurationMinutes;
    dateSession.MachineInfo = ReadMachineInfo();
    dateSession.RespiratoryEvents = foundLink->UsrSession.RespiratoryEvents;
    dateSession.Waveforms = ReadWaveforms(*foundLink);

    BmcMachineSettings foundSettings;
    bool settingsFound = false;
    for (const auto &msettings : this->AllMachineSettings)
    {
        if (msettings.Timestamp > foundLink->UsrSession.StartTimestamp.date())
        {
            foundSettings = msettings;
            settingsFound = true;
            break;
        }
    }
    if (!settingsFound && !AllMachineSettings.isEmpty())
        foundSettings = AllMachineSettings.last();

    dateSession.MacineSettings = foundSettings;


    //Split the day sessions up by gaps in the waveform longer than 5 seconds
    QDateTime lastPacketTimestamp;
    BmcSession* session = new BmcSession();
    for (auto & packet : dateSession.Waveforms)
    {
        // Only split on forward gaps (machine turned off for ≥5 s). Backward jumps
        // due to DST "fall back" are negative here and must not trigger a split.
        if (lastPacketTimestamp.isValid() && lastPacketTimestamp.secsTo(packet.Timestamp) >= 5
            && !session->Waveforms.isEmpty())
        {
            session->StartTimestamp = session->Waveforms.first().Timestamp;
            session->EndTimestamp = lastPacketTimestamp;
            dateSession.Sessions.append(session);
            session = new BmcSession();
        }

        session->Waveforms.append(packet);
        lastPacketTimestamp = packet.Timestamp;
    }

    if (lastPacketTimestamp.isValid() && !session->Waveforms.isEmpty()) {
        session->StartTimestamp = session->Waveforms.first().Timestamp;
        session->EndTimestamp = lastPacketTimestamp;
        dateSession.Sessions.append(session);
    } else {
        delete session;
    }

    // When the waveform ring buffer was overwritten before the session ended (the device
    // hit stale circular-buffer data and stopped), the USR-reported duration is longer
    // than the available waveform.  Extend the final session by the missing time so that
    // respiratory events recorded throughout the night are distributed to it and visible
    // on the Daily page.  The USR duration is the therapy time of the whole day, summed
    // over all of its sessions, so only the shortfall against every session's waveform
    // span is missing; measuring it from the final session's start alone would stretch
    // that session by the length of all the earlier ones (GitLab #342).
    if (!dateSession.Sessions.isEmpty() && usrDurationMinutes > 0) {
        qint64 waveformSecs = 0;
        for (const BmcSession* daySession : dateSession.Sessions)
            waveformSecs += daySession->StartTimestamp.secsTo(daySession->EndTimestamp);
        const qint64 missingSecs = static_cast<qint64>(usrDurationMinutes) * 60 - waveformSecs;
        if (missingSecs > 0) {
            BmcSession* finalSession = dateSession.Sessions.last();
            finalSession->EndTimestamp = finalSession->EndTimestamp.addSecs(missingSecs);
        }
    }

    //Get all the respiratory events that fall in this session
    for (auto session : dateSession.Sessions)
    {
        for (auto respEvent : dateSession.RespiratoryEvents)
        {
            if (respEvent.StartTime >= session->StartTimestamp && respEvent.StartTime <= session->EndTimestamp)
            {
                session->RespiratoryEvents.append(respEvent);
            }
        }
    }

    // If no waveform data is available, build the night from the USR record: nights older
    // than the circular waveform buffer, and nights the device wrote no waveform for.  The
    // record's pressure trend gives the mask-on times and a pressure graph (GitLab #445).
    if (dateSession.Sessions.isEmpty() && usrDurationMinutes > 0) {
        const bool singleLevel = foundSettings.Mode == BmcMode::CPAP ||
                                 foundSettings.Mode == BmcMode::AutoCPAP;
        dateSession.Sessions.append(BmcBuildTrendSessions(foundLink->UsrSession, singleLevel));
    }

    // Without a trend (none recorded, or no use in it), fall back to a session that runs from
    // the first event, or from noon, for the USR duration.
    if (dateSession.Sessions.isEmpty() && usrDurationMinutes > 0) {
        BmcSession* evtOnly = new BmcSession();
        if (!dateSession.RespiratoryEvents.isEmpty()) {
            evtOnly->StartTimestamp = dateSession.RespiratoryEvents.first().StartTime;
            evtOnly->EndTimestamp   = dateSession.RespiratoryEvents.last().EndTime;
            const QDateTime minEnd  = evtOnly->StartTimestamp.addSecs(
                static_cast<qint64>(usrDurationMinutes) * 60);
            if (evtOnly->EndTimestamp < minEnd)
                evtOnly->EndTimestamp = minEnd;
            evtOnly->RespiratoryEvents = dateSession.RespiratoryEvents;
        } else {
            evtOnly->StartTimestamp = foundLink->UsrSession.StartTimestamp;
            evtOnly->EndTimestamp   = foundLink->UsrSession.StartTimestamp.addSecs(
                static_cast<qint64>(usrDurationMinutes) * 60);
        }
        dateSession.Sessions.append(evtOnly);
    }

    return dateSession;
}

const QList<BmcDataLink>& BmcData::GetSessionLinks() const
{
    return this->SessionLinks;
}


QString BmcData::ChangeFileExtension(const QString& path, QString newExtensionWithDot)
{
    QFileInfo finfo(path);
    QString newName = finfo.path() + QDir::separator() + finfo.completeBaseName() + newExtensionWithDot;
    return newName;
}

QString BmcData::GetUsrFilePath(const QString& path)
{
    QDir dir(path);
    QStringList nameFilters;
    nameFilters << "*.USR";

    QString usrFile;

    auto usrFiles = dir.entryList(nameFilters);
    if (usrFiles.length() == 1){
        usrFile = path + usrFiles[0];
        return usrFile;
    } else {
        return nullptr;
    }
}


int BmcData::DetectFileDataOffset(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() < 0x101)
        return 0;
    f.seek(0xFF);
    const QByteArray magic = f.read(2);
    f.close();
    if (magic.size() < 2)
        return 0;
    // A 255-byte legacy tail packet ends with Terminator=0xAA at byte 0xFF; the
    // following 256-byte data packet then starts with header 0xAAAA at bytes 0xFF–0x100.
    return ((quint8)magic[0] == 0xAA && (quint8)magic[1] == 0xAA) ? 0xFF : 0;
}


QDateTime BmcData::ReadWaveformPacketTimestamp(const QString& path, quint64 packetStartByte)
{
    quint64 byteOffset = packetStartByte + 0xf8;

    if (!QFile::exists(path))
        return QDateTime();

    QFile file(path);

    if ((quint64)file.size() < byteOffset)
        return QDateTime();

    file.open(QIODevice::ReadOnly);
    if (!file.isOpen()){
        throw std::invalid_argument("Waveform file could be opened");
    }

    file.seek(byteOffset); //Offset in file of packet + offset of timestamp

    QDataStream strmPacket(&file);
    strmPacket.setByteOrder(QDataStream::LittleEndian);

    quint16 year;
    quint8 month, day, hour, minute, second;

    strmPacket >> year;
    strmPacket >> month;
    strmPacket >> day;
    strmPacket >> hour;
    strmPacket >> minute;
    strmPacket >> second;

    file.close();

    return QDateTime(QDate(year, month, day), QTime(hour, minute, second));
}


void BmcData::ReadIdxFile()
{
    QString idxPath = ChangeFileExtension(this->usrFilePath, ".idx");
    QFile file(idxPath);

    if (!file.open(QIODevice::ReadOnly) || !file.seek(0x800)) return;

    //For each packet, we :
    //  * Read the 512 byte packet into memory
    //  * Read each packet for idx entry and machine settings
    //This results in less random-access seeking on a slow SD card

    while (file.pos() < file.size())
    {
        auto arr = file.read(512);
        // A file cut off inside a packet ends the index at the last whole packet.
        if (arr.size() != 512) {
            qDebug() << "ReadIdxFile: stopping at a short final packet of" << arr.size() << "bytes";
            break;
        }
        QBuffer buf(&arr);
        buf.open(QIODevice::ReadOnly);
        QDataStream strmPacket(&buf);
        strmPacket.setByteOrder(QDataStream::LittleEndian);

        BmcIdxEntry entry;
        try {
            entry = BmcIdxEntry(&strmPacket);
        } catch (const std::invalid_argument &e) {
            qDebug() << "ReadIdxFile: stopping at invalid entry:" << e.what();
            break;
        }

        //Go back to the start of the packet and read the machine settings in it.  Entries
        //and settings are kept in pairs, so an entry whose settings cannot be read ends
        //the index too.
        buf.seek(0);
        try {
            BmcMachineSettings settings(&strmPacket);
            this->AllIdxEntries.append(entry);
            this->AllMachineSettings.append(settings);
        } catch (const std::invalid_argument &e) {
            qDebug() << "ReadIdxFile: stopping at unreadable settings:" << e.what();
            break;
        }
    }

    file.close();
}

void BmcData::ReadAllSessions()
{
    QFile fileUSR(this->usrFilePath);
    if (!fileUSR.open(QIODevice::ReadOnly)) return;

    QDataStream strmUSR(&fileUSR);
    strmUSR.setByteOrder(QDataStream::LittleEndian);

    BmcUsrSession inProgressSession(&strmUSR, true);

    // The historic sessions are parsed from memory to save on file seeking.
    fileUSR.seek(0);
    const QByteArray usr = fileUSR.readAll();
    fileUSR.close();

    // Each historic session record points to the next one.  Some machines leave a
    // fragment without a header between records (GitLab #343), so the chain can point
    // at something that is not a session; skip ahead to the next header and carry on
    // rather than treating the rest of the file as one corrupt record.
    const qint64 sessionsStart = 0x102340;
    qint64 here = sessionsStart;
    while (here < usr.size())
    {
        if (!BmcUsrSession::IsHistoricSessionStart(usr, here)) {
            const qint64 resume = BmcUsrSession::FindHistoricSession(usr, here + 1);
            qDebug() << "Skipping" << (resume - here) << "bytes without a session header at offset" << here;
            here = resume;
            continue;
        }

        // A record with no valid 'next' pointer runs to the next header, or to the end
        // of the file if it is the last one.
        qint64 next = BmcUsrSession::NextHistoricSessionOffset(usr, here);
        if (next == 0)
            next = BmcUsrSession::FindHistoricSession(usr, here + 1);

        QByteArray raw = usr.mid(here, next - here);
        QBuffer  buf(&raw);  buf.open(QIODevice::ReadOnly);
        QDataStream strm(&buf);  strm.setByteOrder(QDataStream::LittleEndian);

        try {
            BmcUsrSession s(&strm, /*InProgress*/false);
            this->AllUsrSessions.append(s);
        } catch (...) {
            qDebug() << "Corrupt session record at offset" << here;
        }
        here = next;
    }

    this->AllUsrSessions.append(inProgressSession);
}

void BmcData::BuildWaveformCrumbs()
{
    int i = 0;
    QString extension = QString(".%1").arg(i, 3, 10, QLatin1Char('0'));
    QString filepath = ChangeFileExtension(this->usrFilePath, extension);

    while (QFile::exists(filepath))
    {
        // Some files begin with a 255-byte legacy tail packet before the current
        // 256-byte data packets.  Detect and account for this 1-byte offset so
        // that crumb timestamps are read from correctly-aligned packet positions.
        const int dataOffset = DetectFileDataOffset(filepath);

        for (int j = 0; j < 16; j++)
            {
            quint64 byteOffset = static_cast<quint64>(dataOffset) + static_cast<quint64>(j) * 0x1000 * 0x100;

            QDateTime timestamp = ReadWaveformPacketTimestamp(filepath, byteOffset);

            if (!timestamp.isNull() && timestamp.isValid()){
                BmcWaveformCrumb crumb;
                crumb.Filepath = filepath;
                crumb.FileIndex = i;
                crumb.PacketOffset = static_cast<quint16>(byteOffset >> 8);
                crumb.ByteOffset = byteOffset;
                crumb.Timestamp = timestamp;
                this->WaveformCrumbs.append(crumb);
                qDebug() << "Crumb" << crumb.Timestamp.toString(Qt::ISODate) << crumb.FileIndex << crumb.ByteOffset;

            }
        }

        i++;
        extension = QString(".%1").arg(i, 3, 10, QLatin1Char('0'));
        filepath = ChangeFileExtension(this->usrFilePath, extension);
    };

    // Needs the crumbs still in file order, so it must run before the sort.
    AddWrapPointCrumb();

    std::sort(this->WaveformCrumbs.begin(), this->WaveformCrumbs.end(), [](BmcWaveformCrumb a, BmcWaveformCrumb b)->bool{
        return a.Timestamp < b.Timestamp;
    });

}


/**
 * @brief Add a crumb wherever the newest waveform data runs into older data (GitLab #337).
 *
 * The .nnn files form one circular buffer, and BuildWaveformCrumbs() samples it only
 * every 0x1000 packets (about 68 minutes).  The oldest surviving night therefore usually
 * starts between two crumbs, and the crumb before it holds the newest data.
 * FindValidSessions() then finds no crumb before that night and starts reading at the
 * next one, so everything between the wrap point and that crumb is lost, as is any
 * fragment of an earlier night left just after the wrap point.
 *
 * For each pair of consecutive crumbs (in file order, including last file to first) where
 * time steps back by more than kBmcMaxBackwardJumpSecs, this binary-searches the packets
 * between them for the first one that is older, and adds a crumb there.  The search
 * relies on everything before the wrap point being newer than everything after it.
 *
 * Must be called while WaveformCrumbs is still in file order.
 */
void BmcData::AddWrapPointCrumb()
{
    const int count = this->WaveformCrumbs.size();
    for (int c = 0; c < count; c++) {
        // Copies: appending below may reallocate the list.
        const BmcWaveformCrumb prev = this->WaveformCrumbs.at(c);
        const BmcWaveformCrumb next = this->WaveformCrumbs.at((c + 1) % count);
        const QDateTime threshold = prev.Timestamp.addSecs(-kBmcMaxBackwardJumpSecs);
        if (next.Timestamp >= threshold)
            continue;

        // Search packets [1, end) after prev, where end is next itself when both are in the
        // same file.  When next is in another file the wrap point may still be inside
        // prev's file, so search to the end of it; if it is not there, the older data
        // starts at next, which already has a crumb.
        quint64 end;
        if (next.FileIndex == prev.FileIndex && next.ByteOffset > prev.ByteOffset) {
            end = (next.ByteOffset - prev.ByteOffset) / 0x100;
        } else {
            const quint64 fileSize = static_cast<quint64>(QFileInfo(prev.Filepath).size());
            end = (fileSize > prev.ByteOffset) ? (fileSize - prev.ByteOffset) / 0x100 : 0;
        }

        // Stale or never-written regions can decode to dates like year 1031; those must
        // not become a crumb that ReadWaveforms() would start from.
        const auto isOlder = [&](quint64 k) {
            const QDateTime t = ReadWaveformPacketTimestamp(prev.Filepath, prev.ByteOffset + k * 0x100);
            return t.isValid() && t.date().year() >= 2000 && t < threshold;
        };

        quint64 lo = 1;
        quint64 hi = end;
        while (lo < hi) {
            const quint64 mid = lo + (hi - lo) / 2;
            if (isOlder(mid))
                hi = mid;
            else
                lo = mid + 1;
        }
        if (lo >= end)
            continue;

        BmcWaveformCrumb crumb;
        crumb.Filepath = prev.Filepath;
        crumb.FileIndex = prev.FileIndex;
        crumb.ByteOffset = prev.ByteOffset + lo * 0x100;
        crumb.PacketOffset = static_cast<quint16>(crumb.ByteOffset >> 8);
        crumb.Timestamp = ReadWaveformPacketTimestamp(crumb.Filepath, crumb.ByteOffset);
        this->WaveformCrumbs.append(crumb);
        qDebug() << "Wrap-point crumb" << crumb.Timestamp.toString(Qt::ISODate) << crumb.FileIndex << crumb.ByteOffset;
    }
}


QDateTime BmcData::PacketTimestamp(const char* packet)
{
    const BmcWaveformPacketStruct* packetStruct = reinterpret_cast<const BmcWaveformPacketStruct*>(packet);
    return QDateTime(QDate(packetStruct->Year, packetStruct->Month, packetStruct->Day),
                     QTime(packetStruct->Hour, packetStruct->Minute, packetStruct->Second));
}


const CardArchiveEntry* BmcData::ArchiveEntryFor(const BmcUsrSession& session) const
{
    if (this->archive == nullptr)
        return nullptr;

    // A night is filed under its USR session date; the span check picks the right one in
    // the rare case that two recordings share a date.
    CardArchiveRecord rec;
    rec.date = session.StartTimestamp.date();
    rec.first = session.StartTimestamp;
    rec.last = session.EndTimestamp;
    return this->archive->find(rec);
}


QList<BmcWaveformPacket> BmcData::DecodeWaveformBytes(const QByteArray& packets)
{
    QList<BmcWaveformPacket> waveforms;
    const int count = static_cast<int>(packets.size() / 0x100);
    waveforms.reserve(count);

    char packetBuf[0x100];
    for (int i = 0; i < count; i++)
    {
        memcpy(packetBuf, packets.constData() + static_cast<qsizetype>(i) * 0x100, 0x100);
        waveforms.append(BmcWaveformPacket(packetBuf));
    }
    return waveforms;
}


QList<BmcWaveformPacket> BmcData::ReadWaveforms(BmcDataLink& link)
{
    return DecodeWaveformBytes(ReadWaveformBytes(link, nullptr));
}


/**
 * @brief The raw 256-byte waveform packets that belong to a USR session, in order.
 *
 * This one function defines which packets make up a night, both for import (decoded by
 * ReadWaveforms()) and for the night archive (stored as they are by
 * ReadArchiveRecordBytes()), so the two cannot disagree.  A change to which packets it
 * accepts must raise kBmcLegacyCaptureRule.
 *
 * Reading the card: starts at the link's crumb and takes every packet stamped inside the
 * session's window, following the .nnn files in order and from the last one back to the
 * first, until a packet is past the window or steps back in time by more than
 * kBmcMaxBackwardJumpSecs (the newest data running into the oldest).  The scan never
 * goes round the ring more than once: a card holding less than that many seconds of
 * waveform in total has no such step back and would otherwise be read for ever.
 *
 * Archive mode: returns the session's archive segment.  A segment that fails to read is
 * recorded for UnreadableNights() and nothing is returned, which selects the events-only
 * import path.
 *
 * @param link     The session and where its waveform starts on the card
 * @param aborted  Polled while reading; may be empty.  A true result returns nothing.
 * @param complete If non-null: set false when the packets may be only the tail of the
 *                 night because they begin at the oldest data on the card; true otherwise
 * @param readFailed If non-null: set true when a ring file that exists could not be opened
 *                 or a read came up short.  The result is then incomplete for a reason
 *                 that has nothing to do with what the card holds, and must not be
 *                 archived or taken to mean the night has no waveform.
 * @return The accepted packets, concatenated
 */
QByteArray BmcData::ReadWaveformBytes(BmcDataLink& link, const std::function<bool()>& aborted,
                                      bool* complete, bool* readFailed)
{
    QByteArray accepted;
    if (complete != nullptr)
        *complete = true;
    if (aborted && aborted())
        return accepted;

    if (this->archive != nullptr)
    {
        const CardArchiveEntry* entry = ArchiveEntryFor(link.UsrSession);
        if (entry == nullptr)
            return accepted;

        const CardArchiveEntry held = *entry;
        if (complete != nullptr)
            *complete = held.complete;

        bool ok = false;
        accepted = this->archive->read(held, &ok);
        if (!ok)
        {
            const QDate night = link.UsrSession.StartTimestamp.date();
            qWarning() << "BmcData: the backup's waveform for" << night.toString(Qt::ISODate)
                       << "could not be read; importing that night without it";
            QMutexLocker locker(&this->unreadableMutex);
            if (!this->unreadableNights.contains(night))
                this->unreadableNights.append(night);
            return QByteArray();
        }
        return accepted;
    }

    if (!QFile::exists(link.WaveformCrumb.Filepath))
        return accepted;

    QDateTime lastPacketTimestamp(QDate(2000, 1, 1), QTime(0, 0, 0));
    QDateTime firstAccepted;
    char packetBuf[0x100];

    const int startFileIndex = link.WaveformCrumb.FileIndex;
    const qint64 startOffset = static_cast<qint64>(link.WaveformCrumb.ByteOffset);
    int currentFileIndex = startFileIndex;
    QString currentPath = link.WaveformCrumb.Filepath;
    qint64 seekTo = startOffset;
    bool wrapped = false;       // gone from the last file back to the first
    bool done = false;
    int packetsSinceCheck = 0;

    while (!done)
    {
        std::unique_ptr<QIODevice> ringFile = OpenRingFile(currentPath);
        if (!ringFile)
        {
            // The file is there (its existence was checked) but cannot be read: locked,
            // not downloaded from a synced folder, or on a failing disk.
            if (readFailed != nullptr)
                *readFailed = true;
            break;
        }
        QIODevice& nnnFile = *ringFile;
        if (seekTo > 0)
            nnnFile.seek(seekTo);

        while (nnnFile.pos() < nnnFile.size())
        {
            // Back where the scan began: the whole ring has been read once.
            if (wrapped && currentFileIndex == startFileIndex && nnnFile.pos() >= startOffset)
            {
                done = true;
                break;
            }
            // A trailing part-packet is not data.
            if (nnnFile.size() - nnnFile.pos() < 0x100)
                break;
            if (nnnFile.read(packetBuf, 0x100) != 0x100)
            {
                // A whole packet was there and did not come: a read error.
                if (readFailed != nullptr)
                    *readFailed = true;
                done = true;
                break;
            }
#ifdef DEBUG_BMC
            qout2 << currentFileIndex << "   ";
            qout2 << QString("%1").arg((double)(nnnFile.pos()) / nnnFile.size() * 100);
            qout2 << "\n";
            qout2.flush();
#endif
            // Poll for cancellation about every 4 MiB.
            if (aborted && ++packetsSinceCheck >= 0x4000)
            {
                packetsSinceCheck = 0;
                if (aborted())
                    return QByteArray();
            }

            const QDateTime timestamp = PacketTimestamp(packetBuf);

            if (timestamp >= link.UsrSession.StartTimestamp &&
                timestamp <= link.UsrSession.EndTimestamp)
            {
                if (accepted.isEmpty())
                    firstAccepted = timestamp;
                accepted.append(packetBuf, 0x100);
            }

            // Allow backward timestamp jumps of up to 2 hours to handle DST "fall back"
            // (clocks go back 1 hour). Larger backward jumps indicate stale circular
            // buffer data from a previous recording cycle.
            if (timestamp > link.UsrSession.EndTimestamp ||
                timestamp < lastPacketTimestamp.addSecs(-kBmcMaxBackwardJumpSecs))
            {
                done = true;
                break;
            }

            lastPacketTimestamp = timestamp;
        }
        nnnFile.close();
        if (done)
            break;

        currentFileIndex++;
        QString nextExtension = QString(".%1").arg(currentFileIndex, 3, 10, QLatin1Char('0'));
        QString nextPath = ChangeFileExtension(this->usrFilePath, nextExtension);

        if (!QFile::exists(nextPath))
        {
            if (wrapped)
                break;          // already been round once
            wrapped = true;
            currentFileIndex = 0;
            nextExtension = QString(".%1").arg(currentFileIndex, 3, 10, QLatin1Char('0'));
            nextPath = ChangeFileExtension(this->usrFilePath, nextExtension);
            if (!QFile::exists(nextPath))
                break;
        }

        currentPath = nextPath;
        // Skip the 255-byte legacy tail packet if present so subsequent
        // 256-byte reads are correctly aligned to the current data region.
        seekTo = DetectFileDataOffset(nextPath);
    }

    // The crumbs are sorted by time, so the first plausible one is the oldest sampled packet
    // on the card (exactly the oldest once AddWrapPointCrumb() has run).  A night that
    // begins there may have lost its start to the ring.  Never-written ring space can
    // decode to a date centuries back; such a crumb is not the oldest data.
    if (complete != nullptr && firstAccepted.isValid())
    {
        for (const auto& crumb : this->WaveformCrumbs)
        {
            if (crumb.Timestamp.date().year() < 2000)
                continue;
            if (firstAccepted <= crumb.Timestamp)
                *complete = false;
            break;
        }
    }

    return accepted;
}


std::unique_ptr<QIODevice> BmcData::OpenRingFile(const QString& path) const
{
    auto file = std::make_unique<QFile>(path);
    if (!file->open(QIODevice::ReadOnly))
        return nullptr;
    return file;
}


void BmcData::SetArchive(CardArchive* newArchive)
{
    this->archive = newArchive;
}


/// @brief One record per USR session, the card's unit of a night.
///
/// Reading the card, a legacy record's size and span are not known until its packets
/// have been read, so only the date and whether it can still grow are filled in here.
/// In archive mode they come from the manifest; a session the archive holds nothing for
/// is offered with zero bytes.
QList<BmcArchiveRecord> BmcData::ArchiveRecords()
{
    // The newest night can still grow, so it is not final.  A record dated in the future
    // (a device clock fault, a blank slot) must not take that place from the real one.
    const QDate latestPlausible = QDate::currentDate().addDays(1);
    QDate newest;
    for (const auto& link : this->SessionLinks)
    {
        const QDate date = link.UsrSession.StartTimestamp.date();
        if (date.isValid() && date <= latestPlausible && (!newest.isValid() || date > newest))
            newest = date;
    }

    QList<BmcArchiveRecord> records;
    for (int i = 0; i < this->SessionLinks.size(); i++)
    {
        const BmcUsrSession& session = this->SessionLinks.at(i).UsrSession;
        const QDate date = session.StartTimestamp.date();
        if (!date.isValid())
            continue;

        BmcArchiveRecord record;
        record.handle = i;
        record.info.date = date;
        record.info.final = date < newest;
        record.info.rule = kBmcLegacyCaptureRule;

        if (this->archive != nullptr)
        {
            const CardArchiveEntry* entry = ArchiveEntryFor(session);
            if (entry != nullptr)
            {
                record.info.first = entry->first;
                record.info.last = entry->last;
                record.info.bytes = entry->bytes;
                record.info.final = entry->final;
                record.info.complete = entry->complete;
                record.info.rule = entry->rule;
            }
            else
            {
                record.info.bytes = 0;
            }
        }
        records.append(record);
    }
    return records;
}


QByteArray BmcData::ReadArchiveRecordBytes(BmcArchiveRecord& rec, const std::function<bool()>& aborted)
{
    if (rec.handle < 0 || rec.handle >= this->SessionLinks.size())
        return QByteArray();

    bool complete = true;
    bool failed = false;
    const QByteArray packets = ReadWaveformBytes(this->SessionLinks[rec.handle], aborted, &complete, &failed);
    if (aborted && aborted())
        return QByteArray();
    if (failed)
    {
        rec.readFailed = true;      // an error, not a night without waveform
        return QByteArray();
    }
    if (packets.isEmpty())
        return QByteArray();

    QDateTime first, last;
    if (!DescribePackets(packets, first, last))
        return QByteArray();

    rec.info.first = first;
    rec.info.last = last;
    rec.info.bytes = packets.size();
    rec.info.complete = complete;
    return packets;
}


int BmcData::PacketSize() const
{
    return 0x100;
}


bool BmcData::DescribePackets(const QByteArray& packets, QDateTime& first, QDateTime& last) const
{
    if (packets.isEmpty() || (packets.size() % 0x100) != 0)
        return false;

    const QDateTime firstTime = PacketTimestamp(packets.constData());
    const QDateTime lastTime = PacketTimestamp(packets.constData() + packets.size() - 0x100);
    if (!firstTime.isValid() || !lastTime.isValid())
        return false;

    first = firstTime;
    last = lastTime;
    return true;
}


QString BmcData::BaseName() const
{
    return QFileInfo(this->usrFilePath).completeBaseName();
}


/// @brief The card's index-class files: .USR and .idx, which this parser reads, and .evt,
///        .log and .set, which it does not but which are as small and as permanent.
QStringList BmcData::IndexFileNames() const
{
    static const QStringList kIndexSuffixes { "usr", "idx", "evt", "log", "set" };

    const QString base = BaseName();
    QStringList names;
    const QFileInfoList files = QDir(this->dirPath).entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo& file : files)
    {
        if (file.completeBaseName().compare(base, Qt::CaseInsensitive) == 0
            && kIndexSuffixes.contains(file.suffix().toLower()))
        {
            names.append(file.fileName());
        }
    }
    return names;
}


bool BmcData::IndexDateRange(QDate* first, QDate* last) const
{
    QDate earliest, latest;
    for (const auto& session : this->AllUsrSessions)
    {
        const QDate date = session.StartTimestamp.date();
        if (!date.isValid())
            continue;
        if (!earliest.isValid() || date < earliest)
            earliest = date;
        if (!latest.isValid() || date > latest)
            latest = date;
    }
    if (!earliest.isValid())
        return false;

    if (first != nullptr)
        *first = earliest;
    if (last != nullptr)
        *last = latest;
    return true;
}


/// @brief True for the card's .nnn waveform files: the base name and a three-digit extension.
bool BmcData::IsRingFileName(const QString& fileName) const
{
    const QFileInfo file(fileName);
    if (file.completeBaseName().compare(BaseName(), Qt::CaseInsensitive) != 0)
        return false;

    const QString suffix = file.suffix();
    if (suffix.size() != 3)
        return false;
    for (const QChar c : suffix)
    {
        if (!c.isDigit())
            return false;
    }
    return true;
}


QList<QDate> BmcData::UnreadableNights() const
{
    QMutexLocker locker(&this->unreadableMutex);
    return this->unreadableNights;
}


void BmcData::FindValidSessions()
{
    //Since .nnn waveform data is overwritten cyclicly, we need to check
    //whether the packet the IDX entry points to in .nnn matches the date
    //of the idx entry. If not, we found the point where the data overwrite
    //tail is.

    QListIterator<BmcIdxEntry> itr(this->AllIdxEntries);
    itr.toBack();

    // In archive mode the IDX pointers refer to ring files that are not there, so no IDX
    // entry can be validated; every USR session is still linked below, without a crumb.
    while (this->archive == nullptr && itr.hasPrevious())
    {
        BmcIdxEntry entry = itr.previous();
        QString startPath = ChangeFileExtension(this->usrFilePath, entry.StartFileExtension());
        QString nextPath = ChangeFileExtension(this->usrFilePath, entry.NextFileExtension());

        entry.StartWaveformPacketTimestamp = ReadWaveformPacketTimestamp(startPath, static_cast<quint64>(entry.StartOffsetPacket) * 0x100);


        auto daysDifference = qAbs(entry.Timestamp.daysTo(entry.StartWaveformPacketTimestamp));

        if (daysDifference >= 3)
            continue;


        this->ValidIdxEntries.insert(0, entry);
    }

    //Next we iterate all the USR sessions and see if there is a valid IDX session

    for (auto &usrSession : this->AllUsrSessions)
    {
        BmcIdxEntry* foundIdxEntry = nullptr;

        for (auto &idxEntry : this->ValidIdxEntries)
        {
            const bool sameDay           = usrSession.StartTimestamp.date() == idxEntry.StartWaveformPacketTimestamp.date();
            const bool nextDay           = usrSession.StartTimestamp.date().addDays(1) == idxEntry.StartWaveformPacketTimestamp.date();

            if (  usrSession.StartTimestamp >= idxEntry.StartWaveformPacketTimestamp
                || sameDay
                || nextDay)
            {
                foundIdxEntry = &idxEntry;
            }
            else
                break;
        }

        // Use the IDX entry's exact start position as the crumb when it falls within
        // this session's OSCAR-day window.  The IDX records where the current session's
        // waveform data actually begins, allowing ReadWaveforms to start past any stale
        // circular-buffer data that precedes the session.  A guard is required because
        // the IDX matching loop may assign a next-day IDX entry (via the nextDay check)
        // whose start position lies outside this session's window; using that position
        // would cause ReadWaveforms to stop immediately on the EndTimestamp check.
        BmcWaveformCrumb chosenCrumb;
        if (foundIdxEntry) {
            const QDateTime& idxStart = foundIdxEntry->StartWaveformPacketTimestamp;
            if (idxStart >= usrSession.StartTimestamp && idxStart <= usrSession.EndTimestamp) {
                chosenCrumb.FileIndex  = foundIdxEntry->StartFileIndex;
                chosenCrumb.ByteOffset = static_cast<quint64>(foundIdxEntry->StartOffsetPacket) * 0x100;
                chosenCrumb.Filepath   = ChangeFileExtension(this->usrFilePath, foundIdxEntry->StartFileExtension());
                chosenCrumb.Timestamp  = idxStart;
            }
        }
        if (!chosenCrumb.Timestamp.isValid()) {
            // Fall back to the last crumb strictly before the session's noon start.
            for (const auto &crumb : this->WaveformCrumbs) {
                if (crumb.Timestamp < usrSession.StartTimestamp)
                    chosenCrumb = crumb;
                else
                    break;
            }
            // If no crumb precedes the session's noon start (e.g. the user went to bed
            // after noon on the same calendar day), fall back to the first crumb within
            // this OSCAR day (noon → next noon).
            if (!chosenCrumb.Timestamp.isValid()) {
                const QDateTime oscarDayEnd(usrSession.StartTimestamp.date().addDays(1), QTime(12, 0, 0));
                for (const auto &crumb : this->WaveformCrumbs) {
                    if (crumb.Timestamp >= usrSession.StartTimestamp &&
                        crumb.Timestamp < oscarDayEnd) {
                        chosenCrumb = crumb;
                        break;
                    }
                }
            }
        }
        // Sessions with no waveform crumb are still linked for EVT-only import.

        BmcDataLink link;
        link.UsrSession   = usrSession;
        link.WaveformCrumb= chosenCrumb;
        if (foundIdxEntry)
            link.IdxEntry = *foundIdxEntry;

        this->SessionLinks.append(link);
    }
}

