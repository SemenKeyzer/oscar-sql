/* Contec oximeter protocol over Bluetooth LE (CMS50 family, EMAY's Contec-made models)
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef VIATOMBLE_CONTEC_H
#define VIATOMBLE_CONTEC_H

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include "viatomble_downloaderbase.h"

namespace ViatomBle {

class Link;

/*! \brief Contec's Bluetooth LE protocol, worked out from Contec's Android app Health Aide
 *  3.5.8 (see Notes/Formats/Oximeters/CONTEC_BLE.md). Not yet tried on a device.
 *
 *  It runs on the service EMAY's EMO-80 uses (ff12: write ff01, notify ff02). A frame
 *  starts with its type, which has bit 7 set; every other byte has bit 7 clear. Where
 *  data needs 8 bits, the top bits travel in separate bytes. A command ends with a
 *  checksum: the sum of the bytes before it, AND 0x7F. Firmware with a protocol version
 *  above 13 wraps every command (F4) and reply (84) in AES-128-CTR.
 */
namespace Contec {

constexpr int ENCRYPTED_FROM_VERSION = 14;

//! bytes with its checksum appended.
QByteArray withChecksum(QByteArray bytes);
//! True if frame's last byte is the checksum of the bytes before it.
bool checksumOk(const QByteArray &frame);

QByteArray cmdDeviceId();          //!< 81 -> F1
QByteArray cmdVersion();           //!< 82 -> F2
QByteArray cmdSetTime(const QDateTime &localTime);   //!< 83 -> F3
QByteArray cmdAfterTime();         //!< 8F 04 00 -> FF
QByteArray cmdCapabilities();      //!< 9F -> EF
QByteArray cmdRecordingCount();    //!< 90 06 -> E0
QByteArray cmdStorageFormats();    //!< 8E 06 -> FE 06
QByteArray cmdNextRecording();     //!< 9C 01 -> EC
QByteArray cmdKeepAlive();         //!< 9A 1A: sent by Contec's software every 5 s while nothing else is
/*! 9D format kind user segment index: asks for one channel of a recording from packet
 *  index on. format 1, 3 or 4; kind 1 SpO2, 2 pulse, 3 perfusion index. */
QByteArray cmdData(int format, int kind, int user, int segment, int index);
//! 9D 02 kind user segment 00 00: stops a channel that is being sent.
QByteArray cmdStopData(int kind, int user, int segment);
// 9D 7F 7F 7F 7F 00 00 deletes the recordings on the device. OSCAR never sends it.

/*! Splits what arrives into frames by their type byte and known length. A byte with
 *  bit 7 set always starts a frame, so a short or unknown one ends where the next starts. */
class FrameSplitter
{
  public:
    QList<QByteArray> feed(const QByteArray &chunk);
    void clear() { m_buffer.clear(); }
    //! What is waiting for more bytes (e.g. an F2 whose length was misjudged).
    QByteArray pending() const { return m_buffer; }

