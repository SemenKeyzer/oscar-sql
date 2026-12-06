/* Viatom BLE: reads what an unsupported oximeter offers, for the log
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef VIATOMBLE_PROBE_H
#define VIATOMBLE_PROBE_H

#include <QBluetoothDeviceInfo>
#include <QBluetoothUuid>
#include <QList>
#include <QLowEnergyController>
#include <QLowEnergyService>
#include <QObject>
#include <QTimer>

namespace ViatomBle {

/*! \brief Connects to a Bluetooth LE oximeter OSCAR can't download from yet and writes
 *  its services, characteristics and descriptors to the log, for the developers.
 *
 *  It only reads the device's GATT table: nothing is written to the device, no
 *  notifications are enabled, and no recording is touched. finished() always follows
 *  start(), at the latest after TIMEOUT_MS.
 */
class Probe : public QObject
{
    Q_OBJECT

  public:
    static const int TIMEOUT_MS = 30000;

    explicit Probe(QObject *parent = nullptr);
    ~Probe() override;

    void start(const QBluetoothDeviceInfo &info);
    //! Drops the connection without emitting finished().
    void stop();

  signals:
    //! problem is empty if every service could be read.
    void finished(int services, int characteristics, const QString &problem);

  private:
    void nextService();
    void logService(QLowEnergyService *service);
    void done(const QString &problem);

    QLowEnergyController *m_controller = nullptr;
    QLowEnergyService *m_service = nullptr;
    QList<QBluetoothUuid> m_todo;
    QTimer m_timer;
    int m_services = 0;
    int m_characteristics = 0;
    QString m_firstProblem;
    bool m_done = true;
};

} // namespace ViatomBle

#endif // VIATOMBLE_PROBE_H
