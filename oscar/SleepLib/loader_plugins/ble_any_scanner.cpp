/* A Bluetooth search for any oximeter OSCAR can read
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "ble_any_scanner.h"

#include <QBluetoothDeviceDiscoveryAgent>

#include "ble_oximeter_kind.h"

BleAnyScanner::BleAnyScanner(QObject *parent)
    : QObject(parent)
{
    m_settle.setSingleShot(true);
    connect(&m_settle, &QTimer::timeout, this, &BleAnyScanner::finish);
}

void BleAnyScanner::start(int timeoutMs)
{
    m_contec = m_o2ring = false;
    m_running = true;
    m_settle.stop();
    if (!m_agent) {
        m_agent = new QBluetoothDeviceDiscoveryAgent(this);
        connect(m_agent, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this, &BleAnyScanner::consider);
        // Windows: the name often comes in a later update of the same device
        connect(m_agent, &QBluetoothDeviceDiscoveryAgent::deviceUpdated, this,
                [this](const QBluetoothDeviceInfo &info, QBluetoothDeviceInfo::Fields) { consider(info); });
        connect(m_agent, &QBluetoothDeviceDiscoveryAgent::finished, this, &BleAnyScanner::finish);
        connect(m_agent, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this,
                [this](QBluetoothDeviceDiscoveryAgent::Error error) {
            if (!m_running) return;   // the stopped search's late word: its page has moved on
            m_running = false;
            m_settle.stop();
            switch (error) {
            case QBluetoothDeviceDiscoveryAgent::PoweredOffError:
                emit failed(tr("Bluetooth is turned off on this computer."));
                break;
            case QBluetoothDeviceDiscoveryAgent::MissingPermissionsError:
                emit failed(tr("OSCAR isn't allowed to use Bluetooth. Allow it in System Settings > Privacy & Security > Bluetooth."));
                break;
            default:
                emit failed(m_agent->errorString());
                break;
            }
        });
    }
    m_agent->setLowEnergyDiscoveryTimeout(timeoutMs);
    m_agent->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
}

void BleAnyScanner::stop()
{
    m_running = false;
    m_settle.stop();
    if (m_agent && m_agent->isActive()) m_agent->stop();
}

void BleAnyScanner::consider(const QBluetoothDeviceInfo &info)
{
    const QBluetoothDeviceInfo::CoreConfigurations config = info.coreConfigurations();
    if (config != QBluetoothDeviceInfo::UnknownCoreConfiguration
        && !(config & QBluetoothDeviceInfo::LowEnergyCoreConfiguration)) return;   // classic only: the pages would not find it
    switch (bleOximeterKind(info.name())) {
    case BleOximeterKind::Contec: m_contec = true; break;
    case BleOximeterKind::O2Ring: m_o2ring = true; break;
    case BleOximeterKind::None: return;
    }
    if (!m_settle.isActive()) m_settle.start(2000);
}

void BleAnyScanner::finish()
{
    if (!m_running) return;   // once, whichever comes first
    m_running = false;
    m_settle.stop();
    if (m_agent && m_agent->isActive()) m_agent->stop();
    emit finished(m_contec, m_o2ring);
}