  private:
    QByteArray m_buffer;
};

//! The length of the frame buffer starts with: 0 if more bytes are needed to tell,
//! -1 if the type is unknown (the frame then ends at the next type byte).
int frameLength(const QByteArray &buffer);

//! A recording's header (EC).
struct Recording
{
    int user = 0;
    int segment = 0;
    QDateTime start;         //!< local time
    int samples = 0;         //!< one SpO2 and one pulse value each, a second apart
    bool hasPi = false;
    bool last = false;       //!< no further recording after this one
    bool manual = false;     //!< the one recording of the oximeter's "Manual" record mode
};
bool parseRecording(const QByteArray &frame, Recording &rec);
//! The name a recording is listed and saved under, e.g. "CONTEC_20261201023000_0_1.spo2".
QString recordingName(const Recording &rec);

// "Manual" record mode: one recording, its header from A0 00 (D0), its data from
// A3 (SpO2, answered with D3 packets) and A2 (pulse, D2 packets), 27 samples a packet.
QByteArray cmdManualHeader();      //!< A0 00 -> D0
//! A3 / A2 00 index: asks for the Manual recording's SpO2 (kind 1) or pulse (kind 2).
QByteArray cmdManualData(int kind, int index);
// A1 deletes the Manual recording. OSCAR never sends it.
bool parseManualHeader(const QByteArray &frame, Recording &rec);
//! A Manual data packet's kind (1 SpO2, 2 pulse; 0 if it isn't one) and index.
int manualKind(const QByteArray &frame);
int manualIndex(const QByteArray &frame);
//! 27 samples: the first as it is, the rest as steps. No reading: 127 (SpO2), 255 (pulse).
QVector<int> decodeManual(const QByteArray &frame);

//! A data packet's (ED) format (1, 3, 4; 0x7F is the reply to a delete), kind and index.
int dataFormat(const QByteArray &frame);
int dataKind(const QByteArray &frame);
int dataIndex(const QByteArray &frame);
//! Format 1: 27 samples, the first as it is and the rest as 4-bit steps.
QVector<int> decodeFormat1(const QByteArray &frame, int protocolVersion);
//! Format 3: 21 samples as they are.
QVector<int> decodeFormat3(const QByteArray &frame);
//! Format 4: run-coded; the base value carries over from one packet to the next.
class RunDecoder
{
  public:
    void reset();
    void decode(const QByteArray &frame, QVector<int> &out);

  private:
    int m_base = 0;
    int m_highNibble = 0;
    bool m_pendingHigh = false;
};

// Encryption (protocol version 14 and later).
//! The 16 bytes the phone sends in the key exchange: the time, then the time again with bit 7 set.
QByteArray keyTimeBytes(const QDateTime &localTime);
//! F3 10 ...: the key exchange command for those 16 bytes (22 bytes; the app sends 18, then 4).
QByteArray cmdKeyExchange(const QByteArray &time16);
//! The 16 bytes in the device's answer (83), or empty if the frame is too short.
QByteArray keyReplyBytes(const QByteArray &frame);
//! The app's native getEncryptArray(): a key or IV from 16 bytes and the device ID (or the ID reversed).
QByteArray encryptArray(const QByteArray &data16, const QByteArray &id);
//! AES-128 in CTR mode (the same operation encrypts and decrypts).
QByteArray aesCtr(const QByteArray &data, const QByteArray &key, const QByteArray &iv);
//! F4 len ...: an encrypted command, with the counter bytes 00 01 02 the app always sends.
QByteArray wrapEncrypted(const QByteArray &cipher);
//! Takes an encrypted reply (84) apart into its data and three counter bytes.
bool unwrapEncrypted(const QByteArray &frame, QByteArray &cipher, QByteArray &counter);

} // namespace Contec

/*! \brief Lists and downloads the continuous recordings on a Contec Bluetooth LE oximeter.
 *
 *  Info: device ID (81), firmware and protocol version (82), the key exchange if the
 *  version asks for it, the clock (83, as the app does at this point, unless told not
 *  to), 8F 04, the capabilities (9F), the number of recordings (90 06), the storage
 *  formats (8E 06), then one header per recording (9C 01). A recording's channels are
 *  then asked for one at a time (9D) and arrive as a stream of numbered packets; a bad
 *  or missing one is asked for again. Recordings are saved as .spo2 files, as for the
 *  EMAY EMO-80. OSCAR never deletes recordings on the device.
 *
 *  The same protocol runs over the USB cable of Contec's Version 2 models (HID,
 *  28e9:028a; see ViatomBle::UsbLink), as Contec's PC software uses it: without the
 *  steps 8F 04, 90 06 and 8E 06, which only the phone app sends. Over either link, a
 *  step the oximeter doesn't know (it answers F0) is passed over. An oximeter set to
 *  record in "Manual" mode has one recording, with commands of its own (A0, A3, A2).
 */
class ContecDownloader : public DownloaderBase
{
    Q_OBJECT

  public:
    explicit ContecDownloader(Link *link, QObject *parent = nullptr);
    ~ContecDownloader() override;

