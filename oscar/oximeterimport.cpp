/* Oximeter Import Wizard Implementation
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#define TEST_MACROS_ENABLEDoff
#include <test_macros.h>

#include <QThread>
#include <QTimeZone>
#include <QMessageBox>
#include <QFileDialog>
#include <QStandardPaths>
#include <QDesktopServices>
#include <QElapsedTimer>

#include "Graphs/gYAxis.h"
#include "Graphs/gXAxis.h"

#include "oximeterimport.h"
#include "rs01page.h"
#ifdef HAVE_BLUETOOTH
#include "SleepLib/loader_plugins/ble_any_scanner.h"
#endif
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include "helpstrip.h"
#include "helptips.h"
#include "translation.h"
#include "ui_oximeterimport.h"
#include "SleepLib/calcs.h"
#include "SleepLib/oximetry_session_builder.h"
#ifdef HAVE_BLUETOOTH
#include "bluetoothoximeterpage.h"
#include "o2ringpage.h"
#endif
#include "mainwindow.h"

extern MainWindow * mainwin;

#include "SleepLib/loader_plugins/cms50_loader.h"
#include "SleepLib/loader_plugins/cms50f37_loader.h"
#include "SleepLib/loader_plugins/md300w1_loader.h"

Qt::DayOfWeek firstDayOfWeekFromLocale();
QList<SerialOximeter *> GetOxiLoaders();

OximeterImport::OximeterImport(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::OximeterImport)
{
    ui->setupUi(this);
    setWindowTitle(tr("Oximeter Import Wizard"));
    this->setWindowFlags(this->windowFlags() & ~Qt::WindowContextHelpButtonHint);

    // Force light appearance throughout the wizard in system dark mode.
    // The 'frame' left-panel has its own gradient stylesheet and is unaffected.
    // All other containers (stackedWidget, its 6 pages, group boxes, frames) need
    // explicit backgrounds because QPalette changes are ignored by native renderers.
    // A palette set here would not help either: widgets under a style sheet take the
    // application's palette, not their parent's, so whatever a style would paint from the
    // palette (check box and radio button indicators, the calendar's day names) is styled
    // here too.
    setStyleSheet(
        // --- Container backgrounds ---
        "QDialog                { background-color: #f0f0f0; }"
        "QStackedWidget         { background-color: #f0f0f0; }"
        "#welcomePage, #importSelectionPage, #directImportPage,"
        "#liveImportPage, #chooseSessionPage, #syncPage { background-color: #f0f0f0; }"
        "#liveViewFrame, #frame_3 { background-color: #f0f0f0; }"
        "QGroupBox { background-color: #f0f0f0; color: black;"
        "    border: 1px solid #c0c0c0; border-radius: 4px; margin-top: 8px; }"
        "QGroupBox::title { color: black; subcontrol-origin: margin; left: 8px; }"
        // --- Text ---
        "QLabel      { color: black; }"
        "QTextBrowser { color: black; background-color: white; }"
        // --- Buttons ---
        "QPushButton { color: black; background-color: #f0f0f0;"
        "    border: 1px solid #adadad; border-radius: 3px; padding: 3px 8px; }"
        "QPushButton:hover    { background-color: #e5f1fb; border-color: #0078d7; }"
        "QPushButton:pressed  { background-color: #cce4f7; border-color: #0078d7; }"
        "QPushButton:disabled { color: #a0a0a0; border-color: #d0d0d0; }"
        // --- Other input controls ---
        "QCheckBox   { color: black; }"
        "QRadioButton { color: black; }"
        "QCheckBox::indicator, QRadioButton::indicator { width: 13px; height: 13px;"
        "    border: 1px solid #808080; background-color: white; }"
        "QCheckBox::indicator { border-radius: 2px; }"
        "QRadioButton::indicator { border-radius: 7px; }"
        "QCheckBox::indicator:hover, QRadioButton::indicator:hover { border-color: #0078d7; }"
        "QCheckBox::indicator:checked { background-color: #3a7fc2; border-color: #3a7fc2;"
        "    image: url(:/icons/white_tick.png); }"
        "QRadioButton::indicator:checked { border-color: #3a7fc2; background: qradialgradient("
        "    cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5, stop:0 #3a7fc2, stop:0.5 #3a7fc2, stop:0.6 white, stop:1 white); }"
        "QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { background-color: #e8e8e8; border-color: #c0c0c0; }"
        "QCheckBox::indicator:checked:disabled { background-color: #a0b8d0; }"
        "QComboBox   { color: black; background-color: white; border: 1px solid #adadad; border-radius: 2px; }"
        "QSpinBox    { color: black; background-color: white; border: 1px solid #adadad; }"
        "QTimeEdit   { color: black; background-color: white; border: 1px solid #adadad; }"
        "QDateTimeEdit#dateTimeEdit { color: black; background-color: white; }"   // keeps its arrows
        "QLineEdit   { color: black; background-color: white; border: 1px solid #adadad; }"
        "QListWidget { color: black; background-color: white; }"
        "QTreeWidget { color: black; background-color: white; }"
        "QTableWidget { color: black; background-color: white; gridline-color: #d0d0d0; }"
        "QHeaderView::section { color: black; background-color: #e8e8e8; border: none;"
        "    border-right: 1px solid #c0c0c0; border-bottom: 1px solid #c0c0c0; padding: 2px 4px; }"
        "QProgressBar { color: black; background-color: white; border: 1px solid #adadad;"
        "    border-radius: 3px; text-align: center; }"
        "QProgressBar::chunk { background-color: #3a7fc2; border-radius: 2px; }"
        // --- Calendar widget internals ---
        "#qt_calendar_monthbutton { color: black; }"
        "#qt_calendar_yearbutton  { color: black; }"
        "QCalendarWidget QWidget#qt_calendar_navigationbar { background-color: #e0e0e0; }"
        "QCalendarWidget QAbstractItemView:enabled { background-color: white; color: black;"
        "    alternate-background-color: #e8e8e8;"   // the day names
        "    selection-background-color: #3a7fc2; selection-color: white; }"
        "QCalendarWidget QAbstractItemView:disabled { color: #808080; }"
        "QCalendarWidget QHeaderView::section { background-color: #e0e0e0; color: black; }"
    );
    ui->stackedWidget->setCurrentIndex(0);
    ui->retryButton->setVisible(false);
    ui->stopButton->setVisible(false);
    ui->saveButton->setVisible(false);
    ui->syncButton->setVisible(false);
    ui->chooseSessionButton->setVisible(false);

    oximodule = nullptr;
    importMode = IM_UNDEFINED;

    liveView = new gGraphView(this);
    liveView->setVisible(false);
    liveView->setShowAuthorMessage(false);
    QVBoxLayout * lvlayout = new QVBoxLayout;
    lvlayout->setContentsMargins(0, 0, 0, 0);
    lvlayout->addWidget(liveView);
    ui->liveViewFrame->setLayout(lvlayout);

    plethyGraph = new gGraph("Plethy", liveView, STR_TR_Plethy, STR_UNIT_Hz);
    plethyGraph->AddLayer(new gYAxis(), LayerLeft, gYAxis::Margin);
    plethyGraph->AddLayer(new gXAxis(), LayerBottom, 0, 20);
    plethyGraph->AddLayer(plethyChart = new gLineChart(OXI_Plethy));
    plethyGraph->setVisible(true);
    plethyGraph->setRecMinY(0);
    plethyGraph->setRecMaxY(128);

    ui->calendarWidget->setFirstDayOfWeek(Qt::Sunday);
    QTextCharFormat format = ui->calendarWidget->weekdayTextFormat(Qt::Saturday);
    format.setForeground(QBrush(Qt::black, Qt::SolidPattern));
    ui->calendarWidget->setWeekdayTextFormat(Qt::Saturday, format);
    ui->calendarWidget->setWeekdayTextFormat(Qt::Sunday, format);
    ui->calendarWidget->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    Qt::DayOfWeek dow=firstDayOfWeekFromLocale();
    ui->calendarWidget->setFirstDayOfWeek(dow);

    ui->dateTimeEdit->setMinimumHeight(ui->dateTimeEdit->height() + 10);
    ui->syncCPAPGroup->setVisible(false);

    QVBoxLayout * layout = new QVBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    ui->sessBarFrame->setLayout(layout);
    sessbar = new SessionBar(this);
    sessbar->setSelectMode(true);
    sessbar->setMouseTracking(true);
    sessbar->setMinimumHeight(40);
    connect(sessbar, SIGNAL(sessionClicked(Session*)), this, SLOT(onSessionSelected(Session*)));
    layout->addWidget(sessbar, 1);

    dummyday = nullptr;
    session = nullptr;
    ELplethy = nullptr;

    pulse = spo2 = -1;


    ui->stackedWidget->setCurrentWidget(ui->importSelectionPage);
    ui->nextButton->setVisible(false);

    ui->dateTimeEdit->setMinimumHeight(ui->dateTimeEdit->height()+10);
    setInformation();

    ui->cms50DeviceName->setText(p_profile->oxi->defaultDevice());
    int oxitype = p_profile->oxi->oximeterType();
    ui->oximeterType->setCurrentIndex(oxitype);
    on_oximeterType_currentIndexChanged(oxitype);
    ui->cms50DeviceName->setEnabled(false);
    ui->cms50SyncTime->setChecked(p_profile->oxi->syncOximeterClock());
#ifdef HAVE_BLUETOOTH
    m_btPage = new BluetoothOximeterPage(this);
    ui->stackedWidget->addWidget(m_btPage);
    connect(m_btPage, &BluetoothOximeterPage::ended, this, &OximeterImport::onBluetoothEnded);
    m_o2ringPage = new O2RingPage(this);
    ui->stackedWidget->addWidget(m_o2ringPage);
    connect(m_o2ringPage, &O2RingPage::ended, this, &OximeterImport::onBluetoothEnded);
    // Retry and Done live in the wizard's own button row, sized like its other buttons.
    m_btRetryButton = new QPushButton(tr("Retry"), ui->frame_2);
    m_btRetryButton->setObjectName(QStringLiteral("bluetoothRetryButton"));
    m_btDoneButton = new QPushButton(tr("Done"), ui->frame_2);
    m_btDoneButton->setObjectName(QStringLiteral("bluetoothDoneButton"));
    for (QPushButton *b : { m_btRetryButton, m_btDoneButton }) {
        b->setMinimumWidth(ui->cancelButton->minimumWidth());
        b->setSizePolicy(ui->cancelButton->sizePolicy());
        b->hide();
        ui->buttonLayout->addWidget(b);
    }
    // Retry and Done serve whichever Bluetooth page is showing
    connect(m_btRetryButton, &QPushButton::clicked, this, [this]() {
        if (ui->stackedWidget->currentWidget() == m_o2ringPage) onO2RingImportClicked();
        else if (ui->stackedWidget->currentWidget() == m_btPage) onContecImportClicked();
        else onBluetoothImportClicked();
    });
    connect(m_btDoneButton, &QPushButton::clicked, this, [this]() {
        onBluetoothFinished(ui->stackedWidget->currentWidget() == m_o2ringPage ? m_o2ringPage->importedAny()
                                                                               : m_btPage->importedAny());
    });
    auto *btButton = new QPushButton(tr("Oximeter over Bluetooth") + QLatin1Char('\n') + tr("(Contec CMS50FW, CMS50D-BT...; Wellue O2Ring)"),
                                     ui->importSelectionPage);
    btButton->setObjectName(QStringLiteral("bluetoothImportButton"));
    // Dressed like the other import buttons: the oximeter picture, here with a Bluetooth badge.
    btButton->setIcon(QIcon(QPixmap::fromImage(
        BluetoothOximeterPage::badgedIcon(QImage(QStringLiteral(":/icons/oximeter.png")), 128))));
    btButton->setIconSize(ui->directImportButton->iconSize());
    btButton->setSizePolicy(ui->directImportButton->sizePolicy());
    btButton->setMinimumHeight(ui->directImportButton->minimumHeight());
    btButton->setAutoDefault(false);
    btButton->setToolTip(tr("Turn on Bluetooth in the oximeter's menu, wear the ring so that it wakes up, and close the phone app first. OSCAR finds what is there."));
    ui->verticalLayout_6->insertWidget(ui->verticalLayout_6->indexOf(ui->directImportButton), btButton);
    connect(btButton, &QPushButton::clicked, this, &OximeterImport::onBluetoothImportClicked);
    // the search for any of them, and the choice if both kinds are around
    m_bleSearchPage = new QWidget(this);
    m_bleSearchPage->setObjectName(QStringLiteral("bleSearchPage"));
    auto *search = new QVBoxLayout(m_bleSearchPage);
    m_bleSearchStatus = new QLabel(m_bleSearchPage);
    m_bleSearchStatus->setWordWrap(true);
    search->addWidget(m_bleSearchStatus);
    m_bleChooseContec = new QPushButton(tr("Contec oximeter"), m_bleSearchPage);
    m_bleChooseContec->setObjectName(QStringLiteral("bleChooseContec"));
    m_bleChooseRing = new QPushButton(tr("O2Ring"), m_bleSearchPage);
    m_bleChooseRing->setObjectName(QStringLiteral("bleChooseRing"));
    for (QPushButton *b : { m_bleChooseContec, m_bleChooseRing }) {
        b->setAutoDefault(false);
        search->addWidget(b);
    }
    search->addStretch(1);
    ui->stackedWidget->addWidget(m_bleSearchPage);
    connect(m_bleChooseContec, &QPushButton::clicked, this, [this]() { onContecImportClicked(kRescanMs); });
    connect(m_bleChooseRing, &QPushButton::clicked, this, [this]() { onO2RingImportClicked(kRescanMs); });
    m_bleScanner = new BleAnyScanner(this);
    connect(m_bleScanner, &BleAnyScanner::finished, this, &OximeterImport::onBleSearchFinished);
    connect(m_bleScanner, &BleAnyScanner::failed, this, [this](const QString &message) {
        m_bleSearchStatus->setText(message);
        m_btRetryButton->show();
    });
#endif

    // Contec RS01 sleep screener: its USB disk, read only (no Bluetooth needed)
    m_rs01Page = new RS01Page(this);
    ui->stackedWidget->addWidget(m_rs01Page);
    connect(m_rs01Page, &RS01Page::finished, this, &OximeterImport::onBluetoothFinished);
    connect(m_rs01Page, &RS01Page::busyChanged, this, [this](bool busy) { ui->cancelButton->setEnabled(!busy); });

    // The start page by device (owner 2026-10-21): the cable's model and settings applied to every
    // button above them; they now have a page of their own, with the cable's two imports
    {
        m_cablePage = new QWidget(this);
        m_cablePage->setObjectName(QStringLiteral("cablePage"));
        auto *cable = new QVBoxLayout(m_cablePage);
        auto *title = new QLabel(QStringLiteral("<h3>%1</h3>").arg(tr("Contec CMS50 over a USB cable").toHtmlEscaped()), m_cablePage);
        cable->addWidget(title);
        ui->verticalLayout_6->removeItem(ui->horizontalLayout_4);   // "Select your oximeter" and the model list
        cable->addLayout(ui->horizontalLayout_4);
        for (QWidget *w : std::initializer_list<QWidget *> { ui->oldCMS50specific, ui->newCMS50settingsPanel,
                                                              ui->directImportButton, ui->liveImportButton }) {
            ui->verticalLayout_6->removeWidget(w);
            cable->addWidget(w);
        }
        cable->addStretch(1);
        auto *back = new QPushButton(tr("Back"), m_cablePage);
        back->setObjectName(QStringLiteral("cableBackButton"));
        auto *row = new QHBoxLayout;
        row->addWidget(back);
        row->addStretch(1);
        cable->addLayout(row);
        ui->stackedWidget->addWidget(m_cablePage);
        connect(back, &QPushButton::clicked, this, [this]() { ui->stackedWidget->setCurrentWidget(ui->importSelectionPage); });

        auto *cableButton = new QPushButton(tr("Contec CMS50 over a USB cable") + QLatin1Char('\n') + tr("(recordings, or connected all night)"), ui->importSelectionPage);
        cableButton->setObjectName(QStringLiteral("cableImportButton"));
        cableButton->setIcon(ui->directImportButton->icon());
        cableButton->setIconSize(ui->directImportButton->iconSize());
        cableButton->setSizePolicy(ui->directImportButton->sizePolicy());
        cableButton->setMinimumHeight(ui->directImportButton->minimumHeight());
        cableButton->setAutoDefault(false);
        ui->verticalLayout_6->insertWidget(ui->verticalLayout_6->indexOf(ui->fileImportButton), cableButton);
        connect(cableButton, &QPushButton::clicked, this, [this]() {
            ui->stackedWidget->setCurrentWidget(m_cablePage);
            ui->label_5->setPixmap(QPixmap(QStringLiteral(":/icons/oximeter.png")));
            ui->nextButton->setVisible(false);
            ui->retryButton->setVisible(false);
        });

        ui->label_3->hide();   // "first select your oximeter type": the devices are the choice now
        ui->label->setText(tr("Choose your oximeter:"));
        auto *fromFile = new QLabel(tr("Or from a file:"), ui->importSelectionPage);
        fromFile->setAlignment(ui->label->alignment());
        fromFile->setFont(ui->label->font());
        ui->verticalLayout_6->insertWidget(ui->verticalLayout_6->indexOf(ui->fileImportButton), fromFile);
    }

    // The start page in two halves (doctor 2026-10-23, 2026-11-05): smaller buttons, the words beside them
    {
        ui->fileImportButton->setText(tr("Import from a file") + QLatin1Char('\n') + tr("(.spo, .spor, .spo2, .dat, .csv, .hd)"));
        for (QPushButton *b : ui->importSelectionPage->findChildren<QPushButton *>()) {
            b->setIconSize(QSize(32, 32));
            b->setMinimumHeight(46);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        }
        ui->importSelectionPage->setStyleSheet(ui->importSelectionPage->styleSheet()
                                               + QStringLiteral("QPushButton { text-align: left; padding: 3px 8px; }"));
        auto *left = new QVBoxLayout;
        left->setSpacing(ui->verticalLayout_6->spacing());
        while (QLayoutItem *item = ui->verticalLayout_6->takeAt(0)) left->addItem(item);
        left->addStretch(1);
        m_startInfo = new QLabel(startPageInfo(), ui->importSelectionPage);
        m_startInfo->setObjectName(QStringLiteral("startPageInfo"));
        m_startInfo->setWordWrap(true);
        m_startInfo->setTextFormat(Qt::RichText);
        m_startInfo->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_startInfo->setStyleSheet(QStringLiteral("font-size: 11px;"));
        ui->skipWelcomeCheckbox->setText(tr("Do not show this text"));
        auto *right = new QVBoxLayout;
        right->addWidget(m_startInfo);
        right->addStretch(1);
        right->addWidget(ui->skipWelcomeCheckbox);
        auto *halves = new QHBoxLayout;
        halves->addLayout(left, 1);
        halves->addLayout(right, 1);
        m_startHalves = halves;
        ui->verticalLayout_6->addLayout(halves);
        const bool hidden = p_profile->oxi->skipOxiIntroScreen();
        ui->skipWelcomeCheckbox->setChecked(hidden);
        m_startInfo->setVisible(!hidden);
        ui->skipWelcomeCheckbox->setVisible(!hidden);
        halves->setStretch(1, hidden ? 0 : 1);   // no empty half beside the buttons
        ui->informationButton->setVisible(hidden);
    }

    // hover explanations: the strip at the bottom shows what the control under the mouse does
    HelpStrip::placeAbove(ui->verticalLayout_5, ui->frame_2, new HelpStrip({ QStringLiteral("ui.oximport."), QStringLiteral("ui.ble."), QStringLiteral("ui.o2ring.") }, this));
    HelpTips::attachAll(this, QStringLiteral("oximport"));
}

OximeterImport::~OximeterImport()
{
    if (dummyday != nullptr) {
        delete dummyday;
    }
    if (session != nullptr) {
        delete session;
    }
    if (ELplethy != nullptr) {
        delete ELplethy;
    }

    disconnect(sessbar, SIGNAL(sessionClicked(Session*)), this, SLOT(onSessionSelected(Session*)));
    delete ui;
}

void OximeterImport::on_nextButton_clicked()
{
    int i = ui->stackedWidget->currentIndex();
    i++;
    if (i >= ui->stackedWidget->count()) i = 0;

    switch (i) {
    case 0:
        ui->nextButton->setVisible(true);
        ui->nextButton->setText(tr("Start"));
        break;
    case 1:
        ui->nextButton->setVisible(false);
        ui->informationButton->setVisible(true);

        break;
    default:
        ui->informationButton->setVisible(true);
        ui->nextButton->setVisible(true);
    }
    ui->stackedWidget->setCurrentIndex(i);
}

void OximeterImport::updateStatus(QString msg)
{
	qDebug() << "oximod - updateStatus to " << msg;
    ui->logBox->appendPlainText(msg);
    ui->directImportStatus->setText(msg);
    ui->liveStatusLabel->setText(msg);
}


SerialOximeter * OximeterImport::detectOximeter()
{
    const int PORTSCAN_TIMEOUT=30000;
    const int delay=100;

	qDebug() << "oximod - Attempt to detect Oximeter";
    ui->retryButton->setVisible(false);

    QList<SerialOximeter *> loaders; // GetOxiLoaders();

    if (ui->oximeterType->currentIndex() == 0) { // CMS50F3.7
        SerialOximeter * oxi = qobject_cast<SerialOximeter*>(lookupLoader(cms50f37_class_name));
        loaders.push_back(oxi);
    } else if (ui->oximeterType->currentIndex() == 1) { // CMS50D+/E/F
        SerialOximeter * oxi = qobject_cast<SerialOximeter*>(lookupLoader(cms50_class_name));
        loaders.push_back(oxi);
    } else if (ui->oximeterType->currentIndex() == 2) { // ChoiceMed
        SerialOximeter * oxi = qobject_cast<SerialOximeter*>(lookupLoader(md300w1_class_name));
        loaders.push_back(oxi);
    } else return nullptr;


    updateStatus(tr("Scanning for compatible oximeters"));

    ui->progressBar->setMaximum(PORTSCAN_TIMEOUT);

    QElapsedTimer time;
    time.start();

    oximodule = nullptr;
    int elapsed=0;
    do {
        for (int i=0; i < loaders.size(); ++i) {
            SerialOximeter * oxi = loaders[i];
            if (oxi->openDevice()) {
                oximodule = oxi;
                break;
            }
        }

        if (oximodule)
            break;

        QThread::msleep(delay);
        elapsed = time.elapsed();
        ui->progressBar->setValue(elapsed);
        QApplication::processEvents();
        if (!isVisible()) {
            return oximodule = nullptr;
        }

    } while (elapsed < PORTSCAN_TIMEOUT);

    if (!oximodule) {
        updateStatus(tr("Could not detect any connected oximeter devices."));
        ui->retryButton->setVisible(true);
        return nullptr;
    }

    QString devicename = oximodule->getDeviceString();
    if (devicename.isEmpty()) oximodule->loaderName();

    updateStatus(tr("Connecting to %1 Oximeter").arg(devicename));

    return oximodule;
}



void OximeterImport::on_directImportButton_clicked()
{
    ui->informationButton->setVisible(false);
    ui->stackedWidget->setCurrentWidget(ui->directImportPage);

	qDebug() << "oximod - Direct Import button clicked" ;
    oximodule = detectOximeter();
    if (!oximodule)
        return;

    if (p_profile->oxi->syncOximeterClock()) {
        oximodule->syncClock();
    }

    QString model = oximodule->getModel();
    QString user = oximodule->getUser();
    QString devid = oximodule->getDeviceID();

    if (oximodule->commandDriven()) {
        if (devid != ui->cms50DeviceName->text()) {
            if (ui->cms50CheckName->isChecked()) {
                mainwin->Notify(STR_MessageBox_Information, tr("Renaming this oximeter from '%1' to '%2'").arg(devid).arg(ui->cms50DeviceName->text()));
                oximodule->setDeviceID(ui->cms50DeviceName->text());
            } else {
                QMessageBox::information(this, STR_MessageBox_Information, tr("Oximeter name is different.. If you only have one and are sharing it between profiles, set the name to the same on both profiles."), QMessageBox::Ok);
            }
        }
    }

    oximodule->resetDevice();
    int session_count = oximodule->getSessionCount();
    QDateTime startTime = QDateTime();
    int duration = 0;
    qDebug() << "oximod - Session count: " << session_count;

    if (session_count > 1) {
        ui->stackedWidget->setCurrentWidget(ui->chooseSessionPage);
        ui->syncButton->setVisible(false);
        ui->chooseSessionButton->setVisible(true);

        ui->tableOxiSessions->clearContents();
        QTableWidgetItem * item;

        ui->tableOxiSessions->setRowCount(session_count);
        ui->tableOxiSessions->setSelectionBehavior(QAbstractItemView::SelectRows);

        ui->tableOxiSessions->setColumnWidth(0,150);

        int h, m, s;
        for (int i=0; i< session_count; ++i) {
            duration = oximodule->getDuration(i);
            startTime = oximodule->getDateTime(i);
            h = duration / 3600;
            m = (duration / 60) % 60;
            s = duration % 60;

            item = new QTableWidgetItem(startTime.date().toString(QLocale::system().dateFormat(QLocale::ShortFormat))+" "+startTime.time().toString("HH:mm:ss"));
            ui->tableOxiSessions->setItem(i, 0, item);
       //   item->setData(Qt::UserRole+1, datetime);
       //   item->setData(Qt::UserRole, i);
       //   item->setData(Qt::UserRole+2, duration);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);

            item = new QTableWidgetItem( QString::asprintf("%02i:%02i:%02i", h,m,s));
            ui->tableOxiSessions->setItem(i, 1, item);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);

            item = new QTableWidgetItem(tr("\"%1\", session %2").arg(user).arg(i+1, 0));
            ui->tableOxiSessions->setItem(i, 2, item);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        }

        selecting_session = true;
        ui->tableOxiSessions->selectRow(0);
        return;
    } else if (session_count > 0) {
        chosen_sessions.push_back(0);
        duration = oximodule->getDuration(0);
        startTime = oximodule->getDateTime(0);
        oximodule->setStartTime(startTime);
        qDebug() << "oximod - Session start time: " << startTime.toString();
    }
    doImport();
}

void OximeterImport::doImport()
{
	qDebug() << "oximod - Starting doImport";
	
    if (oximodule->commandDriven()) {
        if (chosen_sessions.size() == 0) {
            qDebug() << "oximod - Chosen session size is zero - quitting";
            ui->connectLabel->setText("<h2>"+tr("Nothing to import")+"</h2>");
            updateStatus(tr("Your oximeter did not have any valid sessions."));
            ui->cancelButton->setText(tr("Close"));
            return;
        }
        ui->connectLabel->setText("<h2>"+tr("Waiting for %1 to start").arg(oximodule->getModel())+"</h2>");
        updateStatus(tr("Waiting for the device to start the upload process..."));
    } else {
        ui->connectLabel->setText("<h2>"+tr("Select upload option on %1").arg(oximodule->loaderName())+"</h2>");
        ui->logBox->appendPlainText(tr("You need to tell your oximeter to begin sending data to the computer."));
        updateStatus(tr("Please connect your oximeter, enter it's menu and select upload to commence data transfer..."));
    }

    connect(oximodule, SIGNAL(updateProgress(int,int)), this, SLOT(doUpdateProgress(int,int)));
    oximodule->Open("import");

    if (oximodule->commandDriven()) {
        int chosen = chosen_sessions.at(0);
        oximodule->getSessionData(chosen);
    }

    // Wait to start import streaming..
    while (!oximodule->isImporting() && !oximodule->isAborted()) {
//        QThread::msleep(10);
        QApplication::processEvents();
        if (!isVisible()) {
            disconnect(oximodule, SIGNAL(updateProgress(int,int)), this, SLOT(doUpdateProgress(int,int)));
            oximodule->abort();
            break;
        }

    }

    if (!oximodule->isStreaming()) {
        disconnect(oximodule, SIGNAL(updateProgress(int,int)), this, SLOT(doUpdateProgress(int,int)));
        ui->retryButton->setVisible(true);
        ui->progressBar->setValue(0);
        oximodule->abort();
        return;
    }
    ui->connectLabel->setText("<h2>"+tr("%1 device is uploading data...").arg(oximodule->loaderName())+"</h2>");
    updateStatus(tr("Please wait until oximeter upload process completes. Do not unplug your oximeter."));

    importMode = IM_RECORDING;

    // Can't abort this bit or the oximeter will get confused...
    ui->cancelButton->setVisible(false);

    connect(oximodule, SIGNAL(importComplete(SerialOximeter*)), this, SLOT(finishedImport(SerialOximeter*)));
}

void OximeterImport::finishedImport(SerialOximeter * oxi)
{
    Q_UNUSED(oxi);

	qDebug() << "oximod - finished Import ";
	
    connect(oximodule, SIGNAL(importComplete(SerialOximeter*)), this, SLOT(finishedImport(SerialOximeter*)));
    ui->cancelButton->setVisible(true);
    disconnect(oximodule, SIGNAL(updateProgress(int,int)), this, SLOT(doUpdateProgress(int,int)));
    updateStatus(tr("Oximeter import completed.."));

    if (oximodule->oxisessions.size() > 1) {
        chooseSession();
    } else {
        on_syncButton_clicked();
    }
}

void OximeterImport::doUpdateProgress(int v, int t)
{
    ui->progressBar->setMaximum(t);
    ui->progressBar->setValue(v);
    QApplication::processEvents();
}


void OximeterImport::on_fileImportButton_clicked()
{
    QString documentsFolder = (*p_profile)[STR_PREF_LastOximetryPath].toString();
    if (documentsFolder.isEmpty())
        documentsFolder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);

    qDebug() << "oximod - File Import button clicked";
	
    QString filename = QFileDialog::getOpenFileName(nullptr, tr("Select a valid oximetry data file"), documentsFolder, tr("Oximetry Files (*.spo *.spor *.spo2 *.SpO2 *.dat *.csv *.hd *.HD)"), nullptr, nativeDialogOption());

    if (filename.isEmpty())
        return;

    // a Contec RS01 recording's header: its page lists the recordings next to it
    if (QFileInfo(filename).suffix().compare(QStringLiteral("hd"), Qt::CaseInsensitive) == 0) {
        onRS01ImportClicked();
        m_rs01Page->listRecordings(QFileInfo(filename).absolutePath());
        return;
    }

    // Make sure filename dialog had time to close properly..
    QApplication::processEvents();

    qDebug() << "oximod - Chosen filename is " << filename;
    QList<SerialOximeter *> loaders = GetOxiLoaders();

    bool success = false;

    oximodule = nullptr;
    Q_FOREACH(SerialOximeter * loader, loaders) {
        if (loader && loader->Open(filename)) { // there is a null entry in loaders. so ths check is necessary
            success = true;
            oximodule = loader;
            break;
        }
    }
    if (!success) {
        QMessageBox::warning(this, STR_MessageBox_Warning, tr("No Oximetry module could parse the given file:")+QString("\n\n%1").arg(filename), QMessageBox::Ok);
        return;
    }
    qDebug() << "oximod - Using loader " << oximodule->loaderName();
    
    ui->informationButton->setVisible(false);
    importMode = IM_FILE;

    if (oximodule->oxisessions.size() > 1) {
        chooseSession();
    } else {
    //	oximodule->setStartTime( ??? );  Nope, it was set in the loader module by the file import routime
        on_syncButton_clicked();
    }

    QDir oxdir(filename.section("/",0,-1));
    (*p_profile)[STR_PREF_LastOximetryPath] = oxdir.canonicalPath();

    qDebug() << "oximod - Finished file import: Oximodule startTime is " << oximodule->startTime().toString("yyyy-MMM-dd HH:mm:ss");
}

void OximeterImport::on_liveImportButton_clicked()
{
    ui->informationButton->setVisible(false);

	qDebug() << "oximod - Live Import button clicked";
    ui->stackedWidget->setCurrentWidget(ui->liveImportPage);
    ui->liveImportPage->layout()->addWidget(ui->progressBar);
    QApplication::processEvents();

    liveView->setEmptyText(tr("Oximeter not detected"));
    liveView->setVisible(true);
    QApplication::processEvents();

    SerialOximeter * oximodule = detectOximeter();

    if (!oximodule) {
        updateStatus(tr("Couldn't access oximeter"));
        ui->retryButton->setVisible(true);
        ui->progressBar->setValue(0);

        return;
    }

    MachineInfo info = oximodule->newInfo();
    Machine *mach = p_profile->CreateMachine(info);

    connect(oximodule, SIGNAL(updatePlethy(QByteArray)), this, SLOT(on_updatePlethy(QByteArray)));
    ui->liveConnectLabel->setText(tr("Live Oximetry Mode"));


    liveView->setEmptyText(tr("Starting up..."));
    updateStatus(tr("If you can still read this after a few seconds, cancel and try again"));
    ui->progressBar->hide();
    liveView->update();
    oximodule->Open("live");
    ui->stopButton->setVisible(true);

    dummyday = new Day();

    quint32 starttime = oximodule->startTime().toSecsSinceEpoch();
    ti = qint64(starttime) * 1000L;
    start_ti = ti;

    session = new Session(mach, starttime);

    ELplethy = session->AddEventList(OXI_Plethy, EVL_Waveform, 1.0, 0.0, 0.0, 0.0, 20);

    ELplethy->setFirst(start_ti);
    session->really_set_first(start_ti);
    session->setOpened(true);

    dummyday->addSession(session);

    plethyChart->setMinX(start_ti);
    plethyGraph->SetMinX(start_ti);

    liveView->setDay(dummyday);

    updateTimer.setParent(this);
    updateTimer.setInterval(50);
    updateTimer.start();
    connect(&updateTimer, SIGNAL(timeout()), this, SLOT(updateLiveDisplay()));
    connect(ui->stopButton, SIGNAL(clicked()), this, SLOT(finishedRecording()));

    importMode = IM_LIVE;

}

void OximeterImport::finishedRecording()
{
	qDebug() << "oximod - Finished Recording";
	
    updateTimer.stop();
    oximodule->closeDevice();
    disconnect(&updateTimer, SIGNAL(timeout()), this, SLOT(updateLiveDisplay()));
    disconnect(ui->stopButton, SIGNAL(clicked()), this, SLOT(finishedRecording()));

    ui->stopButton->setVisible(false);
    ui->liveConnectLabel->setText(tr("Live Import Stopped"));
    liveView->setEmptyText(tr("Live Oximetry Stopped"));
    updateStatus(tr("Live Oximetry import has been stopped"));

    disconnect(oximodule, SIGNAL(updatePlethy(QByteArray)), this, SLOT(on_updatePlethy(QByteArray)));

    ui->syncButton->setVisible(true);

    plethyGraph->SetMinX(start_ti);
    liveView->SetXBounds(start_ti, ti, 0, true);

    plethyGraph->setBlockZoom(false);
}

void OximeterImport::on_retryButton_clicked()
{
	qDebug() << "oximod - Retry button clicked";
    if (ui->stackedWidget->currentWidget() == ui->directImportPage) {
        on_directImportButton_clicked();
    } else if (ui->stackedWidget->currentWidget() == ui->liveImportPage) {
        on_liveImportButton_clicked();
    }
}

void OximeterImport::on_stopButton_clicked()
{
	qDebug() << "oximod - Stop button clicked";
    if (oximodule) {
        oximodule->abort();
    }
}

void OximeterImport::on_calendarWidget_clicked(const QDate &date)
{
	qDebug() << "oximod - Calendar widget clicked " << date.toString("yyyy-MMM-dd");
    if (ui->radioSyncCPAP->isChecked()) {
        qDebug() << "oximod - Syncing to a CPAP session";
        Day * day = p_profile->GetGoodDay(date, MT_CPAP);

        sessbar->clear();
        if (day) {
            QDateTime time=QDateTime::fromMSecsSinceEpoch(day->first(), QTimeZone::systemTimeZone());
            sessbar->clear();
            QList<QColor> colors;
            colors.push_back("#ffffe0");
            colors.push_back("#ffe0ff");
            colors.push_back("#e0ffff");
            QList<Session *>::iterator i;
            int j=0;
            for (i=day->begin(); i != day->end(); ++i) {
                sessbar->add((*i),colors.at(j++ % colors.size()));
            }
            sessbar->setVisible(true);
            ui->sessbarLabel->setText(tr("%1 session(s) on %2, starting at %3").arg(day->size()).arg(time.date().toString(QLocale::system().dateFormat(QLocale::LongFormat))).arg(time.time().toString("hh:mm:ssap")));
            sessbar->setSelected(0);
            ui->dateTimeEdit->setDateTime(time);
        } else {
            ui->sessbarLabel->setText(tr("No CPAP data available on %1").arg(date.toString(QLocale::system().dateFormat(QLocale::LongFormat))));
            qDebug() << "oximod - Using oximeter time " << oximodule->startTime().toString("yyyy-MMM-dd hh:mm:ssap") << "on date " << date.toString(QLocale::system().dateFormat(QLocale::LongFormat));
            ui->dateTimeEdit->setDateTime(QDateTime(date,oximodule->startTime().time()));
        }

        sessbar->update();
    } else if (ui->radioSyncOximeter) {
        qDebug() << "oximod - Using oximeter date and time";
        ui->sessbarLabel->setText(QString("%1").arg(date.toString(QLocale::system().dateFormat(QLocale::LongFormat))));
        ui->dateTimeEdit->setDateTime(QDateTime(date, ui->dateTimeEdit->dateTime().time()));
    }
}

void OximeterImport::on_calendarWidget_selectionChanged()
{
    on_calendarWidget_clicked(ui->calendarWidget->selectedDate());
}

void OximeterImport::onSessionSelected(Session * session)
{
    QDateTime time=QDateTime::fromMSecsSinceEpoch(session->first(), QTimeZone::systemTimeZone());
    qDebug() << "oximod - Selected session starts at " << time.toString("yyyy-MMM-dd hh:mm:ssap");
    ui->dateTimeEdit->setDateTime(time);
}

void OximeterImport::on_sessionBackButton_clicked()
{
	qDebug() << "oximod - Session Back button clicked";
    int idx = (sessbar->selected()-1);
    if (idx >= 0) {
        sessbar->setSelected(idx);
        QDateTime datetime = QDateTime::fromMSecsSinceEpoch(sessbar->session(idx)->first(), QTimeZone::systemTimeZone());
        ui->dateTimeEdit->setDateTime(datetime);
        sessbar->update();
    }
}

void OximeterImport::on_sessionForwardButton_clicked()
{
	qDebug() << "oximod - Session Forward button clicked";
    int idx = (sessbar->selected()+1);
    if (idx < sessbar->count()) {
        sessbar->setSelected(idx);
        QDateTime datetime = QDateTime::fromMSecsSinceEpoch(sessbar->session(idx)->first(), QTimeZone::systemTimeZone());
        ui->dateTimeEdit->setDateTime(datetime);
        sessbar->update();
    }
}

void OximeterImport::on_radioSyncCPAP_clicked()
{
	qDebug() << "oximod - Use CPAP Time button clicked";
    on_calendarWidget_clicked(oximodule->startTime().date());

    ui->syncCPAPGroup->setVisible(true);

}

void OximeterImport::on_radioSyncOximeter_clicked()
{
	qDebug() << "oximod - Use OximeterTime button clicked";
    ui->syncCPAPGroup->setVisible(false);
    if ( oximodule ) {
    	if (oximodule->isStartTimeValid()) {
    		qDebug() << "oximod - Oximeter time is " << oximodule->startTime().toString("yyyy-MMM-dd HH:mm:ssap");
        	ui->calendarWidget->setSelectedDate(oximodule->startTime().date());
        	ui->dateTimeEdit->setDateTime(oximodule->startTime());
        } else {
        	qDebug() << "oximod - Oximeter time is faked" << oximodule->startTime().toString("yyyy-MMM-dd HH:mm:ssap");
        	ui->calendarWidget->setSelectedDate(oximodule->startTime().date());
        	ui->dateTimeEdit->setDateTime(oximodule->startTime());
        }
    }
}

void OximeterImport::on_updatePlethy(QByteArray plethy)
{
    if (!session) {
        return;
    }
    int size = plethy.size();
    quint64 dur = qint64(size) * 20L;
    ELplethy->AddWaveform(ti, plethy.data(), size, dur);
    ti += dur;
}

void OximeterImport::updateLiveDisplay()
{
    if (!session) {
        return;
    }

    if (ui->showLiveGraphs->isChecked()) {
        qint64 sti = ti - 20000;
        plethyChart->setMinY(ELplethy->Min());
        plethyChart->setMaxY(ELplethy->Max());
        plethyGraph->SetMinY(ELplethy->Min());
        plethyGraph->SetMaxY(ELplethy->Max());
        plethyGraph->SetMinX(sti);
        plethyGraph->SetMaxX(ti);
        plethyGraph->setBlockZoom(true);
        ELplethy->setLast(ti);
        session->really_set_last(ti);


        //liveView->SetXBounds(sti, ti, 0, true);
        session->setMin(OXI_Plethy, ELplethy->Min());
        session->setMax(OXI_Plethy, ELplethy->Max());
        session->setLast(OXI_Plethy, ti);
        session->setCount(OXI_Plethy, ELplethy->count());

        for (int i = 0; i < liveView->size(); i++) {
            (*liveView)[i]->SetXBounds(sti, ti);
        }

        liveView->updateScale();
        liveView->redraw();
    }

    if (!oximodule->oxirec) return;
    int size = oximodule->oxirec->size();

    if (size > 0) {
        int i = oximodule->startTime().secsTo(QDateTime::currentDateTime());

        int seconds = i % 60;
        int minutes = (i / 60) % 60;
        int hours = i / 3600;

        size--;

        bool datagood = (*(oximodule->oxirec))[size].pulse > 0;


        if (datagood & (pulse <= 0)) {
            QString STR_recording = tr("Recording...");
            updateStatus(STR_recording);
            liveView->setEmptyText(STR_recording);
            if (!ui->showLiveGraphs->isChecked()) {
                liveView->redraw();
            }
        } else if (!datagood & (pulse != 0)) {
            QString STR_nofinger = tr("Finger not detected");
            updateStatus(STR_nofinger);
            liveView->setEmptyText(STR_nofinger);
            if (!ui->showLiveGraphs->isChecked()) {
                liveView->redraw();
            }
        }
        pulse = (*(oximodule->oxirec))[size].pulse;
        spo2 = (*(oximodule->oxirec))[size].spo2;
        if (pulse > 0) {
            ui->pulseDisplay->display(QString::asprintf("%3i", pulse));
        } else {
            ui->pulseDisplay->display("---");
        }
        if (spo2 > 0) {
            ui->spo2Display->display(QString::asprintf("%2i", spo2));
        } else {
            ui->spo2Display->display("--");
        }

        ui->lcdDuration->display(QString::asprintf("%02i:%02i:%02i",hours, minutes, seconds));

    }
}


void OximeterImport::on_cancelButton_clicked()
{
	qDebug() << "oximod - Cancel button clicked";
#ifdef HAVE_BLUETOOTH
    if (m_btPage && m_btPage->isBusy()) m_btPage->cancel();
    if (m_o2ringPage && m_o2ringPage->isBusy()) m_o2ringPage->cancel();
#endif
    if (oximodule && oximodule->isStreaming()) {
        oximodule->closeDevice();
        oximodule->trashRecords();
    }
    reject();
}

void OximeterImport::on_showLiveGraphs_clicked(bool checked)
{
    if (checked) {
        updateTimer.setInterval(50);
    } else {
        // Don't need to call the timer so often.. Save a little CPU..
        updateTimer.setInterval(500);
    }
    plethyGraph->setVisible(checked);
    liveView->redraw();
}

void OximeterImport::on_skipWelcomeCheckbox_clicked(bool checked)
{
    p_profile->oxi->setSkipOxiIntroScreen(checked);
    if (!checked) return;
    m_startInfo->hide();
    ui->skipWelcomeCheckbox->hide();
    m_startHalves->setStretch(1, 0);
    ui->informationButton->setVisible(true);
}

void OximeterImport::on_informationButton_clicked()
{
    // the text beside the buttons again
    p_profile->oxi->setSkipOxiIntroScreen(false);
    ui->skipWelcomeCheckbox->setChecked(false);
    ui->stackedWidget->setCurrentWidget(ui->importSelectionPage);
    m_startInfo->show();
    ui->skipWelcomeCheckbox->show();
    m_startHalves->setStretch(1, 1);
    ui->informationButton->setVisible(false);
}

void OximeterImport::on_syncButton_clicked()
{
	qDebug() << "oximod - Sync button clicked";
    if (oximodule == nullptr) {
        qCritical() << "oximod - OximeterImport::on_syncButton_clicked called when oximodule is null";
        return;
    }
	qDebug() << "oximod Start Time is " << oximodule->startTime().toString("yyyy-MMM-dd HH.mm.ss") << "Duration: " << oximodule->getDuration(/* dummy */ 0 );

    ui->stackedWidget->setCurrentWidget(ui->syncPage);

    ui->syncButton->setVisible(false);
    ui->saveButton->setVisible(true);

    QDate first = p_profile->FirstDay();
    QDate last = p_profile->LastDay();

    QDate oxidate = oximodule->startTime().date();
    qDebug() << "oximod - start date is " << oxidate.toString("yyyy-MMM-dd");


    if ((oxidate >= first) && (oxidate <= last)) {
        // TODO: think this through better.. do I need to pick the day before?
        ui->calendarWidget->setMinimumDate(first);
        ui->calendarWidget->setMaximumDate(last);
        ui->calendarWidget->setCurrentPage(oxidate.year(), oxidate.month());
        ui->calendarWidget->setSelectedDate(oxidate);
        on_calendarWidget_clicked(oximodule->startTime().date());
    } else {
        // No CPAP sessions to sync it to.. kill the CPAP sync option
        on_calendarWidget_clicked(last);
        ui->calendarWidget->setCurrentPage(oxidate.year(), oxidate.month());
        ui->calendarWidget->setSelectedDate(oxidate);
    }

    ui->radioSyncOximeter->setChecked(true);
    on_radioSyncOximeter_clicked();

    if (importMode == IM_LIVE) {
        // Live Recording
        ui->labelSyncOximeter->setText(tr("I want to use the time my computer recorded for this live oximetry session."));
    } else if (!oximodule->isStartTimeValid()) {
        // Oximeter doesn't provide a clock
        ui->labelSyncOximeter->setText(tr("I need to set the time manually, because my oximeter doesn't have an internal clock."));
    }
}

