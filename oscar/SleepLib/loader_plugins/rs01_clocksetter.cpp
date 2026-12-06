/* Contec RS01 Clock Setter
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "rs01_clocksetter.h"

#include <QDebug>
#include "rs01_clock.h"
#include "SleepLib/viatomble/viatomble_link.h"
#include "SleepLib/viatomble/viatomble_usb.h"

using ViatomBle::Link;
using ViatomBle::UsbLink;
namespace Usb = ViatomBle::Usb;

namespace {

constexpr int kOpenMs = 3000;

// The start of a report, for the log: the command or reply and its parameters.
QString shown(const QByteArray &report)
{
    return QString::fromLatin1(report.left(12).toHex(' '));
}

} // namespace

RS01ClockSetter::RS01ClockSetter(QObject *parent)
    : QObject(parent)
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, &RS01ClockSetter::onTimeout);
}

RS01ClockSetter::RS01ClockSetter(Link *link, QObject *parent)
    : RS01ClockSetter(parent)
{
    m_ownLink = false;
    attach(link);
}

bool RS01ClockSetter::available()
{
    return Usb::supported();
}

void RS01ClockSetter::attach(Link *link)
{
    m_link = link;
    connect(link, &Link::ready, this, &RS01ClockSetter::onReady);
    connect(link, &Link::dataReceived, this, &RS01ClockSetter::onData);
    connect(link, &Link::connectFailed, this, [this](const QString &reason) {
        qWarning().noquote() << "RS01 clock: could not open the device:" << reason;
        if (m_state != State::Idle) finish(Error::CannotOpen);
    });
    connect(link, &Link::linkLost, this, [this](const QString &reason) {
        qWarning().noquote() << "RS01 clock: the device went away:" << reason;
        if (m_state != State::Idle) finish(Error::NoReply);
    });
}

void RS01ClockSetter::start()
{
    if (isBusy()) return;
    m_otherReply = false;
    m_when = QDateTime();
    if (rs01ClockCommand(QDateTime::currentDateTime()).isEmpty()) {   // the computer's date
        finish(Error::BadTime);
        return;
    }
    if (!m_ownLink) {
        m_state = State::Opening;
        onReady();
        return;
    }
    if (!available()) {
        finish(Error::NotAvailable);
        return;
    }
    const QList<Usb::Port> ports = Usb::findRs01Ports();
    if (ports.isEmpty()) {
        finish(Error::NotFound);
        return;
    }
    const Usb::Port port = ports.first();
    qDebug().noquote() << "RS01 clock: device at" << port.path << (port.accessible ? "" : "(no permission)");
    if (!port.accessible) {
        finish(Error::NoPermission);
        return;
    }
    m_usb = new UsbLink(this);
    attach(m_usb);
    m_state = State::Opening;
    m_timeout.start(kOpenMs);
    m_usb->open(port);
}

void RS01ClockSetter::onReady()
{
    if (m_state != State::Opening) return;
    m_state = State::Identify;
    const QByteArray command = rs01IdentifyCommand();
    qDebug().noquote() << "RS01 clock: sent" << shown(command);
    m_timeout.start(m_replyMs);
    m_link->send(command);
}

void RS01ClockSetter::onData(const QByteArray &chunk)
{
    if (m_state != State::Identify && m_state != State::Clock) return;
    qDebug().noquote() << "RS01 clock: received" << shown(chunk);
    if (m_state == State::Identify) {
        if (!rs01IsIdentifyReply(chunk)) {
            m_otherReply = true;   // wait on: only an RS01 is given the time
            return;
        }
        // the time as close as can be to its sending
        m_when = rs01ClockTime(QDateTime::currentDateTime());
        const QByteArray command = rs01ClockCommand(m_when);
        if (command.isEmpty()) {
            finish(Error::BadTime);
            return;
        }
        m_state = State::Clock;
        m_otherReply = false;
        qDebug().noquote() << "RS01 clock: sent" << shown(command);
        m_timeout.start(m_replyMs);
        m_link->send(command);
        return;
    }
    if (rs01IsClockReply(chunk)) {
        finish(Error::None);
    } else {
        m_otherReply = true;
    }
}

void RS01ClockSetter::onTimeout()
{
    switch (m_state) {
    case State::Idle: break;
    case State::Opening: finish(Error::CannotOpen); break;
    case State::Identify: finish(m_otherReply ? Error::NotRS01 : Error::NoReply); break;
    case State::Clock: finish(m_otherReply ? Error::BadReply : Error::NoReply); break;
    }
}

void RS01ClockSetter::finish(Error error)
{
    m_timeout.stop();
    m_state = State::Idle;
    if (m_usb) {
        m_usb->disconnect(this);
        m_usb->close();
        m_usb->deleteLater();
        m_usb = nullptr;
        m_link = nullptr;
    }
    if (error == Error::None) {
        qDebug().noquote() << "RS01 clock: set to" << m_when.toString(Qt::ISODate);
    } else {
        qWarning().noquote() << "RS01 clock: not set:" << errorText(error);
    }
    emit finished(error == Error::None, m_when, error);
}

QString RS01ClockSetter::errorText(Error error)
{
    switch (error) {
    case Error::None: return QString();
    case Error::NotAvailable: return tr("setting the clock is not available on this system");
    case Error::NotFound: return tr("the RS01 was not found on USB (switch it on before plugging in the cable)");
    case Error::NoPermission: return tr("OSCAR needs your permission to use the RS01's USB connection");
    case Error::CannotOpen: return tr("the RS01 could not be opened (another program may be using it)");
    case Error::NotRS01: return tr("the device did not answer as an RS01");
    case Error::NoReply: return tr("the RS01 did not answer");
    case Error::BadReply: return tr("the RS01 did not confirm the new time");
    case Error::BadTime: return tr("the computer's date is outside the years the RS01 keeps (2000–2127)");
    }
    return QString();
}
