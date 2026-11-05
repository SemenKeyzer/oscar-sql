/* A Bluetooth search for any oximeter OSCAR can read
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef BLE_ANY_SCANNER_H
#define BLE_ANY_SCANNER_H

#include <QBluetoothDeviceInfo>
#include <QObject>
#include <QTimer>

class QBluetoothDeviceDiscoveryAgent;

//! Says which kinds of oximeter are around, shortly after the first one shows; the kind's own page
//! then does its own search and goes on from there.
class BleAnyScanner : public QObject
{
    Q_OBJECT
  public:
    explicit BleAnyScanner(QObject *parent = nullptr);
    void start(int timeoutMs = 15000);
    void stop();

  signals:
    void finished(bool contec, bool o2ring);
    void failed(const QString &message);

  private:
    void consider(const QBluetoothDeviceInfo &info);
    void finish();

    QBluetoothDeviceDiscoveryAgent *m_agent = nullptr;
    QTimer m_settle;   //!< a moment after the first find, for a second kind to show
    bool m_contec = false;
    bool m_o2ring = false;
    bool m_running = false;
};

#endif // BLE_ANY_SCANNER_H
