/* Contec RS01 Import Page Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef RS01PAGE_H
#define RS01PAGE_H

#include <QDateTime>
#include <QTimer>
#include <QWidget>

class QLabel;
class QPushButton;
class QTreeWidget;
class RS01ClockSetter;

/*! \class RS01Page
    \brief Oximeter wizard page for the Contec RS01 sleep screener: finds its USB disk ("SLEEP
    METER") or takes a folder with a copy, lists the recordings (new ones ticked, those in OSCAR
    marked) and imports the ticked ones. Only reads the device's disk; its clock is set when the
    user asks (RS01ClockSetter). The wizard's footer has the buttons: it asks canImport() and
    calls importChosen(). */
class RS01Page : public QWidget
{
    Q_OBJECT
public:
    explicit RS01Page(QWidget *parent = nullptr);

    //! Looks for the device and lists its recordings; keeps looking until it is plugged in
    //! or a folder is chosen.
    void start();
    //! Lists the recordings under \a root.
    void listRecordings(const QString &root);
    /*! The RS01's disk, if one is mounted: the volume named "SLEEP METER", or else a FAT volume
        that holds recording folders (a reformatted card loses the name). Empty when there is none. */
    static QString findDevice();
    //! What the clock line says after an attempt: the time it was set to, or why it was not.
    static QString clockText(bool ok, const QDateTime &when, const QString &error);
    //! What to tell when the device's volume at \a mountPoint (\a device) is mounted writable.
    static QString writableWarning(const QString &mountPoint, const QString &device);

    //! A recording is ticked and no import is running.
    bool canImport() const;
    //! Imports the ticked recordings; the list says how each one went.
    void importChosen();
    //! Recordings imported, and recordings that failed, since start().
    int importedCount() const { return m_imported; }
    int failedCount() const { return m_failed; }
    bool importedAny() const { return m_imported > 0; }

signals:
    //! What canImport() answers may have changed.
    void selectionChanged();
    //! An import started (true) or ended: the wizard keeps its buttons off meanwhile.
    void busyChanged(bool busy);

protected:
    void hideEvent(QHideEvent *event) override;

private:
    void chooseFolder();
    bool showDevice();
    void setDeviceClock();
    void installPermission();

    QLabel *m_status = nullptr;
    QLabel *m_warning = nullptr;
    QTreeWidget *m_list = nullptr;
    QPushButton *m_folderButton = nullptr;
    QPushButton *m_clockButton = nullptr;
    QPushButton *m_permissionButton = nullptr;   //!< Linux: lets OSCAR use the RS01's USB connection
    QLabel *m_clock = nullptr;                   //!< how setting the clock went
    RS01ClockSetter *m_clockSetter = nullptr;
    QTimer m_searchTimer;      //!< looks for the device's disk while none is listed
    int m_imported = 0;
    int m_failed = 0;
    bool m_busy = false;
};

#endif // RS01PAGE_H