void OximeterImport::on_saveButton_clicked()
{
	qDebug() << "oximod - Oximeter Save button clicked";
    if (!oximodule) return;

    QVector<OxiRecord> * oxirec = nullptr;

    if (!oximodule->oxisessions.contains(oximodule->startTime())) {
        QMessageBox::warning(this, STR_MessageBox_Error, tr("Something went wrong getting session data"), QMessageBox::Ok);
        reject();
        return;
    }
    oxirec = oximodule->oxisessions[oximodule->startTime()];
    if (oxirec->size() < 10) {
        qDebug() << "oximod - oxirec size less than 10 - quitting";
        return;
    }


    // this can move to SerialOximeter class process function...
    MachineInfo info = oximodule->newInfo();
    Machine * mach = p_profile->CreateMachine(info);
    SessionID sid = ui->dateTimeEdit->dateTime().toUTC().toSecsSinceEpoch();
    quint64 start = quint64(sid) * 1000L;


    if (!session) {
        session = new Session(mach, sid);
        session->really_set_first(start);
    } else {
        // Live recording...
        if (dummyday) {
            dummyday->removeSession(session);
            delete dummyday;
            dummyday = nullptr;
        }
        session->SetSessionID(sid);
        session->really_set_first(start);
        ELplethy->setFirst(start);
        session->setFirst(OXI_Plethy, start);
        quint64 duration = start + (ELplethy->count() * ELplethy->rate());
        quint64 end = start + duration;
        session->setLast(OXI_Plethy, end);

        session->count(OXI_Plethy);
        session->Min(OXI_Plethy);
        session->Max(OXI_Plethy);
    }
    bool haveperf = oximodule->havePerfIndex();
    qint64 step = (importMode == IM_LIVE) ? oximodule->liveResolution() : oximodule->importResolution();

    qDebug() << "oximod = Creating event list for pulse and O2 saturation";
    const qint64 ti = addOximetryEvents(session, qint64(start), *oxirec, step, haveperf);

    qDebug() << "oximod - Setting up device and session";
    mach->setModel(oximodule->getModel());
    mach->setBrand(oximodule->getVendor());

    finishOximetrySession(session, ti, haveperf);

    qDebug() << "oximod - Adding session to device";
    mach->AddSession(session);
    qDebug() << "oximod - Saving device";
    mach->Save();
    mach->SaveSummaryCache();
    p_profile->StoreMachines();
    p_profile->calculateDailySummaries();

    mainwin->EnableTabs(true);  // somebody has to do it...

    mainwin->getDaily()->LoadDate(mainwin->getDaily()->getDate());
    mainwin->getOverview()->ReloadGraphs();

    ELplethy = nullptr;
    session = nullptr;

    oximodule->trashRecords();
    accept();
}