    void setReplyTimeout(int ms) { m_replyTimeoutMs = ms; }
    void setMaxRetries(int retries) { m_maxRetries = retries; }
    //! The pauses the app makes: before the last 4 bytes of the key exchange, and after a stop.
    void setPauses(int keySplitMs, int resyncMs) { m_keySplitMs = keySplitMs; m_resyncMs = resyncMs; }
    //! Whether requestInfo() sets the clock where the app does (default: yes).
    void setClockDuringInfo(bool on) { m_clockDuringInfo = on; }
    //! The steps of Contec's PC software (for the USB cable) instead of the phone app's.
    void setCableSequence(bool on) { m_cableSequence = on; }
    //! How often the oximeter is told OSCAR is still there while nothing else is sent (0: never).
    void setKeepAlive(int ms) { m_keepAliveMs = ms; }

    bool isBusy() const override { return m_state != Idle; }
    void requestInfo() override;
    void setTime(const QDateTime &localTime) override;
    void download(const QStringList &files, const QString &folder, bool overwriteExisting) override;
    void cancel() override;

  private:
    enum State { Idle, WaitId, WaitVersion, WaitKey, WaitInfoTime, WaitAfterTime, WaitCapabilities,
                 WaitCount, WaitFormats, WaitHeader, WaitSetTime, WaitData, WaitManualHeader,
                 // The pause after a stop, in which nothing that arrives counts.
                 Resync };

    void onDataReceived(const QByteArray &chunk);
    void onTimeout();
    void onLinkLost(const QString &reason);
    void handle(const QByteArray &frame);
    void handleVersion(const QByteArray &frame);
    void handleData(const QByteArray &frame);
    void send(State state, const QByteArray &command);
    void sendLast();
    void startKeyExchange();
    void afterKeys();
    void finishInfo();
    void failInfo(const QString &reason);
    void startNextFile();
    void requestChannel();
    //! The request for the current channel from packet index on, in the recording's format.
    QByteArray dataRequest(int index) const;
    void requestHeaders();
    void keepAlive();
    void resyncChannel();
    void channelDone();
    void finishFile();
    void failFile(const QString &reason);

    Link *m_link;
    Contec::FrameSplitter m_rawSplitter;     // what the device sends
    Contec::FrameSplitter m_plainSplitter;   // the frames inside encrypted replies
    QTimer m_timer;
    /*! A CMS50 without a finger in it switches itself off within seconds. Contec's
     *  software keeps it awake with 9A 1A whenever it has nothing else to send, so OSCAR
     *  does too while the list of recordings is on screen and between recordings. */
    QTimer m_keepAliveTimer;
    int m_keepAliveMs = 3000;
    int m_replyTimeoutMs = 5000;
    int m_maxRetries = 2;
    int m_keySplitMs = 300;
    int m_resyncMs = 500;
    bool m_clockDuringInfo = true;
    bool m_cableSequence = false;
    State m_state = Idle;
    QByteArray m_lastCommand;
    int m_attempt = 0;
    int m_generation = 0;

    int m_protocolVersion = 0;
    QByteArray m_deviceId;
    bool m_encrypted = false;
    QByteArray m_txKey, m_txIv, m_rxKey, m_rxIv;
    QString m_clockResult;        // of the clock set during info: empty = set
    bool m_clockWasSet = false;
    int m_formats = 0;
    int m_expectedCount = 0;

    DeviceInfo m_info;
    QHash<QString, Contec::Recording> m_recordings;

    QStringList m_queue;
    QString m_folder;
    bool m_overwrite = false;
    bool m_cancelRequested = false;
    QString m_current;
    Contec::Recording m_currentRec;
    int m_format = 0;
    int m_kind = 0;
    int m_packet = 0;
    QVector<int> m_channel;
    QVector<int> m_spo2, m_pulse;
    Contec::RunDecoder m_runDecoder;
};

} // namespace ViatomBle

#endif // VIATOMBLE_CONTEC_H
