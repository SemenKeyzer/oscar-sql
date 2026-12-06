/* Contec RS01 Clock Setter
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef RS01_CLOCKSETTER_H
#define RS01_CLOCKSETTER_H

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QTimer>

namespace ViatomBle {
class Link;
class UsbLink;
}

/*! \class RS01ClockSetter
    \brief Sets the clock of a Contec RS01 over its USB HID interface (28e9:01f3), with OSCAR's own
    USB code (ViatomBle::UsbLink), so on Linux, Windows and macOS alike. It asks the device what it
    is, and only an RS01 is then given the computer's time (see rs01_clock.h for the two commands).
    Nothing else is sent; the recordings are not touched. */
class RS01ClockSetter : public QObject
{
    Q_OBJECT
public:
    enum class Error { None, NotAvailable, NotFound, NoPermission, CannotOpen, NotRS01, NoReply, BadReply, BadTime };

    explicit RS01ClockSetter(QObject *parent = nullptr);
    //! For the unit tests: talks over \a link (not owned, already open) in place of the USB device.
    RS01ClockSetter(ViatomBle::Link *link, QObject *parent);

    //! This build of OSCAR can use the RS01's USB interface.
    static bool available();
    //! Finds the RS01, asks what it is and sets its clock; answers with finished(). Nothing if busy.
    void start();
    bool isBusy() const { return m_state != State::Idle; }
    //! How long the device has to answer each command, in ms (1000).
    void setReplyTimeout(int ms) { m_replyMs = ms; }
    static QString errorText(Error error);

signals:
    //! \a ok: the device confirmed the time \a setTo. Otherwise \a error says why not.
    void finished(bool ok, const QDateTime &setTo, RS01ClockSetter::Error error);

private:
    enum class State { Idle, Opening, Identify, Clock };
    void attach(ViatomBle::Link *link);
    void onReady();
    void onData(const QByteArray &chunk);
    void onTimeout();
    void finish(Error error);

    ViatomBle::Link *m_link = nullptr;
    ViatomBle::UsbLink *m_usb = nullptr;   //!< the link when it is the USB device, made for each start()
    bool m_ownLink = true;
    State m_state = State::Idle;
    QTimer m_timeout;
    int m_replyMs = 1000;
    bool m_otherReply = false;             //!< the device said something, but not what was asked
    QDateTime m_when;
};

Q_DECLARE_METATYPE(RS01ClockSetter::Error)

#endif // RS01_CLOCKSETTER_H