void OximeterImport::chooseSession()
{
	qDebug() << "oximod - Oximeter Choose Session called";
    selecting_session = false;

    ui->stackedWidget->setCurrentWidget(ui->chooseSessionPage);
    ui->syncButton->setVisible(false);
    ui->chooseSessionButton->setVisible(true);
    QMap<QDateTime, QVector<OxiRecord> *>::iterator it;

    ui->tableOxiSessions->clearContents();
    int row = 0;
    QTableWidgetItem * item;
    QVector<OxiRecord> * oxirec;

    ui->tableOxiSessions->setRowCount(oximodule->oxisessions.size());
    ui->tableOxiSessions->setSelectionBehavior(QAbstractItemView::SelectRows);

    for (it = oximodule->oxisessions.begin(); it != oximodule->oxisessions.end(); ++it) {
        const QDateTime & key = it.key();
        oxirec = it.value();
        item = new QTableWidgetItem(key.toString(Qt::ISODate));
        ui->tableOxiSessions->setItem(row, 0, item);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);

		long int duration = oxirec->size() * oximodule->importResolution() / 1000L;
        int  h = duration / 3600;
        int  m = (duration / 60) % 60;
        int  s = duration % 60;
 
        item = new QTableWidgetItem( QString::asprintf("%02i:%02i:%02i", h,m,s));
        ui->tableOxiSessions->setItem(row, 1, item);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);

        item = new QTableWidgetItem(tr("Oximeter Session %1").arg(row+1, 0));
        ui->tableOxiSessions->setItem(row, 2, item);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);

        row++;
    }

    ui->tableOxiSessions->selectRow(0);
}

