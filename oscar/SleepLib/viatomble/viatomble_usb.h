/* Viatom USB link
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef VIATOMBLE_USB_H
#define VIATOMBLE_USB_H

#include <atomic>

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include "viatomble_link.h"

class QThread;

namespace ViatomBle {

/*! \brief The USB cable of the SleepU (and, untested, the O2Ring).
 *
 *  The cable holds a WCH "HID To Serial" bridge (USB ID 1a86:e010). Serial data travels
 *  in 32-byte HID reports: a length byte, then up to 31 data bytes. Before any data, the
 *  bridge needs one output report sent as a control transfer (SET_REPORT), which sets
 *  up its serial side; Wellue's O2 Insight Pro sends the same bytes. Over the cable the
 *  device speaks the classic protocol (see ClassicUsbDialect).
 *
 *  Linux's HID driver sends output reports over the interrupt endpoint, which the bridge
 *  doesn't take as setup, so on Linux the link uses usbfs directly: it detaches the HID
 *  driver while connected and hands the interface back when closed. On Windows,
 *  HidD_SetOutputReport() sends the setup as a control transfer, so the link uses the
 *  HID driver.
 *
 *  On macOS the link uses IOKit's HID API for data. Like Linux's HID driver,
 *  IOHIDDeviceSetReport() sends output reports to a device that has an interrupt OUT
 *  endpoint, such as the WCH bridge, over that endpoint, so the bridge's setup goes
 *  separately, as a control transfer on the USB device's default pipe (IOUSBLib).
 */
namespace Usb {

constexpr quint16 VENDOR_ID = 0x1a86;
constexpr quint16 PRODUCT_ID = 0xe010;
constexpr int REPORT_SIZE = 32;

/*! The cables OSCAR knows. The first two carry Viatom's classic protocol in HID reports
 *  of a length byte and the data:
 *  - WchBridge: the SleepU's (and O2Ring S's) WCH "HID To Serial" bridge, 1a86:e010,
 *    32-byte reports; it needs a setup report first, and on Linux usbfs (see above).
 *  - Checkme: the Checkme O2 / O2 Max's own cable, a Nordic "Checkme O2" HID device,
 *    1915:f33d, 64-byte reports, no setup; its HID driver sends output reports as control
 *    transfers itself (the device has no OUT endpoint), so on Linux hidraw serves.
 *  - ContecHid: the USB cable of Contec's Version 2 oximeters (CMS50E/F, Pulox PO-400,
 *    Beurer PO 80, ...), a HID device, 28e9:028a, 64-byte reports that carry Contec's
 *    protocol as it is, with no length byte and zeros after the last command (see
 *    ContecDownloader); hidraw on Linux, no setup.
 */
enum class Cable { WchBridge, Checkme, ContecHid };
constexpr quint16 CHECKME_VENDOR_ID = 0x1915;
constexpr quint16 CHECKME_PRODUCT_ID = 0xf33d;
constexpr int CHECKME_REPORT_SIZE = 64;
inline int reportSize(Cable cable) { return cable == Cable::WchBridge ? REPORT_SIZE : CHECKME_REPORT_SIZE; }
//! True for a cable of a Viatom/Wellue oximeter, false for Contec's.
inline bool isViatom(Cable cable) { return cable != Cable::ContecHid; }
/*! The pause between the reports of one frame. A SleepU lost the rest of a frame sent
 *  as reports back to back (a frame longer than 31 bytes, such as setting the clock),
 *  then stopped answering until it was switched off; 20 ms apart, it took them. */
constexpr int REPORT_GAP_MS = 20;

//! A frame split into reports of reportSize bytes: length byte, data, zero padding.
QList<QByteArray> toReports(const QByteArray &frame, int reportSize = REPORT_SIZE);
//! The data carried by one report; empty if the length byte is out of range.
QByteArray fromReport(const QByteArray &report, int reportSize = REPORT_SIZE);
//! The same for a cable: Contec's reports are the data itself, padded with zeros.
QList<QByteArray> toReports(const QByteArray &frame, Cable cable);
QByteArray fromReport(const QByteArray &report, Cable cable);
//! The output report that sets up the bridge, as O2 Insight Pro sends it.
QByteArray bridgeSetupReport();

struct Port
{
    QString path;        //!< what UsbLink::open() takes
    QString location;    //!< e.g. "USB bus 3, port 7", for the device list
    bool accessible = false;
    Cable cable = Cable::WchBridge;
};

//! Whether this build of OSCAR can use the USB cable.
bool supported();
/*! The cables plugged in now, Viatom's and Contec's. If contecCable is given, it is set
 *  to whether a Contec Version 2 oximeter's cable is among them. */
constexpr quint16 CONTEC_HID_VENDOR_ID = 0x28e9;
constexpr quint16 CONTEC_HID_PRODUCT_ID = 0x028a;
QList<Port> findPorts(bool *contecCable = nullptr);
/*! The Contec RS01 sleep screen meter's HID interface, 28e9:01f3, if one is plugged in: it takes
 *  the same 64-byte reports as the Version 2 cable (Cable::ContecHid) and serves only to set the
 *  clock; the recordings are read from its disk. Never among findPorts(). */
constexpr quint16 CONTEC_RS01_PRODUCT_ID = 0x01f3;
QList<Port> findRs01Ports();
//! How to give OSCAR access to the cable, for when a port isn't accessible.
QString permissionHint();
/*! Linux: the udev rule that lets the logged-in user open the cable, and where OSCAR
 *  installs it. The .deb packages install the same rule; an AppImage can't. */
extern const char *const UDEV_RULE;
extern const char *const UDEV_RULE_FILE;
//! True if OSCAR can install the rule itself (Linux, with pkexec for the password prompt).
bool canInstallPermission();
/*! The program and arguments that install the rule as root, through the desktop's
 *  password prompt (pkexec), and apply it to a cable that is plugged in. */
QStringList installPermissionCommand();

} // namespace Usb

class UsbLink : public Link
{
    Q_OBJECT

  public:
    explicit UsbLink(QObject *parent = nullptr);
    ~UsbLink() override;

    //! Opens the port; answers with ready() or connectFailed().
    void open(const Usb::Port &port);
    //! The same for a WCH bridge cable at path.
    void open(const QString &path);

    void send(const QByteArray &frame) override;
    bool isReady() const override { return m_open; }
    void close() override;

  private:
    void fail(const QString &reason);
    void lose(const QString &reason);
    void readLoop();
    void startReader();
    //! Called from the reader thread.
    void deliver(const QByteArray &report);

    bool m_open = false;
    Usb::Cable m_cable = Usb::Cable::WchBridge;
    int m_reportSize = Usb::REPORT_SIZE;
    QThread *m_reader = nullptr;
    std::atomic<bool> m_stop { false };
#if defined(Q_OS_WIN)
    void *m_handle = nullptr;      //!< HANDLE of the HID device, opened for overlapped I/O
    int m_inputSize = 0;           //!< report ID byte + input report
    int m_outputSize = 0;          //!< report ID byte + output report
#elif defined(Q_OS_MACOS)
  public:
    //! Called by IOKit on the reader thread.
    void deliverReport(const QByteArray &report);
    void deviceRemoved();

  private:
    void *m_device = nullptr;      //!< IOHIDDeviceRef, open while the link is
    QByteArray m_inputBuffer;      //!< where IOKit puts each input report
#else
    int m_fd = -1;
    bool m_claimed = false;
    bool m_hidraw = false;   //!< a Checkme cable through /dev/hidraw, not usbfs
#endif
};

} // namespace ViatomBle

#endif // VIATOMBLE_USB_H
