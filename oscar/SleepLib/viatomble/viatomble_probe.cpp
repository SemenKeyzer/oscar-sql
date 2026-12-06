/* Viatom BLE: reads what an unsupported oximeter offers, for the log
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include <QDebug>
#include <QLowEnergyCharacteristic>
#include <QLowEnergyDescriptor>

#include "viatomble_probe.h"

namespace ViatomBle {

Probe::Probe(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(TIMEOUT_MS);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        done(tr("The oximeter took too long to answer."));
    });
}

Probe::~Probe()
{
    stop();
}

void Probe::start(const QBluetoothDeviceInfo &info)
{
    stop();
    m_done = false;
    m_services = m_characteristics = 0;
    m_firstProblem.clear();
    m_todo.clear();
    qDebug().noquote() << "ViatomBle::Probe: reading the details of" << info.name()
                       << (info.address().isNull() ? info.deviceUuid().toString() : info.address().toString());

    m_controller = QLowEnergyController::createCentral(info, this);
    connect(m_controller, &QLowEnergyController::connected, this, [this]() {
        qDebug() << "ViatomBle::Probe: connected, MTU" << m_controller->mtu();
        m_controller->discoverServices();
    });
    connect(m_controller, &QLowEnergyController::discoveryFinished, this, [this]() {
        m_todo = m_controller->services();
        QStringList uuids;
        for (const QBluetoothUuid &uuid : std::as_const(m_todo)) {
            uuids << uuid.toString(QUuid::WithoutBraces);
        }
        qDebug().noquote() << "ViatomBle::Probe:" << m_todo.size() << "service(s):" << uuids.join(QLatin1Char(' '));
        nextService();
    });
    connect(m_controller, &QLowEnergyController::errorOccurred, this, [this](QLowEnergyController::Error error) {
        qWarning().noquote() << "ViatomBle::Probe: controller error" << int(error) << m_controller->errorString();
        done(tr("Bluetooth error: %1").arg(m_controller->errorString()));
    });
    connect(m_controller, &QLowEnergyController::disconnected, this, [this]() {
        done(tr("The oximeter disconnected."));
    });
    m_timer.start();
    m_controller->connectToDevice();
}

void Probe::stop()
{
    m_done = true;
    m_timer.stop();
    if (m_service) {
        m_service->disconnect(this);
        m_service->deleteLater();
        m_service = nullptr;
    }
    if (m_controller) {
        m_controller->disconnect(this);
        if (m_controller->state() != QLowEnergyController::UnconnectedState) {
            m_controller->disconnectFromDevice();
        }
        m_controller->deleteLater();
        m_controller = nullptr;
    }
}

void Probe::nextService()
{
    if (m_done) {
        return;
    }
    if (m_service) {
        m_service->disconnect(this);
        m_service->deleteLater();
        m_service = nullptr;
    }
    if (m_todo.isEmpty()) {
        done(m_firstProblem);
        return;
    }
    const QBluetoothUuid uuid = m_todo.takeFirst();
    QLowEnergyService *service = m_controller->createServiceObject(uuid, this);
    if (!service) {
        qWarning().noquote() << "ViatomBle::Probe: service" << uuid.toString(QUuid::WithoutBraces) << "could not be opened";
        QTimer::singleShot(0, this, &Probe::nextService);
        return;
    }
    m_service = service;
    // Queued, so a service is never deleted from inside its own signal.
    connect(service, &QLowEnergyService::stateChanged, this, [this, service](QLowEnergyService::ServiceState state) {
        if (service != m_service || state != QLowEnergyService::RemoteServiceDiscovered) {
            return;
        }
        logService(service);
        QTimer::singleShot(0, this, &Probe::nextService);
    });
    connect(service, &QLowEnergyService::errorOccurred, this, [this, service](QLowEnergyService::ServiceError error) {
        if (service != m_service) {
            return;
        }
        qWarning().noquote() << "ViatomBle::Probe: service" << service->serviceUuid().toString(QUuid::WithoutBraces)
                             << "error" << int(error);
        if (m_firstProblem.isEmpty()) {
            m_firstProblem = tr("One of its services could not be read (error %1).").arg(int(error));
        }
        QTimer::singleShot(0, this, &Probe::nextService);
    });
#if QT_VERSION >= QT_VERSION_CHECK(6, 2, 0) && !defined(Q_OS_MACOS)
    // As in Device: reading the values can fail on Windows, and on macOS only the full
    // discovery finds the descriptors.
    service->discoverDetails(QLowEnergyService::SkipValueDiscovery);
#else
    service->discoverDetails();
#endif
}

void Probe::logService(QLowEnergyService *service)
{
    m_services++;
    const auto characteristics = service->characteristics();
    qDebug().noquote() << "ViatomBle::Probe: service" << service->serviceUuid().toString(QUuid::WithoutBraces)
                       << (service->serviceName().isEmpty() ? QString() : "(" + service->serviceName() + ")")
                       << "-" << characteristics.size() << "characteristic(s)";
    for (const QLowEnergyCharacteristic &c : characteristics) {
        m_characteristics++;
        QStringList descriptors;
        const auto ds = c.descriptors();
        for (const QLowEnergyDescriptor &d : ds) {
            QString text = d.uuid().toString(QUuid::WithoutBraces);
            if (!d.value().isEmpty()) {
                text += QLatin1Char('=') + QString::fromLatin1(d.value().left(20).toHex());
            }
            descriptors << text;
        }
        // Property bits: 0x02 read, 0x04 write without response, 0x08 write, 0x10 notify, 0x20 indicate.
        qDebug().noquote() << QStringLiteral("ViatomBle::Probe:   characteristic %1 properties 0x%2%3 descriptors [ %4 ]")
                                  .arg(c.uuid().toString(QUuid::WithoutBraces))
                                  .arg(int(c.properties()), 2, 16, QLatin1Char('0'))
                                  .arg(c.value().isEmpty() ? QString()
                                                           : QStringLiteral(" value ") + QString::fromLatin1(c.value().left(20).toHex()))
                                  .arg(descriptors.join(QLatin1Char(' ')));
    }
}

void Probe::done(const QString &problem)
{
    if (m_done) {
        return;
    }
    const int services = m_services;
    const int characteristics = m_characteristics;
    qDebug().noquote() << "ViatomBle::Probe: finished:" << services << "service(s)," << characteristics
                       << "characteristic(s)" << (problem.isEmpty() ? QString() : "- " + problem);
    stop();
    emit finished(services, characteristics, problem);
}

} // namespace ViatomBle