void OximeterImport::on_chooseSessionButton_clicked()
{
	qDebug() << "oximod - Chosen session clicked";
    ui->chooseSessionButton->setVisible(false);

    QTableWidgetItem * item_0 = ui->tableOxiSessions->item(ui->tableOxiSessions->currentRow(),0);
    QTableWidgetItem * item_1 = ui->tableOxiSessions->item(ui->tableOxiSessions->currentRow(),1);

    if (!item_0 || !item_1) return;
    QDateTime datetime = item_0->data(Qt::DisplayRole).toDateTime();
    oximodule->setStartTime(datetime);
    oximodule->setDuration(item_1->data(Qt::DisplayRole).toInt());

    if (selecting_session) {
        ui->stackedWidget->setCurrentWidget(ui->directImportPage);
        chosen_sessions.push_back(ui->tableOxiSessions->currentRow());

        // go back and start import
        doImport();
    } else {
        on_syncButton_clicked();
    }
}

void OximeterImport::setInformation()
{
    QString html="<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0//EN\" \"http://www.w3.org/TR/REC-html40/strict.dtd\">"
    "<html><head><meta name=\"qrichtext\" content=\"1\" /><style type=\"text/css\">"
    "p, li { white-space: pre-wrap; }"
    "</style></head><body style=\" font-family:'.Lucida Grande UI'; font-size:13pt; font-weight:400; font-style:normal;\">"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\"><span style=\" font-size:18pt;\">"
            +tr("Welcome to the Oximeter Import Wizard")+"</span></p>"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
            +tr("Pulse Oximeters are medical devices used to measure blood oxygen saturation. During extended Apnea events and abnormal breathing patterns, blood oxygen saturation levels can drop significantly, and can indicate issues that need medical attention.")+"</p>"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
            +tr("OSCAR gives you the ability to track Oximetry data alongside CPAP session data, which can give valuable insight into the effectiveness of CPAP treatment. It will also work standalone with your Pulse Oximeter, allowing you to store, track and review your recorded data.")+"</p>"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
            +tr("OSCAR is currently compatible with Contec CMS50D+, CMS50E, CMS50F and CMS50I serial oximeters.<br/>(Note: Direct importing from bluetooth models is <span style=\" font-weight:600;\">probably not</span> possible yet)")+"</p>"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
        +tr("You may wish to note, other companies, such as Pulox, simply rebadge Contec CMS50's under new names, such as the Pulox PO-200, PO-300, PO-400. These should also work.")+"</p>"

    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
            +tr("It also can read from ChoiceMMed MD300W1 oximeter .dat files.")+"</p>"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
            "<span style=\" font-weight:600;\">"+tr("Please remember:")+" </span>"
            "<span style=\" font-weight:600; font-style:italic;\">"
            +tr("If you are trying to sync oximetry and CPAP data, please make sure you imported your CPAP sessions first before proceeding!")+"</span></p>"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
            "<span style=\" font-weight:600;\">"+tr("Important Notes:")+" </span>"
            +tr("For OSCAR to be able to locate and read directly from your Oximeter device, you need to ensure the correct device drivers (eg. USB to Serial UART) have been installed on your computer. For more information about this, %1click here%2.").arg("<a href=\"https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers\"><span style=\" text-decoration: underline; color:#0000ff;\">").arg("</span></a>")+"</p>"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
            +tr("Contec CMS50D+ devices do not have an internal clock, and do not record a starting time. If you do not have a CPAP session to link a recording to, you will have to enter the start time manually after the import process is completed.")+"</p>"
    "<p style=\" margin-top:12px; margin-bottom:12px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;\">"
            +tr("Even for devices with an internal clock, it is still recommended to get into the habit of starting oximeter records at the same time as CPAP sessions, because CPAP internal clocks tend to drift over time, and not all can be reset easily.")+"</p></body></html>";
    ui->textBrowser->setHtml(html);
    ui->textBrowser->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    ui->textBrowser->setOpenExternalLinks(true);
}

