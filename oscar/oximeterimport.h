/* Oximeter Import Wizard Header
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef OXIMETERIMPORT_H
#define OXIMETERIMPORT_H

#include <QDialog>

#include "Graphs/gGraphView.h"
#include "Graphs/gLineChart.h"
#include "SleepLib/serialoximeter.h"
#include "sessionbar.h"

namespace Ui {
class OximeterImport;
}

enum OximeterImportMode {
    IM_UNDEFINED = 0, IM_LIVE, IM_RECORDING, IM_FILE
};

class BluetoothOximeterPage;
class O2RingPage;
class QPushButton;

class OximeterImport : public QDialog
{
    Q_OBJECT

public:
    explicit OximeterImport(QWidget *parent = 0);
    //! Straight to the RS01 sleep screener's page (Data → Import).
    void openRS01();
    //! The words beside the start page's buttons.
    static QString startPageInfo();
    ~OximeterImport();


private slots:
    void on_nextButton_clicked();

    void on_directImportButton_clicked();

    void doUpdateProgress(int, int);
    void on_fileImportButton_clicked();

    void on_liveImportButton_clicked();

    void on_retryButton_clicked();

    void on_stopButton_clicked();

    void on_calendarWidget_clicked(const QDate &date);

    void on_calendarWidget_selectionChanged();

    void onSessionSelected(Session * session);

    void on_sessionBackButton_clicked();

    void on_sessionForwardButton_clicked();

    void on_radioSyncCPAP_clicked();

    void on_radioSyncOximeter_clicked();

    void on_cancelButton_clicked();

    void on_showLiveGraphs_clicked(bool checked);

    void on_skipWelcomeCheckbox_clicked(bool checked);

    void on_informationButton_clicked();
    void onBleSearchFinished(bool contec, bool o2ring);
    void onContecImportClicked(int scanMs = 15000);

    void on_syncButton_clicked();

    void on_saveButton_clicked();

    void chooseSession();

    void on_chooseSessionButton_clicked();
    void onBluetoothImportClicked();
    void onO2RingImportClicked(int scanMs = 15000);
    void onRS01ImportClicked();
    void onBluetoothFinished(bool importedSomething);
    void onBluetoothEnded(bool canRetry);

    void on_oximeterType_currentIndexChanged(int index);

    void on_cms50CheckName_clicked(bool checked);

    void on_cms50SyncTime_clicked(bool checked);

    void on_cms50DeviceName_textEdited(const QString &arg1);

    void on_textBrowser_anchorClicked(const QUrl &arg1);

protected slots:
    void on_updatePlethy(QByteArray plethy);
    void finishedRecording();
    void finishedImport(SerialOximeter*);
    void updateLiveDisplay();

protected:
    SerialOximeter * detectOximeter();
    void updateStatus(QString msg);
    void doImport();
    void setInformation();

private:
    Ui::OximeterImport *ui;
    SerialOximeter * oximodule;
    gGraphView * liveView;
    gGraph * plethyGraph;
    Session * session;
    Day * dummyday;
    gLineChart * plethyChart;
    SessionBar * sessbar;
    EventList * ELplethy;
    qint64 start_ti, ti;
    QTimer updateTimer;
    OximeterImportMode importMode;

    int pulse;
    int spo2;

    bool selecting_session;
    QList<int> chosen_sessions;
    BluetoothOximeterPage *m_btPage = nullptr;
    class BleAnyScanner *m_bleScanner = nullptr;
    QWidget *m_bleSearchPage = nullptr;
    class QLabel *m_bleSearchStatus = nullptr;
    QPushButton *m_bleChooseContec = nullptr;
    QPushButton *m_bleChooseRing = nullptr;
    class QLabel *m_startInfo = nullptr;
    class QHBoxLayout *m_startHalves = nullptr;
    //! The kind's own search after the joint one saw the device: a short one
    static constexpr int kRescanMs = 6000;
    O2RingPage *m_o2ringPage = nullptr;
    class RS01Page *m_rs01Page = nullptr;
    QWidget *m_cablePage = nullptr;   //!< the CMS50 cable's model, settings and its two imports
    QPushButton *m_btRetryButton = nullptr;
    QPushButton *m_btDoneButton = nullptr;
};

#endif // OXIMETERIMPORT_H