void OximeterImport::on_oximeterType_currentIndexChanged(int index)
{
    switch (index) {
    case 0: // New CMS50's version 7 protocol
        ui->directImportButton->setEnabled(true);
        ui->liveImportButton->setEnabled(false);
        ui->fileImportButton->setEnabled(true);
        ui->oldCMS50specific->setVisible(false);
        ui->newCMS50settingsPanel->setVisible(true);
        break;
    case 1: // Old CMS50's
        ui->directImportButton->setEnabled(true);
        ui->liveImportButton->setEnabled(true);
        ui->fileImportButton->setEnabled(true);
        ui->oldCMS50specific->setVisible(true);
        ui->newCMS50settingsPanel->setVisible(false);
        break;
    default: // ChoiceMMed oximeters, and others?
        ui->directImportButton->setEnabled(false);
        ui->liveImportButton->setEnabled(false);
        ui->fileImportButton->setEnabled(true);
        ui->oldCMS50specific->setVisible(false);
        ui->newCMS50settingsPanel->setVisible(false);
    }
    p_profile->oxi->setOximeterType(index);

}

void OximeterImport::on_cms50CheckName_clicked(bool checked)
{
    ui->cms50DeviceName->setEnabled(checked);
    if (checked) {
        ui->cms50DeviceName->setFocus();
        ui->cms50DeviceName->setCursorPosition(0);
    }
}

void OximeterImport::on_cms50SyncTime_clicked(bool checked)
{
    p_profile->oxi->setSyncOximeterClock(checked);
}

void OximeterImport::on_cms50DeviceName_textEdited(const QString &arg1)
{
    p_profile->oxi->setDefaultDevice(arg1);
}

void OximeterImport::on_textBrowser_anchorClicked(const QUrl &arg1)
{
    QDesktopServices::openUrl(arg1);
}

void OximeterImport::onBluetoothImportClicked()
{
#ifdef HAVE_BLUETOOTH
    ui->stackedWidget->setCurrentWidget(m_bleSearchPage);
    ui->label_5->setPixmap(QPixmap(QStringLiteral(":/icons/oximeter.png")));
    ui->nextButton->setVisible(false);
    ui->retryButton->setVisible(false);
    ui->informationButton->setVisible(false);
    ui->cancelButton->setVisible(true);
    m_btRetryButton->hide();
    m_btDoneButton->hide();
    m_bleChooseContec->hide();
    m_bleChooseRing->hide();
    m_bleSearchStatus->setText(tr("Searching for oximeters... Turn on Bluetooth in the oximeter's menu, wear the ring so that it wakes up, and close the phone app."));
    m_bleScanner->start(15000);
#endif
}

void OximeterImport::onBleSearchFinished(bool contec, bool o2ring)
{
#ifdef HAVE_BLUETOOTH
    if (contec && o2ring) {
        m_bleSearchStatus->setText(tr("Found both. Which one?"));
        m_bleChooseContec->show();
        m_bleChooseRing->show();
    } else if (contec) {
        onContecImportClicked(kRescanMs);
    } else if (o2ring) {
        onO2RingImportClicked(kRescanMs);
    } else {
        m_bleSearchStatus->setText(tr("No oximeter found. Turn on Bluetooth in the oximeter's menu, wear the ring so that it wakes up, close the phone app, and try again."));
        m_btRetryButton->show();
    }
#else
    Q_UNUSED(contec)
    Q_UNUSED(o2ring)
#endif
}

void OximeterImport::onContecImportClicked(int scanMs)
{
#ifdef HAVE_BLUETOOTH
    ui->stackedWidget->setCurrentWidget(m_btPage);
    ui->label_5->setPixmap(QPixmap(QStringLiteral(":/icons/oximeter.png")));
    ui->nextButton->setVisible(false);
    ui->retryButton->setVisible(false);
    ui->informationButton->setVisible(false);   // leaving the page would hide a running import
    ui->cancelButton->setVisible(true);
    m_btRetryButton->hide();
    m_btDoneButton->hide();
    m_btPage->start(scanMs);
#else
    Q_UNUSED(scanMs)
#endif
}

void OximeterImport::onO2RingImportClicked(int scanMs)
{
#ifdef HAVE_BLUETOOTH
    ui->stackedWidget->setCurrentWidget(m_o2ringPage);
    ui->label_5->setPixmap(QPixmap(QStringLiteral(":/icons/o2ring.png")));
    ui->nextButton->setVisible(false);
    ui->retryButton->setVisible(false);
    ui->informationButton->setVisible(false);   // leaving the page would hide a running import
    ui->cancelButton->setVisible(true);
    m_btRetryButton->hide();
    m_btDoneButton->hide();
    m_o2ringPage->start(scanMs);
#else
    Q_UNUSED(scanMs)
#endif
}

void OximeterImport::openRS01()
{
    ui->skipWelcomeCheckbox->hide();
    onRS01ImportClicked();
}

QString OximeterImport::startPageInfo()
{
    return tr("<p><b>Pulse oximetry in OSCAR</b></p>"
              "<p>A pulse oximeter records your blood oxygen (SpO2) and pulse through the night. OSCAR puts them beside your CPAP data, "
              "lined up in time, and finds the desaturations and pulse changes.</p>"
              "<p><b>Over Bluetooth:</b> Contec CMS50FW, CMS50D-BT and similar; Wellue/Viatom O2Ring. OSCAR searches and finds what is switched on.</p>"
              "<p><b>Over a USB cable:</b> Contec CMS50 models, their recordings or connected all night.</p>"
              "<p><b>From a file:</b> saved by SpO2 Review, ViHealth and other programs.</p>"
              "<p>A sleep screener Contec RS01 is imported from Data &rarr; Import.</p>"
              "<p>If the clocks of the oximeter and the computer differ, you can line the recording up after the import.</p>");
}

void OximeterImport::onRS01ImportClicked()
{
    ui->stackedWidget->setCurrentWidget(m_rs01Page);
    ui->label_5->setPixmap(QPixmap(QStringLiteral(":/icons/rs01.png")));
    ui->nextButton->setVisible(false);
    ui->retryButton->setVisible(false);
    ui->informationButton->setVisible(false);
    ui->cancelButton->setVisible(true);
    m_rs01Page->start();
}

void OximeterImport::onBluetoothEnded(bool canRetry)
{
#ifdef HAVE_BLUETOOTH
    ui->cancelButton->setVisible(false);          // nothing is left to cancel; Done closes the wizard
    m_btRetryButton->setVisible(canRetry);
    m_btDoneButton->show();
    m_btDoneButton->setDefault(true);
    m_btDoneButton->setFocus();
#else
    Q_UNUSED(canRetry)
#endif
}

void OximeterImport::onBluetoothFinished(bool importedSomething)
{
    if (importedSomething) {
        mainwin->EnableTabs(true);
        mainwin->getDaily()->LoadDate(mainwin->getDaily()->getDate());
        mainwin->getOverview()->ReloadGraphs();
    }
    accept();
}
