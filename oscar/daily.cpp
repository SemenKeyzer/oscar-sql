/* Daily Panel
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2018 Mark Watkins
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */


#include <utility>
#include <QTextCharFormat>
#include <QPalette>
#include <QTimeZone>
#include <QTextBlock>
#include <QColorDialog>
#include <QSpacerItem>
#include <QElapsedTimer>
#include <QBuffer>
#include <QPixmap>
#include <QMenu>
#include <QHBoxLayout>
#include <QComboBox>
#include <QToolButton>
#include <QMessageBox>
#include <limits>
#include <QResizeEvent>
#include <QScrollBar>
#include <QAbstractItemView>
#include <QFrame>
#include <QSpinBox>
#include <QSpacerItem>
#include <QFontMetrics>
#include <QLabel>
#include <QMutexLocker>
#include <QFile>

#include <algorithm>
#include <cmath>

#define TEST_MACROS_ENABLEDoff
#include <test_macros.h>

#define CONFIGURE_MODE
#define COMBINE_MODE_3

#include "saveGraphLayoutSettings.h"
#include "daily.h"
#include "overviewpresets.h"
#include "analysismark.h"
#include "glossary.h"
#include "helptips.h"
#include "ui_daily.h"
#include "dailySearchTab.h"

#include "common_gui.h"
#include "SleepLib/profiles.h"
#include "SleepLib/journal.h"
#include "SleepLib/session.h"
#include "SleepLib/performance_timer.h"
#include "SleepLib/analysis/analysis_channels.h"
#include "SleepLib/analysis/analysis_service.h"
#include "analysispanel.h"
#include "scoringmenus.h"
#include "statistics.h"
#include "Graphs/gManualScoringLayer.h"
#include "Graphs/scoringgesture.h"
#include "tabbuttons.h"
#include "SleepLib/manual_scoring.h"
#include "database/manual_scoring_repository.h"
#include "nightsummary.h"
#include "SleepLib/loader_plugins/applehealth_loader.h"
#include "SleepLib/loader_plugins/prisma_loader.h"
#include "database/session_repository.h"

#include "Graphs/gLineOverlay.h"
#include "Graphs/gDifferenceOverlay.h"
#include "Graphs/gDesatFill.h"
#include "Graphs/gFlagsLine.h"
#include "Graphs/gSleepStageChart.h"
#include "Graphs/gSessionBarLayer.h"
#include "Graphs/gFooBar.h"
#include "Graphs/gXAxis.h"
#include "Graphs/gYAxis.h"
#include "Graphs/gSegmentChart.h"
#include "Graphs/gStatsLine.h"
#include "timealignbar.h"
#include <QSignalBlocker>
#include "Graphs/gdailysummary.h"
#include "Graphs/MinutesAtPressure.h"

extern MainWindow * mainwin;

QString htmlLeftHeader;
QString htmlLeftAHI;
QString htmlLeftKeyFigures;   // usage, leak, pressure and SpO2 against their targets
QString htmlLeftMachineInfo;
QString htmlLeftSleepTime;
QString htmlLeftIndices;
QString htmlLeftPieChart = "";
QString htmlLeftNoHours = "";
QString htmlLeftStatistics;
QString htmlLeftOximeter;
QString htmlLeftAnalysis;
QString htmlLeftMachineSettings;
QString htmlLeftSessionInfo;
QString htmlLeftFooter;

extern ChannelID PRS1_PeakFlow;
extern ChannelID Prisma_ObstructLevel, Prisma_rMVFluctuation, Prisma_rRMV, Prisma_PressureMeasured, Prisma_FlowFull;

#define WEIGHT_SPIN_BOX_DECIMALS 1

// This was Sean Stangl's idea.. but I couldn't apply that patch.
inline QString channelInfo(ChannelID code) {
    return schema::channel[code].fullname()+"\n"+schema::channel[code].description()+"\n("+schema::channel[code].units()+")";
//    return schema::channel[code].fullname()+"\n"+schema::channel[code].description()
//            + (schema::channel[code].units() != "0" ? "\n("+schema::channel[code].units()+")" : "");
}

// Charts displayed on the Daily page are defined in the Daily::Daily constructor.  They consist of some hard-coded charts and a table
// of channel codes for which charts are generated.  If the list of channel codes is changed, the graph order lists below will need to
// be changed correspondingly.
//
// Note that "graph codes" are strings used to identify graphs and are not the same as "channel codes."  The mapping between channel codes
// and graph codes is found in schema.cpp.  (What we here call 'graph cdoes' are called 'lookup codes' in schema.cpp.)
//
//
// List here the graph codes in the order they are to be displayed.
// Do NOT list a code twice, or Oscar will crash when the profile is closed!
//
// Standard graph order
const QList<QString> standardGraphOrder = {
    STR_GRAPH_SleepFlags, STR_GRAPH_AnalysisFlags, STR_GRAPH_FlowRate, STR_GRAPH_Pressure, STR_GRAPH_PressureWave, STR_GRAPH_LeakRate,
    STR_GRAPH_FlowLimitation, STR_GRAPH_Snore, STR_GRAPH_IE_Ratio, STR_GRAPH_FlowAbnormality, STR_GRAPH_TidalVolume, STR_GRAPH_MaskPressure, STR_GRAPH_RespRate, STR_GRAPH_MinuteVent,
    "RMVENT_AlvMinVent", "RMVENT_SpontCyc", "RMVENT_SpontTrig",   // ResMed ventilation (match channel codes)
    STR_GRAPH_PTB, STR_GRAPH_RespEvent, STR_GRAPH_Ti, STR_GRAPH_Te, STR_GRAPH_IE,
    STR_GRAPH_SleepStage, STR_GRAPH_Inclination, STR_GRAPH_Orientation, STR_GRAPH_Motion, STR_GRAPH_TestChan1,
    STR_GRAPH_Oxi_Pulse, STR_GRAPH_Oxi_SPO2, STR_GRAPH_Oxi_Perf, STR_GRAPH_Oxi_Plethy,
    "AWRespRate", "AWHRV",   // Apple Watch (match channel codes)
    STR_GRAPH_AHI, STR_GRAPH_TAP, STR_GRAPH_ObstructLevel, STR_GRAPH_PressureMeasured, STR_GRAPH_rRMV, STR_GRAPH_rMVFluctuation,
    STR_GRAPH_FlowFull
    #if defined(STEADY_BREATHING)
    , STR_GRAPH_CPAP_SteadyBreathing
    #endif
    , STR_GRAPH_AnalysisFL, STR_GRAPH_AnalysisGlasgow   // OSCAR's own at the bottom; its flags stay second
};

// Advanced graph order
const QList<QString> advancedGraphOrder = {
    STR_GRAPH_SleepFlags, STR_GRAPH_AnalysisFlags, STR_GRAPH_FlowRate, STR_GRAPH_PressureWave, STR_GRAPH_MaskPressure, STR_GRAPH_TidalVolume, STR_GRAPH_MinuteVent,
    "RMVENT_AlvMinVent", "RMVENT_SpontCyc", "RMVENT_SpontTrig",   // ResMed ventilation (match channel codes)
    STR_GRAPH_Ti, STR_GRAPH_Te, STR_GRAPH_IE, STR_GRAPH_FlowLimitation, STR_GRAPH_FlowAbnormality, STR_GRAPH_Pressure, STR_GRAPH_LeakRate, STR_GRAPH_Snore,
    STR_GRAPH_IE_Ratio, STR_GRAPH_RespRate, STR_GRAPH_PTB, STR_GRAPH_RespEvent,
    STR_GRAPH_SleepStage, STR_GRAPH_Inclination, STR_GRAPH_Orientation, STR_GRAPH_Motion, STR_GRAPH_TestChan1,
    STR_GRAPH_Oxi_Pulse, STR_GRAPH_Oxi_SPO2, STR_GRAPH_Oxi_Perf, STR_GRAPH_Oxi_Plethy,
    "AWRespRate", "AWHRV",   // Apple Watch (match channel codes)
    STR_GRAPH_AHI, STR_GRAPH_TAP, STR_GRAPH_ObstructLevel, STR_GRAPH_PressureMeasured, STR_GRAPH_rRMV, STR_GRAPH_rMVFluctuation,
    STR_GRAPH_FlowFull
    #if defined(STEADY_BREATHING)
    , STR_GRAPH_CPAP_SteadyBreathing
    #endif
    , STR_GRAPH_AnalysisFL, STR_GRAPH_AnalysisGlasgow   // OSCAR's own at the bottom; its flags stay second
};

// CPAP modes that should have Advanced graphs
const QList<int> useAdvancedGraphs = {MODE_ASV, MODE_ASV_VARIABLE_EPAP, MODE_AVAPS};


// QTreeWidgetItem specialization for sorting by timestamp
// Note: This is just used for the consolidated events, but for consistency
// it would make sense to use it for all QTreeWidgetItem's.
class EventTreeWidgetItem : public QTreeWidgetItem {
public:
    EventTreeWidgetItem(const QStringList &strings) : QTreeWidgetItem(strings) {}
    EventTreeWidgetItem(QTreeWidgetItem *parent, const QStringList &strings) : QTreeWidgetItem(parent, strings) {}

    bool operator<(const QTreeWidgetItem &other) const override {
        // Compare timestamps stored in user data
        qint64 thisTime = data(0, Qt::UserRole).toLongLong();
        qint64 otherTime = other.data(0, Qt::UserRole).toLongLong();
        return thisTime < otherTime;
    }
};

void Daily::setCalendarVisible(bool visible)
{
    on_calButton_toggled(visible);
}

void Daily::setSidebarVisible(bool visible)
{
    QList<int> a;


    int panel_width = visible ? AppSetting->dailyPanelWidth() : 0;
    qDebug() << "Daily::setSidebarVisible(): Daily Left Panel Width is " << panel_width;
    a.push_back(panel_width);
    a.push_back(this->width() - panel_width);
    ui->splitter_2->setStretchFactor(1,1);
    ui->splitter_2->setSizes(a);
    ui->splitter_2->setStretchFactor(1,1);
}

#include "combocheckdelegate.h"

Daily::Daily(QWidget *parent,gGraphView * shared)
    :QWidget(parent), ui(new Ui::Daily)
{
    PERF_TIMER_SCOPE("Daily::Daily");
    qDebug() << "Daily::Daily(): Creating new Daily object";
    ui->setupUi(this);

    ui->JournalNotesBold->setShortcut(QKeySequence::Bold);
    ui->JournalNotesItalic->setShortcut(QKeySequence::Italic);
    ui->JournalNotesUnderline->setShortcut(QKeySequence::Underline);

    // Remove Incomplete Extras Tab
    //ui->tabWidget->removeTab(3);

    BookmarksChanged=false;

    lastcpapday=nullptr;
    leakchart=nullptr;

    setSidebarVisible(true);

    layout=new QHBoxLayout();
    layout->setSpacing(0);
    layout->setContentsMargins(0,0,0,0);

    dateDisplay=new MyLabel(this);
    dateDisplay->setAlignment(Qt::AlignCenter);
    QFont font = dateDisplay->font();
    font.setPointSizeF(font.pointSizeF()*1.3F);
    dateDisplay->setFont(font);
    QPalette palette = dateDisplay->palette();
    palette.setColor(QPalette::Base, Qt::blue);
    dateDisplay->setPalette(palette);
    //dateDisplay->setTextFormat(Qt::RichText);
    ui->sessionBarLayout->addWidget(dateDisplay,1);

//    const bool sessbar_under_graphs=false;
//    if (sessbar_under_graphs) {
//        ui->sessionBarLayout->addWidget(sessbar,1);
//    } else {
//        ui->splitter->insertWidget(2,sessbar);
//        sessbar->setMaximumHeight(sessbar->height());
//        sessbar->setMinimumHeight(sessbar->height());
//    }


    ui->calNavWidget->setMaximumHeight(ui->calNavWidget->height());
    ui->calNavWidget->setMinimumHeight(ui->calNavWidget->height());
    QWidget *widget = new QWidget(ui->tabWidget);
    sessionbar = new SessionBar(widget);
    sessionbar->setMinimumHeight(25);
    sessionbar->setMouseTracking(true);
    connect(sessionbar, SIGNAL(sessionClicked(Session*)), this, SLOT(doToggleSession(Session*)));
    QVBoxLayout *layout2 = new QVBoxLayout();
    layout2->setContentsMargins(0, 0, 0, 0);
    widget->setLayout(layout2);

    webView=new MyTextBrowser(widget);
    webView->setOpenLinks(false);
    // an event row ("event=<channel>") explains its event in the help panel
    connect(webView, &QTextBrowser::highlighted, this, [](const QUrl &url) {
        const QString link = url.toString();
        if (link.startsWith(QLatin1String("event="))) HelpTips::instance()->hover(Glossary::keyForChannel(link.mid(6).toInt()));
    });
    layout2->insertWidget(0,webView, 1);
    layout2->insertWidget(1,sessionbar,0);
    // add the sessionbar after it.

    widget->setObjectName(QStringLiteral("details"));
    ui->tabWidget->insertTab(0, widget, QIcon(), tr("Details"));

    // OSCAR's own analysis: where it and the device differ, problem zones, ...
    m_analysisTab = new AnalysisTab(ui->tabWidget);
    m_analysisTab->setObjectName(QStringLiteral("analysisTab"));
    ui->tabWidget->insertTab(ui->tabWidget->indexOf(ui->events) + 1, m_analysisTab, tr("OSCAR analysis"));

    // manual scoring: its AHI and the edits, on a page of its own
    m_manualView = new MyTextBrowser(ui->tabWidget);
    m_manualView->setObjectName(QStringLiteral("manualAnalysis"));
    m_manualView->setOpenLinks(false);
    ui->tabWidget->insertTab(ui->tabWidget->indexOf(m_analysisTab) + 1, m_manualView, tr("Manual analysis"));
    connect(m_manualView, SIGNAL(anchorClicked(QUrl)), this, SLOT(Link_clicked(QUrl)));

    // the pages as two rows of buttons above them, in place of the tab bar
    m_tabButtons = TabButtons::installAbove(ui->tabWidget, { { widget, ui->events, m_analysisTab, m_manualView },
                                                             { ui->notes, ui->bookmarkTab, ui->searchTab } });
    connect(m_analysisTab, &AnalysisTab::showRange, this, [this](qint64 from, qint64 to) {
        GraphView->SetXBounds(from, to);
    });
    connect(m_analysisTab, &AnalysisTab::differenceShown, this, [this](qint64 start, qint64 end) {
        if (m_differenceOverlay) m_differenceOverlay->setCurrent(start, end);
    });
    connect(m_analysisTab, &AnalysisTab::keepRequested, this, [this](qint64 from, qint64 to) {
        applyScoring({ { QStringLiteral("action"), QStringLiteral("keep") } }, from, to);
    });
    connect(m_analysisTab, &AnalysisTab::showOnFlowChanged, this, [this](bool) {
        updateDifferenceOverlay();
        GraphView->redraw();
    });
    if (mainwin && mainwin->analysisService()) {
        connect(mainwin->analysisService(), &analysis::AnalysisService::daysChanged, this, &Daily::onAnalysisDaysChanged);
    }

    ui->graphFrame->setLayout(layout);
    //ui->graphMainArea->setLayout(layout);

    ui->graphMainArea->setAutoFillBackground(false);

    PERF_TIMER_START("Daily::Daily::Phase 3");

    PERF_TIMER_START("Daily::Daily::Phase 3D");
    GraphView=new gGraphView(ui->graphFrame,shared);
//    qDebug() << "New GraphView object created in Daily";
//    sleep(3);
    GraphView->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);

    GraphView->setEmptyImage(QPixmap(":/icons/logo-md.png"));
    PERF_TIMER_STOP("Daily::Daily::Phase 3D");

    snapGV=new gGraphView(GraphView);
    snapGV->setMinimumSize(172,172);
    snapGV->hideSplitter();
    snapGV->hide();
    scrollbar=new MyScrollBar(ui->graphFrame);
    scrollbar->setOrientation(Qt::Vertical);
    scrollbar->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Expanding);
    scrollbar->setMaximumWidth(20);

    ui->bookmarkTable->setColumnCount(2);
    ui->bookmarkTable->setColumnWidth(0,70);
    //ui->bookmarkTable->setEditTriggers(QAbstractItemView::SelectedClicked);
    //ui->bookmarkTable->setColumnHidden(2,true);
    //ui->bookmarkTable->setColumnHidden(3,true);
    GraphView->setScrollBar(scrollbar);
    layout->addWidget(GraphView,1);
    layout->addWidget(scrollbar,0);

    PERF_TIMER_STOP("Daily::Daily::Phase 3");

    int default_height = AppSetting->graphHeight();

    gGraph *GAHI = nullptr,
//            *TAP = nullptr,
            *SF = nullptr,
            *AHI = nullptr;

//    const QString STR_GRAPH_DailySummary = "DailySummary";

//    gGraph * SG;
//    graphlist[STR_GRAPH_DailySummary] = SG = new gGraph(STR_GRAPH_DailySummary, GraphView, tr("Summary"), tr("Summary of this daily information"), default_height);
//    SG->AddLayer(new gLabelArea(nullptr),LayerLeft,gYAxis::Margin);
//    SG->AddLayer(new gDailySummary());

    graphlist[STR_GRAPH_SleepFlags] = SF = new gGraph(STR_GRAPH_SleepFlags, GraphView, STR_TR_EventFlags, STR_TR_EventFlags, default_height);
    sleepFlags = SF;
    SF->setPinned(true);

    // OSCAR's own analysis: its flags apart from the device's (hidden on days without any)
    gGraph *AF;
    graphlist[STR_GRAPH_AnalysisFlags] = AF = new gGraph(STR_GRAPH_AnalysisFlags, GraphView, AnalysisMark::title(tr("Flags")),
                                                         tr("Events found by OSCAR's own analysis (experimental)"), default_height);
    AF->setComputed(true);

    // Build union of channels with actual data across all loaded machines.
    // Empty set (no machines/data loaded) means all channel graphs will be created.
    QSet<ChannelID> availableChannels;
    for (auto * mach : p_profile->m_machlist) {
        for (ChannelID code : mach->availableChannels(0)) {
            availableChannels.insert(code);
        }
    }

    //============================================
    // Create graphs from 'interesting' CPAP codes
    //
    // If this list of codes is changed, you must
    // also adjust the standard and advanced graph
    // order at the beginning of daily.cpp.
    //============================================
    const ChannelID cpapcodes[] = {
        CPAP_FlowRate, CPAP_Pressure, CPAP_Leak, CPAP_FLG, CPAP_Snore, CPAP_TidalVolume,
        CPAP_MaskPressure, CPAP_RespRate, CPAP_MinuteVent, CPAP_PTB, PRS1_PeakFlow, CPAP_RespEvent, CPAP_Ti, CPAP_Te,
        CPAP_IE, SLEEP_Stage, POS_Inclination, POS_Orientation, POS_Movement, CPAP_Test1,
        Prisma_ObstructLevel, Prisma_rRMV, Prisma_rMVFluctuation, Prisma_PressureMeasured, Prisma_FlowFull
        ,  BMC_PressureWave, BMC_FlowAbnormality, BMC_IE_Ratio
        ,  AN_FLScore, AN_GlasgowIndex
        ,  RMVENT_AlvMinVent, RMVENT_SpontCyc, RMVENT_SpontTrig
        #if defined(STEADY_BREATHING)
        ,    CPAP_SteadyBreathing
        #endif

    };

    // Create graphs from the cpap code list
    int cpapsize = sizeof(cpapcodes) / sizeof(ChannelID);

    for (int i=0; i < cpapsize; ++i) {
        ChannelID code = cpapcodes[i];
        if (!availableChannels.isEmpty() && !availableChannels.contains(code)) continue;
        QString cpap_label = schema::channel[code].code();
        DEBUGXD O(i) O(code) O(cpap_label);
        if (graphlist.contains(cpap_label)) {
            // Ignores duplicates labels (e.g., Prisma ones undefined in tests).
            // Otherwise, it leads to segmentation faults during cleanup.
            qDebug() << "Ignoring duplicate code at offset" << i << code << cpap_label;
            continue;
        }
        gGraph *made = graphlist[schema::channel[code].code()] = new gGraph(schema::channel[code].code(), GraphView, schema::channel[code].label(), channelInfo(code), default_height);
        if (schema::channel[code].isComputed()) {   // OSCAR's own: marked, and named in full in the list
            made->setComputed(true);
            made->setListName(schema::channel[code].fullname());
        }
//        qDebug() << "Creating graph for code" << code << schema::channel[code].code();
    }

    const ChannelID oximetercodes[] = {
        OXI_Pulse, OXI_SPO2, OXI_Perf, OXI_Plethy, OXI_NasalFlow, AW_RespRate, AW_HRV
    };

    // Add graphs from the Oximeter code list
    int oxisize = sizeof(oximetercodes) / sizeof(ChannelID);

    //int oxigrp=p_profile->ExistsAndTrue("SyncOximetry") ? 0 : 1; // Contemplating killing this setting...
    for (int i=0; i < oxisize; ++i) {
        ChannelID code = oximetercodes[i];
        if (!availableChannels.isEmpty() && !availableChannels.contains(code)) continue;
        gGraph *made = graphlist[schema::channel[code].code()] = new gGraph(schema::channel[code].code(), GraphView, schema::channel[code].label(), channelInfo(code), default_height);
        if (schema::channel[code].isComputed()) {   // OSCAR's own: marked, and named in full in the list
            made->setComputed(true);
            made->setListName(schema::channel[code].fullname());
        }
    }

    // Check for some impossible conditions
    if ( p_profile == nullptr ) {
        qDebug() << "In daily, p_profile is NULL";
        return;
    }
    else if (p_profile->general == nullptr ) {
        qDebug() << "In daily, p_profile->general is NULL";
        return;
    }

    // Decide whether we are using AHI or RDI and create graph for the one we are using
    if (p_profile->general->calculateRDI()) {
        AHI=new gGraph(STR_GRAPH_AHI, GraphView,STR_TR_RDI, channelInfo(CPAP_RDI), default_height);
    } else {
        AHI=new gGraph(STR_GRAPH_AHI, GraphView,STR_TR_AHI, channelInfo(CPAP_AHI), default_height);
    }

    graphlist[STR_GRAPH_AHI] = AHI;

    // Event breakdown graph
    graphlist[STR_GRAPH_EventBreakdown] = GAHI = new gGraph(STR_GRAPH_EventBreakdown, snapGV,tr("Breakdown"),tr("events"),172);
    gSegmentChart * evseg=new gSegmentChart(GST_Pie);
    evseg->AddSlice(CPAP_Hypopnea,QColor(0x40,0x40,0xff,0xff),STR_TR_H);
    evseg->AddSlice(CPAP_ObstructiveHypopnea,QColor(0x30,0x90,0xd0,0xff),STR_TR_OH);
    evseg->AddSlice(CPAP_CentralHypopnea,QColor(0xd0,0x60,0xd0,0xff),STR_TR_CH);
    evseg->AddSlice(CPAP_Apnea,QColor(0x20,0x80,0x20,0xff),STR_TR_UA);
    evseg->AddSlice(CPAP_Obstructive,QColor(0x40,0xaf,0xbf,0xff),STR_TR_OA);
    evseg->AddSlice(CPAP_ClearAirway,QColor(0xb2,0x54,0xcd,0xff),STR_TR_CA);
    evseg->AddSlice(CPAP_AllApnea,QColor(0x40,0xaf,0xbf,0xff),STR_TR_A);
    evseg->AddSlice(CPAP_RERA,QColor(0xff,0xff,0x80,0xff),STR_TR_RE);
    evseg->AddSlice(CPAP_NRI,QColor(0x00,0x80,0x40,0xff),STR_TR_NR);
    evseg->AddSlice(CPAP_FlowLimit,QColor(0x40,0x40,0x40,0xff),STR_TR_FL);
    evseg->AddSlice(CPAP_SensAwake,QColor(0x40,0xC0,0x40,0xff),STR_TR_SA);
    if (AppSetting->userEventPieChart()) {
        evseg->AddSlice(CPAP_UserFlag1,QColor(0xe0,0xe0,0xe0,0xff),tr("UF1"));
        evseg->AddSlice(CPAP_UserFlag2,QColor(0xc0,0xc0,0xe0,0xff),tr("UF2"));
    }

    GAHI->AddLayer(evseg);
    GAHI->setMargins(0,0,0,0);

    // Add event flags to the event flags graph
    gFlagsGroup *fg=new gFlagsGroup();
    sleepFlagsGroup = fg;
    SF->AddLayer(fg);

    SF->setBlockZoom(true);
    SF->AddLayer(new gShadowArea());
    SF->AddLayer(new gLabelArea(fg),LayerLeft,gYAxis::Margin);
    SF->AddLayer(new gXAxis(COLOR_Text,false),LayerBottom,0,gXAxis::Margin);

    gFlagsGroup *afg = new gFlagsGroup(true);
    analysisFlagsGroup = afg;
    analysisFlags = AF;
    AF->AddLayer(afg);
    AF->setBlockZoom(true);
    AF->AddLayer(new gShadowArea());
    AF->AddLayer(new gLabelArea(afg),LayerLeft,gYAxis::Margin);
    AF->AddLayer(new gXAxis(COLOR_Text,false),LayerBottom,0,gXAxis::Margin);


    // Now take care of xgrid/yaxis labels for all graphs

    // The following list contains graphs that don't have standard xgrid/yaxis labels
    QStringList skipgraph;
    skipgraph.push_back(STR_GRAPH_EventBreakdown);
    skipgraph.push_back(STR_GRAPH_SleepFlags);
    skipgraph.push_back(STR_GRAPH_AnalysisFlags);
    skipgraph.push_back(STR_GRAPH_TAP);
    skipgraph.push_back(STR_GRAPH_SleepStage);

    QHash<QString, gGraph *>::iterator it;

    for (it = graphlist.begin(); it != graphlist.end(); ++it) {
        if (skipgraph.contains(it.key())) continue;
        it.value()->AddLayer(new gXGrid());
    }


    gLineChart *l = new gLineChart(CPAP_FlowRate,false,false);
    if (gGraph *FRW = graphlist.value(schema::channel[CPAP_FlowRate].code())) {
        // under the trace: where the device and OSCAR's analysis disagree
        m_differenceOverlay = new gDifferenceOverlay();
        FRW->AddLayer(m_differenceOverlay);
        FRW->AddLayer(l);
        l->setMinimumHeight(80);      // set the layer height to 80. or about 130 graph height.
//      FRW->AddLayer(AddOXI(new gLineOverlayBar(OXI_SPO2Drop, COLOR_SPO2Drop, STR_TR_O2)));
    } else {
        delete l; l = nullptr;
    }

    bool square=AppSetting->squareWavePlots();
    gLineChart *pc = nullptr;
    if (gGraph *g = graphlist.value(schema::channel[CPAP_Pressure].code())) {
        pc = new gLineChart(CPAP_Pressure, square);
        g->AddLayer(pc);
      //  g->AddLayer(AddCPAP(new gLineOverlayBar(CPAP_Ramp, COLOR_Ramp, schema::channel[CPAP_Ramp].label(), FT_Span)));
        pc->addPlot(CPAP_EPAP, square);
        pc->addPlot(CPAP_IPAPLo, square);
        pc->addPlot(CPAP_IPAP, square);
        pc->addPlot(CPAP_IPAPHi, square);
        pc->addPlot(CPAP_EEPAP, square);
        pc->addPlot(CPAP_PressureSet, false);
        pc->addPlot(CPAP_EPAPSet, false);
        pc->addPlot(CPAP_IPAPSet, false);
    }

    // Create Timea at Pressure graph
    gGraph * TAP2;
    graphlist[STR_GRAPH_TAP] = TAP2 = new gGraph(STR_GRAPH_TAP, GraphView, tr("Time at Pressure"), tr("Time at Pressure"), default_height);
    MinutesAtPressure * map;
    TAP2->AddLayer(map = new MinutesAtPressure());
    TAP2->AddLayer(new gLabelArea(map),LayerLeft,gYAxis::Margin);
    TAP2->AddLayer(new gXAxisPressure(),LayerBottom,gXAxisPressure::Margin);
    TAP2->setBlockSelect(true);

    // Fill in the AHI graph
    if (p_profile->general->calculateRDI()) {
        AHI->AddLayer(new gLineChart(CPAP_RDI, square));
//        AHI->AddLayer(AddCPAP(new AHIChart(QColor("#37a24b"))));
    } else {
        AHI->AddLayer(new gLineChart(CPAP_AHI, square));
    }

    // this is class wide because the leak redline can be reset in preferences..
    // Better way would be having a search for linechart layers in graphlist[...]
    if (gGraph *g = graphlist.value(schema::channel[CPAP_Leak].code())) {
        leakchart=new gLineChart(CPAP_Leak, square);
  //    g->AddLayer(AddCPAP(new gLineOverlayBar(CPAP_LargeLeak, COLOR_LargeLeak, STR_TR_LL, FT_Span)));
        leakchart->addPlot(CPAP_LeakTotal, square);
        leakchart->addPlot(CPAP_MaxLeak, square);
//      schema::channel[CPAP_Leak].setUpperThresholdColor(Qt::red);
//      schema::channel[CPAP_Leak].setLowerThresholdColor(Qt::green);
        g->AddLayer(leakchart);
    }
    //LEAK->AddLayer(AddCPAP(new gLineChart(CPAP_Leak, COLOR_Leak,square)));
    //LEAK->AddLayer(AddCPAP(new gLineChart(CPAP_MaxLeak, COLOR_MaxLeak,square)));
    if (auto *g = graphlist.value(schema::channel[CPAP_Snore].code())) g->AddLayer(new gLineChart(CPAP_Snore, true));
    if (auto *g = graphlist.value(schema::channel[BMC_FlowAbnormality].code())) g->AddLayer(new gLineChart(BMC_FlowAbnormality, square));
    if (auto *g = graphlist.value(schema::channel[BMC_PressureWave].code())) g->AddLayer(new gLineChart(BMC_PressureWave, square));
    if (auto *g = graphlist.value(schema::channel[BMC_IE_Ratio].code())) g->AddLayer(new gLineChart(BMC_IE_Ratio, square));
    if (auto *g = graphlist.value(schema::channel[CPAP_PTB].code())) g->AddLayer(new gLineChart(CPAP_PTB, square));
    if (auto *g = graphlist.value(schema::channel[PRS1_PeakFlow].code())) g->AddLayer(new gLineChart(PRS1_PeakFlow, square));

    if (auto *g = graphlist.value(schema::channel[Prisma_ObstructLevel].code())) g->AddLayer(new gLineChart(Prisma_ObstructLevel, square));
    if (auto *g = graphlist.value(schema::channel[Prisma_PressureMeasured].code())) g->AddLayer(new gLineChart(Prisma_PressureMeasured, square));
    if (auto *g = graphlist.value(schema::channel[Prisma_rRMV].code())) g->AddLayer(new gLineChart(Prisma_rRMV, square));
    if (auto *g = graphlist.value(schema::channel[Prisma_rMVFluctuation].code())) g->AddLayer(new gLineChart(Prisma_rMVFluctuation, square));
    if (auto *g = graphlist.value(schema::channel[Prisma_FlowFull].code())) g->AddLayer(new gLineChart(Prisma_FlowFull, square));
    #if defined(STEADY_BREATHING)
    if (AppSetting->steadyBreathing()==SB_ACTIVE) {
        if (auto *g = graphlist.value(schema::channel[CPAP_SteadyBreathing].code())) g->AddLayer(new gLineChart(CPAP_SteadyBreathing, false));
    }
    #endif
    if (auto *g = graphlist.value(schema::channel[CPAP_Test1].code())) g->AddLayer(new gLineChart(CPAP_Test1, square));
    //graphlist[schema::channel[CPAP_Test2].code()]->AddLayer(new gLineChart(CPAP_Test2, square));


    gLineChart *lc = nullptr;
    if (auto *g = graphlist.value(schema::channel[CPAP_MaskPressure].code())) g->AddLayer(new gLineChart(CPAP_MaskPressure, false));
    if (auto *g = graphlist.value(schema::channel[CPAP_RespRate].code())) g->AddLayer(lc=new gLineChart(CPAP_RespRate, square));

    if (auto *g = graphlist.value(schema::channel[POS_Inclination].code())) g->AddLayer(new gLineChart(POS_Inclination));
    if (auto *g = graphlist.value(schema::channel[POS_Orientation].code())) g->AddLayer(new gLineChart(POS_Orientation));
    if (auto *g = graphlist.value(schema::channel[POS_Movement].code())) {
        g->AddLayer(new gLineChart(POS_Movement));
        g->AddLayer(new gSessionBarLayer());
    }

    if (auto *g = graphlist.value(schema::channel[CPAP_MinuteVent].code())) {
        g->AddLayer(lc=new gLineChart(CPAP_MinuteVent, square));
        lc->addPlot(CPAP_TgMV, square);
    }

    if (auto *g = graphlist.value(schema::channel[CPAP_TidalVolume].code())) {
        g->AddLayer(lc=new gLineChart(CPAP_TidalVolume, square));
        //lc->addPlot(CPAP_Test2,COLOR_DarkYellow,square);
    }

    //graphlist[schema::channel[CPAP_TidalVolume].code()]->AddLayer(AddCPAP(new gLineChart("TidalVolume2", square)));
    if (auto *g = graphlist.value(schema::channel[CPAP_FLG].code())) g->AddLayer(new gLineChart(CPAP_FLG, true));
    // a sleep screener's nasal flow (Contec RS01): breathing in is up
    if (auto *g = graphlist.value(schema::channel[OXI_NasalFlow].code())) g->AddLayer(new gLineChart(OXI_NasalFlow, false));
    if (auto *g = graphlist.value(schema::channel[AN_FLScore].code())) {
        g->AddLayer(new gLineChart(AN_FLScore, false));
        g->setForceMinY(0);
        g->setForceMaxY(1);
    }
    if (auto *g = graphlist.value(schema::channel[AN_GlasgowIndex].code())) {
        gLineChart *glasgow = new gLineChart(AN_GlasgowIndex, false);
        if (p_profile && p_profile->analysis->showGlasgowAdapted()) glasgow->addPlot(AN_GlasgowAdapted, false);   // on request
        g->AddLayer(glasgow);
        g->setForceMinY(0);
    }
    for (auto it = graphlist.cbegin(); it != graphlist.cend(); ++it) it.value()->setHelpKey(helpKeyForGraph(it.key()));
    //graphlist[schema::channel[CPAP_RespiratoryEvent].code()]->AddLayer(AddCPAP(new gLineChart(CPAP_RespiratoryEvent, true)));
    if (auto *g = graphlist.value(schema::channel[CPAP_IE].code())) g->AddLayer(lc=new gLineChart(CPAP_IE, false));      // this should be inverse of supplied value
    if (auto *g = graphlist.value(schema::channel[CPAP_Te].code())) g->AddLayer(lc=new gLineChart(CPAP_Te, false));
    if (auto *g = graphlist.value(schema::channel[CPAP_Ti].code())) g->AddLayer(lc=new gLineChart(CPAP_Ti, false));
    //lc->addPlot(CPAP_Test2,COLOR:DarkYellow,square);

    // ResMed bilevel/iVAPS ventilation waveforms
    if (auto *g = graphlist.value(schema::channel[RMVENT_AlvMinVent].code())) g->AddLayer(new gLineChart(RMVENT_AlvMinVent, square));
    if (auto *g = graphlist.value(schema::channel[RMVENT_SpontCyc].code())) g->AddLayer(new gLineChart(RMVENT_SpontCyc, square));
    if (auto *g = graphlist.value(schema::channel[RMVENT_SpontTrig].code())) g->AddLayer(new gLineChart(RMVENT_SpontTrig, square));

    if (auto *g = graphlist.value(schema::channel[SLEEP_Stage].code())) {
        gSleepStageChart *ss = new gSleepStageChart(SLEEP_Stage);
        g->AddLayer(ss);
        g->AddLayer(new gLabelArea(ss), LayerLeft, gYAxis::Margin);
        g->AddLayer(new gXAxis(), LayerBottom, 0, gXAxis::Margin);
    }

//    gLineOverlaySummary *los1=new gLineOverlaySummary(STR_UNIT_EventsPerHour,5,-4);
//    gLineOverlaySummary *los2=new gLineOverlaySummary(STR_UNIT_EventsPerHour,5,-4);
//    graphlist[schema::channel[OXI_Pulse].code()]->AddLayer(AddOXI(los1->add(new gLineOverlayBar(OXI_PulseChange, COLOR_PulseChange, STR_TR_PC,FT_Span))));
//    graphlist[schema::channel[OXI_Pulse].code()]->AddLayer(AddOXI(los1));
//    graphlist[schema::channel[OXI_SPO2].code()]->AddLayer(AddOXI(los2->add(new gLineOverlayBar(OXI_SPO2Drop, COLOR_SPO2Drop, STR_TR_O2,FT_Span))));
//    graphlist[schema::channel[OXI_SPO2].code()]->AddLayer(AddOXI(los2));

    if (auto *g = graphlist.value(schema::channel[OXI_Pulse].code())) {
        g->AddLayer(new gLineChart(OXI_Pulse, square));
        g->AddLayer(new gSessionBarLayer());
    }
    if (auto *g = graphlist.value(schema::channel[OXI_SPO2].code())) {
        auto *spo2 = new gLineChart(OXI_SPO2, true);
        m_desatFill = new gDesatFill(spo2);   // the desaturations' areas under the line
        g->AddLayer(m_desatFill);
        g->AddLayer(spo2);
        g->AddLayer(new gSessionBarLayer());
    }
    if (auto *g = graphlist.value(schema::channel[OXI_Perf].code())) g->AddLayer(new gLineChart(OXI_Perf, false));
    if (auto *g = graphlist.value(schema::channel[OXI_Plethy].code())) g->AddLayer(new gLineChart(OXI_Plethy, false));
    if (auto *g = graphlist.value(schema::channel[AW_RespRate].code())) g->AddLayer(new gLineChart(AW_RespRate, square));
    if (auto *g = graphlist.value(schema::channel[AW_HRV].code())) g->AddLayer(new gLineChart(AW_HRV, square));


    // Fix me
//    gLineOverlaySummary *los3=new gLineOverlaySummary(STR_UNIT_EventsPerHour,5,-4);
//    graphlist["INTPULSE"]->AddLayer(AddCPAP(los3->add(new gLineOverlayBar(OXI_PulseChange, COLOR_PulseChange, STR_TR_PC,FT_Span))));
//    graphlist["INTPULSE"]->AddLayer(AddCPAP(los3));
//    graphlist["INTPULSE"]->AddLayer(AddCPAP(new gLineChart(OXI_Pulse, square)));
//    gLineOverlaySummary *los4=new gLineOverlaySummary(STR_UNIT_EventsPerHour,5,-4);
//    graphlist["INTSPO2"]->AddLayer(AddCPAP(los4->add(new gLineOverlayBar(OXI_SPO2Drop, COLOR_SPO2Drop, STR_TR_O2,FT_Span))));
//    graphlist["INTSPO2"]->AddLayer(AddCPAP(los4));
//    graphlist["INTSPO2"]->AddLayer(AddCPAP(new gLineChart(OXI_SPO2, true)));

    if (auto *g = graphlist.value(schema::channel[CPAP_PTB].code())) g->setForceMaxY(100);
    if (auto *g = graphlist.value(schema::channel[OXI_SPO2].code())) g->setForceMaxY(100);

    for (it = graphlist.begin(); it != graphlist.end(); ++it) {
        if (skipgraph.contains(it.key())) continue;

        it.value()->AddLayer(new gYAxis(),LayerLeft,gYAxis::Margin);
        it.value()->AddLayer(new gXAxis(),LayerBottom,0,gXAxis::Margin);
    }

    if (p_profile->cpap->showLeakRedline()) {
        schema::channel[CPAP_Leak].setUpperThreshold(p_profile->cpap->leakRedline());
    } else {
        schema::channel[CPAP_Leak].setUpperThreshold(0); // switch it off
    }

    layout->layout();

    QTextCharFormat format = ui->calendar->weekdayTextFormat(Qt::Saturday);
    format.setForeground(QBrush(COLOR_Black, Qt::SolidPattern));
    ui->calendar->setWeekdayTextFormat(Qt::Saturday, format);
    ui->calendar->setWeekdayTextFormat(Qt::Sunday, format);

    Qt::DayOfWeek dow=firstDayOfWeekFromLocale();

    ui->calendar->setFirstDayOfWeek(dow);

    ui->tabWidget->setCurrentWidget(widget);

    connect(webView,SIGNAL(anchorClicked(QUrl)),this,SLOT(Link_clicked(QUrl)));

    int ews=p_profile->general->eventWindowSize();
    ui->evViewSlider->setValue(ews);
    ui->evViewLCD->display(ews);


    icon_on=new QIcon(":/icons/session-on.png");
    icon_off=new QIcon(":/icons/session-off.png");
    icon_up_down=new QIcon(":/icons/up-down.png");
    icon_warning=new QIcon(":/icons/warning.png");

    auto *comboDelegate = new ComboCheckDelegate(this);
    ui->graphCombo->view()->setItemDelegate(comboDelegate);
    ui->eventsCombo->view()->setItemDelegate(new ComboCheckDelegate(this));

    ui->splitter->setVisible(false);

#ifndef REMOVE_FITNESS
#else // REMOVE_FITNESS
        // hide the parent widget to make the gridlayout invisible
        QWidget *myparent ;
        myparent = ui->bioMetrics->parentWidget();
        if(myparent) myparent->hide();
#endif

    GraphView->setEmptyImage(QPixmap(":/icons/logo-md.png"));
    GraphView->setEmptyText(STR_Empty_NoData);
    previous_date=QDate();

    ui->calButton->setChecked(AppSetting->calendarVisible() ? true : false);
    on_calButton_toggled(AppSetting->calendarVisible());

    // manual scoring: the hatch of excluded stretches on every graph, the edited events on flow and flags
    m_scoringDrawn = QSharedPointer<ManualScoring::Result>::create();
    for (auto it = graphlist.cbegin(); it != graphlist.cend(); ++it) {
        if (it.key() == STR_GRAPH_EventBreakdown) continue;   // not a time graph
        // the boxes on the flows scored by hand: the CPAP's and a sleep screener's nasal flow
        const bool flow = it.key() == STR_GRAPH_FlowRate || it.key() == STR_GRAPH_Oxi_NasalFlow;
        const bool markers = flow || it.key() == STR_GRAPH_SleepFlags;
        // each flow its own events: the CPAP's on the flow rate, a screener's on the nasal flow
        const auto source = it.key() == STR_GRAPH_FlowRate ? gManualScoringLayer::Source::Cpap
                          : it.key() == STR_GRAPH_Oxi_NasalFlow ? gManualScoringLayer::Source::Screener : gManualScoringLayer::Source::Any;
        it.value()->AddLayer(new gManualScoringLayer(m_scoringDrawn, markers, flow, source));
    }
    GraphView->setScoringResult(m_scoringDrawn);
    GraphView->setScoringLimits([this](const ScoringResize::Target &t) { return scoringLimits(t); });

    GraphView->resetLayout();
    GraphView->SaveDefaultSettings();
    GraphView->LoadSettings("Daily");
    {   // a layout saved earlier has them in the middle; moved once, then the order is the user's
        const QString done = QStringLiteral("DailyComputedGraphsLast");
        if (!p_profile->ExistsAndTrue(done)) {
            GraphView->moveComputedGraphsLast({ STR_GRAPH_AnalysisFlags });
            p_profile->Set(done, true);
        }
    }

    connect(GraphView, SIGNAL(updateCurrentTime(double)), this, SLOT(on_LineCursorUpdate(double)));
    connect(GraphView, SIGNAL(updateRange(double,double)), this, SLOT(on_RangeUpdate(double,double)));
    connect(GraphView, SIGNAL(GraphsChanged()), this, SLOT(updateGraphCombo()));
    connect(GraphView, &gGraphView::eventTypesChanged, this, &Daily::syncEventsCombo);

    // Watch for focusOut events on the JournalNotes widget
    ui->JournalNotes->installEventFilter(this);
//    qDebug() << "Finished making new Daily object";
//    sleep(3);
    // Time alignment: the Align bar above the graphs and the Align button on the bottom bar
    m_alignSession = new TimeAlignSession(nullptr, this);
    m_alignBar = new TimeAlignBar(this);
    m_alignBar->hide();
    ui->verticalLayout_3->insertWidget(ui->verticalLayout_3->indexOf(ui->graphMainArea), m_alignBar);

    alignButton = new QPushButton(tr("Align"), this);
    alignButton->setObjectName(QStringLiteral("alignButton"));
    alignButton->setCheckable(true);
    alignButton->setToolTip(tr("Line up an oximeter or other device with the CPAP data for this night"));
    alignButton->hide();
    if (auto *bar = qobject_cast<QBoxLayout *>(ui->frame->layout())) {
        bar->insertWidget(bar->indexOf(ui->graphHelp), alignButton);
    }
    connect(alignButton, &QPushButton::clicked, this, &Daily::onAlignButtonClicked);

    // The "OSCAR analysis" switch: shows or hides OSCAR's own analysis on every page
    analysisButton = new QPushButton(tr("OSCAR analysis"), this);
    analysisButton->setObjectName(QStringLiteral("analysisButton"));
    analysisButton->setCheckable(true);
    analysisButton->setChecked(analysis::analysisShown());
    if (auto *bar = qobject_cast<QBoxLayout *>(ui->frame->layout())) {
        bar->insertWidget(bar->indexOf(ui->graphHelp), analysisButton);
    }
    connect(analysisButton, &QPushButton::toggled, this, &Daily::analysisToggled);
    analysisButton->setMinimumWidth(analysisButton->sizeHint().width());   // never "OSC/R" (Windows)

    // Manual scoring: the button next to Align, a banner above the graphs while it is on
    scoringButton = new QPushButton(tr("Scoring"), this);
    scoringButton->setObjectName(QStringLiteral("scoringButton"));
    scoringButton->setCheckable(true);
    scoringButton->setToolTip(tr("Correct the device's apneas and hypopneas by hand"));
    scoringButton->setMinimumWidth(scoringButton->sizeHint().width());
    if (auto *bar = qobject_cast<QBoxLayout *>(ui->frame->layout())) {
        bar->insertWidget(bar->indexOf(ui->graphHelp), scoringButton);
    }
    // the banner: the hint, and stepping through the events of one type in a fixed window
    // like the Align bar: a light fill with a border, the title in bold, the text black (doctor 2026-10-16)
    m_scoringBanner = new QFrame(this);
    m_scoringBanner->setObjectName(QStringLiteral("scoringBanner"));
    m_scoringBanner->setStyleSheet(QStringLiteral("#scoringBanner { background: #E8F5E9; border: 1px solid #81C784; border-radius: 4px; }"
                                                  " #scoringBanner QLabel { color: black; }"));
    {
        auto *row = new QHBoxLayout(m_scoringBanner);
        row->setContentsMargins(6, 3, 6, 3);
        auto *title = new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Scoring mode").toHtmlEscaped()), m_scoringBanner);
        row->addWidget(title);
        auto *hint = new QLabel(tr("drag across the flow graph to mark a stretch, drag an edge to change it, or right-click an event · Esc to leave"), m_scoringBanner);
        hint->setWordWrap(true);
        row->addWidget(hint, 1);
        m_scoringType = new QComboBox(m_scoringBanner);
        m_scoringType->setObjectName(QStringLiteral("scoringType"));
        m_scoringType->view()->window()->installEventFilter(this);
        row->addWidget(m_scoringType);
        auto *prev = new QToolButton(m_scoringBanner);
        prev->setObjectName(QStringLiteral("scoringPrev"));
        prev->setText(QStringLiteral("◀"));
        prev->setToolTip(tr("Previous event of this type"));
        row->addWidget(prev);
        auto *next = new QToolButton(m_scoringBanner);
        next->setObjectName(QStringLiteral("scoringNext"));
        next->setText(QStringLiteral("▶"));
        next->setToolTip(tr("Next event of this type"));
        row->addWidget(next);
        m_scoringWindow = new QComboBox(m_scoringBanner);
        m_scoringWindow->setObjectName(QStringLiteral("scoringWindow"));
        m_scoringWindow->view()->window()->installEventFilter(this);
        for (int minutes : { 1, 3, 5, 10 }) m_scoringWindow->addItem(tr("%1 min").arg(minutes), minutes);
        m_scoringWindow->setCurrentIndex(1);   // 3 minutes, as six 30-second epochs
        row->addWidget(m_scoringWindow);
        // the type repeated for each new selection, and the box that keeps it from repeating
        m_repeatLabel = new QLabel(m_scoringBanner);
        m_repeatLabel->setObjectName(QStringLiteral("scoringRepeat"));
        row->addWidget(m_repeatLabel);
        m_noRepeat = new QCheckBox(tr("Do not repeat"), m_scoringBanner);
        m_noRepeat->setObjectName(QStringLiteral("scoringNoRepeat"));
        m_noRepeat->setChecked(AppSetting->scoringNoRepeat());
        row->addWidget(m_noRepeat);
        connect(m_noRepeat, &QCheckBox::toggled, this, [this](bool on) {
            AppSetting->setScoringNoRepeat(on);
            if (on) setRepeatType(0);
        });
        connect(prev, &QToolButton::clicked, this, [this]() { stepScoring(false); });
        connect(next, &QToolButton::clicked, this, [this]() { stepScoring(true); });
    }
    setRepeatType(0);
    m_scoringBanner->hide();
    ui->verticalLayout_3->insertWidget(ui->verticalLayout_3->indexOf(ui->graphMainArea), m_scoringBanner);

    // the event window (how far the graphs zoom around an event) in a bar above the graphs, where zoom is looked for
    auto *eventWindowBar = new QWidget(this);
    eventWindowBar->setObjectName(QStringLiteral("eventWindowBar"));
    {
        auto *row = new QHBoxLayout(eventWindowBar);
        row->setContentsMargins(6, 2, 6, 2);
        ui->label_7->setText(tr("Event window, min:"));
        // the slider about a third of the bar (doctor 2026-10-22: half the screen is too far for the
        // mouse); a minute less / more on either side of the minutes, which can be typed
        ui->evViewSlider->setMinimumWidth(140);
        ui->evViewSlider->setMaximumWidth(300);   // 2026-10-23: shorter still, the hand reaches ~20 min
        ui->evViewLCD->hide();
        auto *less = new QToolButton(eventWindowBar);
        less->setObjectName(QStringLiteral("eventWindowLess"));
        less->setText(QStringLiteral("◀"));
        less->setToolTip(tr("One minute less"));
        auto *more = new QToolButton(eventWindowBar);
        more->setObjectName(QStringLiteral("eventWindowMore"));
        more->setText(QStringLiteral("▶"));
        more->setToolTip(tr("One minute more"));
        m_eventWindowBox = new QSpinBox(eventWindowBar);
        m_eventWindowBox->setObjectName(QStringLiteral("eventWindowMinutes"));
        m_eventWindowBox->setRange(ui->evViewSlider->minimum(), ui->evViewSlider->maximum());
        m_eventWindowBox->setValue(ui->evViewSlider->value());
        m_eventWindowBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_eventWindowBox->setKeyboardTracking(false);   // "15" is 15 minutes, not 1 and then 15
        m_eventWindowBox->setAlignment(Qt::AlignCenter);
        m_eventWindowBox->setToolTip(tr("Type the minutes"));
        row->addWidget(ui->label_7);
        row->addWidget(ui->evViewSlider, 1);
        row->addWidget(less);
        row->addWidget(m_eventWindowBox);
        row->addWidget(more);
        // back to the whole night in one click (doctor 2026-10-23: otherwise many right clicks or Esc held)
        auto *wholeNight = new QToolButton(eventWindowBar);
        wholeNight->setObjectName(QStringLiteral("wholeNight"));
        wholeNight->setText(tr("Whole night"));
        wholeNight->setToolTip(tr("Show the whole night: undo all zooming"));
        row->addSpacing(6);
        row->addWidget(wholeNight);
        connect(wholeNight, &QToolButton::clicked, this, [this]() {
            GraphView->ResetBounds();
            GraphView->timedRedraw(0);
        });
        connect(less, &QToolButton::clicked, this, [this]() { ui->evViewSlider->setValue(ui->evViewSlider->value() - 1); });
        connect(more, &QToolButton::clicked, this, [this]() { ui->evViewSlider->setValue(ui->evViewSlider->value() + 1); });
        connect(m_eventWindowBox, &QSpinBox::valueChanged, ui->evViewSlider, &QSlider::setValue);
        connect(ui->evViewSlider, &QSlider::valueChanged, m_eventWindowBox, [this](int v) {
            const QSignalBlocker block(m_eventWindowBox);
            m_eventWindowBox->setValue(v);
        });
        // where the shown window sits in the night; drag it to move through the night
        m_nightScroll = new QScrollBar(Qt::Horizontal, eventWindowBar);
        m_nightScroll->setObjectName(QStringLiteral("nightScroll"));
        m_nightScroll->setEnabled(false);
        row->addSpacing(12);
        row->addWidget(m_nightScroll, 2);
        connect(m_nightScroll, &QScrollBar::valueChanged, this, [this](int value) {
            const QPair<qint64, qint64> shown = shownRange();
            if (shown.second <= shown.first || m_nightLast <= m_nightFirst) return;
            const QPair<qint64, qint64> r = scrolledRange(m_nightFirst, shown.first, shown.second, value);
            GraphView->SetXBounds(r.first, r.second);
        });
        connect(GraphView, &gGraphView::XBoundsChanged, this, &Daily::updateNightScroll);
    }
    // always the first row above the graphs: the Align and scoring bars open under it
    ui->verticalLayout_3->insertWidget(ui->verticalLayout_3->indexOf(m_alignBar), eventWindowBar);
    // the rows either side line up (doctor 2026-10-23): the event window as tall as the date row on
    // the left, the session bar under the sidebar as tall as the bar under the graphs
    eventWindowBar->setFixedHeight(qMax(ui->calNavWidget->height(), eventWindowBar->sizeHint().height()));
    ui->calNavWidget->setFixedHeight(eventWindowBar->height());
    const int bottom = qMax(sessionbar->minimumHeight(), ui->frame->sizeHint().height());
    sessionbar->setFixedHeight(bottom);
    ui->frame->setFixedHeight(bottom);
    connect(scoringButton, &QPushButton::toggled, this, &Daily::onScoringButtonToggled);
    // the switches under the graphs: blue with white text while on, like the Overview's sets (doctor 2026-10-23)
    for (QPushButton *b : { alignButton, analysisButton, scoringButton }) b->setStyleSheet(OverviewPresets::buttonStyle(QStringLiteral("QPushButton")));
    ui->treeWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->treeWidget, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTreeWidgetItem *item = ui->treeWidget->itemAt(pos);
        Day *day = p_profile->GetDay(previous_date);   // an oximeter-only night has stretches too
        if (!item || !day) return;
        QMenu menu(this);
        const bool isNode = item->type() == ScoringMenus::kTreeNodeType;
        const bool isEdit = !isNode && item->parent() && item->parent()->type() == ScoringMenus::kTreeNodeType;
        if (!isNode && !isEdit) return;
        QAction *act = menu.addAction(isNode ? tr("Undo all scoring of this night") : tr("Undo this change"));
        if (menu.exec(ui->treeWidget->viewport()->mapToGlobal(pos)) != act) return;
        if (isNode) {
            if (QMessageBox::question(this, tr("Manual scoring"), tr("Undo all manual scoring of this night?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            ManualScoring::clearDay(day);
        } else {
            ManualScoring::undoEdit(day, item->data(0, ScoringMenus::kEditIdRole).toLongLong());
        }
        scoringChanged();
    });
    connect(GraphView, &gGraphView::scoringRangeSelected, this, &Daily::onScoringRange);
    connect(GraphView, &gGraphView::scoringContextRequested, this, &Daily::onScoringContext);
    connect(GraphView, &gGraphView::scoringResized, this, &Daily::onScoringResized);
    connect(GraphView, &gGraphView::scoringModeExitRequested, this, [this]() { scoringButton->setChecked(false); });

    connect(m_alignSession, &TimeAlignSession::offsetChanged, this, &Daily::onAlignOffsetChanged);
    connect(m_alignBar, &TimeAlignBar::deviceChosen, this, &Daily::onAlignDeviceChosen);
    connect(m_alignBar, &TimeAlignBar::nudgeRequested, this, &Daily::onAlignNudge);
    connect(m_alignBar, &TimeAlignBar::sameAsLastNightRequested, this, &Daily::onAlignSameAsLastNight);
    connect(m_alignBar, &TimeAlignBar::moreOptionsRequested, this, &Daily::onAlignMoreOptions);
    connect(m_alignBar, &TimeAlignBar::saveRequested, this, &Daily::onAlignSave);
    connect(m_alignBar, &TimeAlignBar::cancelRequested, this, &Daily::onAlignCancel);
    connect(GraphView, &gGraphView::alignDragStarted, this, &Daily::onAlignDragStarted);
    connect(GraphView, &gGraphView::alignDragMoved, this, &Daily::onAlignDragMoved);
    connect(GraphView, &gGraphView::alignDragFinished, this, &Daily::onAlignDragFinished);
    connect(GraphView, &gGraphView::alignNudge, this, &Daily::onAlignNudge);
    connect(GraphView, &gGraphView::alignAccept, this, &Daily::onAlignSave);
    connect(GraphView, &gGraphView::alignCancel, this, &Daily::onAlignCancel);
    connect(GraphView, &gGraphView::alignRequestedForGraph, this, &Daily::onAlignRequestedForGraph);
    GraphView->setAlignMenuPredicate([this](gGraph *g) {
        Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;
        for (Machine *mach : alignCandidates(day)) {
            if (alignTargetGraphs(mach, day).contains(g->name())) return true;
        }
        return false;
    });

    saveGraphLayoutSettings=nullptr;
    dailySearchTab = new DailySearchTab(this,ui->searchTab,ui->tabWidget);
    htmlLsbSectionHeaderInit(false);
#ifndef REMOVE_FITNESS
    set_ZombieUI(0,true);
#endif
    HelpTips::attachAll(this, QStringLiteral("daily"));
}

Daily::~Daily()
{
    disconnect(GraphView, SIGNAL(updateCurrentTime(double)), this, SLOT(on_LineCursorUpdate(double)));
    disconnect(GraphView, SIGNAL(updateRange(double,double)), this, SLOT(on_RangeUpdate(double,double)));
    disconnect(GraphView, SIGNAL(GraphsChanged()), this, SLOT(updateGraphCombo()));

    disconnect(sessionbar, SIGNAL(sessionClicked(Session*)), this, SLOT(doToggleSession(Session*)));
    disconnect(webView,SIGNAL(anchorClicked(QUrl)),this,SLOT(Link_clicked(QUrl)));
    ui->JournalNotes->removeEventFilter(this);

    if (previous_date.isValid()) {
        Unload(previous_date);
    }

    // Save graph orders and pin status, etc...
    GraphView->SaveSettings("Daily");

    delete ui;
    delete icon_on;
    delete icon_off;
    delete icon_up_down;
    delete icon_warning;
    if (saveGraphLayoutSettings!=nullptr) delete saveGraphLayoutSettings;
    delete dailySearchTab;
}

void Daily::showEvent(QShowEvent *)
{
//    qDebug() << "Start showEvent in Daily object";
//    sleep(3);
    RedrawGraphs();
//    qDebug() << "Finished showEvent  Daily object";
//    sleep(3);
}

bool Daily::rejectToggleSessionEnable( Session*sess) {
    if (!sess) return true;
    if (p_profile->cpap->clinicalMode()) {
       QMessageBox mbox(QMessageBox::Warning, tr("Clinical Mode"), tr(" Disabling Sessions requires Permissive Mode be set in OSCAR Preferences in the Clinical tab."), QMessageBox::Ok  , this);
            mbox.exec();
            return true;
    }
    sess->setEnabled(!sess->enabled());
    if (mainwin) mainwin->updateAnalysis();   // the day's analysis no longer counts that session
    return false;
}

void Daily::doToggleSession(Session * sess)
{
    if (rejectToggleSessionEnable( sess) ) return;
    LoadDate(previous_date);
    mainwin->getOverview()->graphView()->dataChanged();
    mainwin->GenerateStatistics();
}

void Daily::Link_clicked(const QUrl &url)
{
    QString code=url.toString().section("=",0,0).toLower();
    QString data=url.toString().section("=",1);
    SessionID sid=data.toUInt();
    Day *day=nullptr;

    if (code == "scoring") {   // the manual scoring block: jump to, undo one, or clear all
        Day *sday = p_profile->GetDay(previous_date);   // an oximeter-only night has stretches too
        if (!sday) return;
        QString what = data;   // "clear", or an edit's link
        qint64 id = 0;
        parseScoringLink(url, &what, &id);
        if (what == QLatin1String("clear")) {
            if (QMessageBox::question(this, tr("Manual scoring"), tr("Undo all manual scoring of this night?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            ManualScoring::clearDay(sday);
            scoringChanged();
            return;
        }
        for (Session *s : sday->sessions) {
            for (const ManualScoring::Edit &e : ManualScoringRepository::editsForSession(ManualScoring::keyOf(s))) {
                if (e.id != id) continue;
                if (what == QLatin1String("undo")) {
                    ManualScoring::undoEdit(sday, id);
                    scoringChanged();
                } else {   // jump: a minute either side, on the graphs' clock
                    const qint64 c = s->correctionMs();
                    GraphView->SetXBounds(e.startMs + c - 60000, e.endMs + c + 60000);
                }
                return;
            }
        }
        return;
    }
    if (code=="togglecpapsession") { // Enable/Disable CPAP session
        day=p_profile->GetDay(previous_date,MT_CPAP);
        if (!day) return;
        Session *sess=day->find(sid, MT_CPAP);
//        int i=webView->page()->mainFrame()->scrollBarMaximum(Qt::Vertical)-webView->page()->mainFrame()->scrollBarValue(Qt::Vertical);
        if (rejectToggleSessionEnable( sess) ) return;

        // Reload day
        keepSidebarScroll();   // the list stays where it was, not back at the top
        LoadDate(previous_date);
        mainwin->getOverview()->graphView()->dataChanged();
        mainwin->GenerateStatistics();   // its disabled sessions and compliance change too
  //      webView->page()->mainFrame()->setScrollBarValue(Qt::Vertical, webView->page()->mainFrame()->scrollBarMaximum(Qt::Vertical)-i);
    } else  if (code=="toggleoxisession") { // Enable/Disable Oximetry session
        day=p_profile->GetDay(previous_date,MT_OXIMETER);
        if (!day) return;
        Session *sess=day->find(sid, MT_OXIMETER);
//        int i=webView->page()->mainFrame()->scrollBarMaximum(Qt::Vertical)-webView->page()->mainFrame()->scrollBarValue(Qt::Vertical);
        if (rejectToggleSessionEnable( sess) ) return;

        // Reload day
        keepSidebarScroll();   // the list stays where it was, not back at the top
        LoadDate(previous_date);
        mainwin->getOverview()->graphView()->dataChanged();
        mainwin->GenerateStatistics();   // its disabled sessions and compliance change too
  //      webView->page()->mainFrame()->setScrollBarValue(Qt::Vertical, webView->page()->mainFrame()->scrollBarMaximum(Qt::Vertical)-i);
    } else  if (code=="togglestagesession") { // Enable/Disable Sleep Stage session
        day=p_profile->GetDay(previous_date,MT_SLEEPSTAGE);
        if (!day) return;
        Session *sess=day->find(sid, MT_SLEEPSTAGE);
        if (rejectToggleSessionEnable( sess) ) return;
        keepSidebarScroll();   // the list stays where it was, not back at the top
        LoadDate(previous_date);
        mainwin->getOverview()->graphView()->dataChanged();
        mainwin->GenerateStatistics();   // its disabled sessions and compliance change too
    } else  if (code=="togglepositionsession") { // Enable/Disable Position session
        day=p_profile->GetDay(previous_date,MT_POSITION);
        if (!day) return;
        Session *sess=day->find(sid, MT_POSITION);
        if (rejectToggleSessionEnable( sess) ) return;
        keepSidebarScroll();   // the list stays where it was, not back at the top
        LoadDate(previous_date);
        mainwin->getOverview()->graphView()->dataChanged();
        mainwin->GenerateStatistics();   // its disabled sessions and compliance change too
    } else if (code=="cpap")  {
        day=p_profile->GetDay(previous_date,MT_CPAP);
        if (day) {
            Session *sess=day->machine(MT_CPAP)->sessionlist[sid];
            if (sess && sess->enabled()) {
                GraphView->SetXBounds(sess->first(),sess->last());
            }
        }
    } else if (code=="oxi") {
        day=p_profile->GetDay(previous_date,MT_OXIMETER);
        if (day) {
            Session *sess=day->machine(MT_OXIMETER)->sessionlist[sid];
            if (sess && sess->enabled()) {
                GraphView->SetXBounds(sess->first(),sess->last());
            }
        }

    } else if (code=="event")  {
        if (QTreeWidgetItem *node = treeNodeFor(ui->treeWidget, sid)) {
            ui->treeWidget->collapseAll();
            ui->treeWidget->expandItem(node);
            QTreeWidgetItem *wi=node->child(0);
            ui->treeWidget->setCurrentItem(wi);
            ui->tabWidget->setCurrentIndex(1);
        } else {
            mainwin->Notify(tr("No %1 events are recorded this day").arg(schema::channel[sid].fullname()),"",1500);
        }
    } else if (code=="graph") {
        qDebug() << "Select graph " << data;
    } else if (code=="analysis") {   // "Show differences"
        if (m_analysisTab) ui->tabWidget->setCurrentWidget(m_analysisTab);
    } else if (code=="align") {      // the analysis suggests an oximeter clock offset
        Day *d = p_profile->GetDay(previous_date);
        Machine *oxi = d ? d->machine(MT_OXIMETER) : nullptr;
        if (oxi && m_analysisResult.hasOffsetHint) {
            startAlign(oxi);
            if (m_alignSession->isActive()) m_alignSession->nudge(m_analysisResult.offsetHintMs);
        }
    } else if (code=="leftsidebarenable") {
        leftSideBarEnable.toggleBit(data.toInt());
        int bits = 0;
        for (int i = 0; i < leftSideBarEnable.size(); i++)
            if (leftSideBarEnable.testBit(i)) bits |= (1 << i);
        AppSetting->setLeftSideBarEnable(bits);
        LoadDate(previous_date);
    } else {
        qDebug() << "Clicked on" << code << data;
    }
}

void Daily::ReloadGraphs()
{
    // The graphs are about to be rebuilt; a pending preview cannot survive that.
    if (m_alignSession && m_alignSession->isActive()) {
        m_alignSession->cancel();
        stopAlign();
    }
    PERF_TIMER_SCOPE("ReloadGraphs");

//    qDebug() << "Start ReloadGraphs  Daily object";
//    sleep(3);
    GraphView->setDay(nullptr);

    ui->splitter->setVisible(true);
    QDate d;

    if (previous_date.isValid()) {
        d=previous_date;
        //Unload(d);
    }
    QDate lastcpap = p_profile->LastDay(MT_CPAP);
    QDate lastoxi = p_profile->LastDay(MT_OXIMETER);

    d = qMax(lastcpap, lastoxi);

    if (!d.isValid()) {
        d=ui->calendar->selectedDate();
    }
    on_calendar_currentPageChanged(d.year(),d.month());
    // this fires a signal which unloads the old and loads the new
    ui->calendar->blockSignals(true);
    ui->calendar->setSelectedDate(d);
    ui->calendar->blockSignals(false);
    Load(d);
    ui->calButton->setText(QLocale().toString(ui->calendar->selectedDate(), MedDateFormat));
    graphView()->redraw();
//    qDebug() << "Finished ReloadGraphs in Daily object";
//    sleep(3);
}

void Daily::updateLeftSidebar() {
    if (webView && !htmlLeftHeader.isEmpty())
        setSidebarHtml(getLeftSidebar(true));
}

void Daily::hideSpaceHogs()
{
    if (AppSetting->calendarVisible()) {
        ui->calendarFrame->setVisible(false);
    }
    if (AppSetting->showPieChart()) {
        setSidebarHtml(getLeftSidebar(false));
    }
}
void Daily::showSpaceHogs()
{
    if (AppSetting->calendarVisible()) {
        ui->calendarFrame->setVisible(true);
    }
    if (AppSetting->showPieChart()) {
        setSidebarHtml(getLeftSidebar(true));
    }
}

void Daily::on_calendar_currentPageChanged(int year, int month)
{
    QDate d(year,month,1);
    int dom=d.daysInMonth();

    for (int i=1;i<=dom;i++) {
        d=QDate(year,month,i);
        this->UpdateCalendarDay(d);
    }
}

QTreeWidgetItem *Daily::treeNodeFor(QTreeWidget *tree, ChannelID code)
{
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = tree->topLevelItem(i);
        if (item->data(0, kTreeChannelRole).isValid() && item->data(0, kTreeChannelRole).toUInt() == code) return item;
    }
    return nullptr;
}

void Daily::UpdateEventsTree(QTreeWidget *tree, Day *day, bool analysisShown)
{
    PERF_TIMER_SCOPE("Daily::UpdateEventsTree");
    DEBUGXD O("Daily::UpdateEventsTree") O(tree) O(day);
    tree->clear();
    if (!day) return;

    tree->setColumnCount(1); // 1 visible common.. (1 hidden)
    // Disable automatic sorting of the top-level items
    tree->setSortingEnabled(false);

    QTreeWidgetItem *root=nullptr;
    QHash<ChannelID,QTreeWidgetItem *> mcroot;
    QHash<ChannelID,int> mccnt;
    QList<EventTreeWidgetItem> all_events;

    qint64 drift=0;
    // Get post-context preference for event display
    double event_post_context_secs=p_profile->cpap->eventPostcontext();
    DEBUGXD Q(event_post_context_secs);

    quint32 chantype = schema::FLAG | schema::SPAN | schema::MINOR_FLAG;
    if (p_profile->general->showUnknownFlags()) chantype |= schema::UNKNOWN;
    QList<ChannelID> chans = day->getSortedMachineChannels(chantype);
    chans.removeIf([analysisShown](ChannelID c) { return !channelShown(c, analysisShown); });

    int sessnum = 0;
    // Go through all the enabled sessions of the day
    qint64 max_t_post_context = 0;
    for (QList<Session *>::iterator s=day->begin();s!=day->end();++s) {
        Session * sess = *s;
        if (!sess->enabled()) {
            qDebug() << "Daily::UpdateEventsTree() session" << sessnum << sess->session() << "starts"
                     << QDateTime::fromSecsSinceEpoch(sess->first()/1000).toString("yyyy-MM-dd HH:mm:ss") << "is not enabled";
            continue;
        }

        // For each session, go through all the channels
        QHash<ChannelID,QVector<EventList *> >::iterator m;
         for (int c=0; c < chans.size(); ++c) {
            ChannelID code = chans.at(c);
            m = sess->eventlist.find(code);
            if (m == sess->eventlist.end()) continue;

            drift=sess->correctionMs();

            // Prepare title for this code, if there are any events
            QTreeWidgetItem *mcr;
            if (mcroot.find(code)==mcroot.end()) {
                // the device's events as it recorded them (manual scoring has its own group); the analysis' own
                EventDataType fCnt = schema::channel[code].isComputed() ? day->count(code) : day->deviceCount(code);
                int cnt=fCnt;
//                if (cnt != fCnt) {
//                    qDebug() << "Daily::UpdateEventsTree() counting for" << code << "got" << cnt << "(int) events, EventDataType value for fCnt"
//                             << qSetRealNumberPrecision(9) << fCnt;
//                    qDebug() << "UpdateEventsTree session" << ++sessnum << sess->session() << "type" << sess->machine()->type() << "starts"//                           << QDateTime::fromSecsSinceEpoch(sess->first()/1000).toString("yyyy-MM-dd HH:mm:ss");
//                }
                if (!cnt) continue; // If no events than don't bother showing..
                const bool computed = schema::channel[code].isComputed();
                QString st = computed ? analysis::channelBaseName(code) : eventTreeName(code);
                st+=" ";
                if (cnt==1) st+=tr("%1 event").arg(cnt);
                else st+=tr("%1 events").arg(cnt);

                QStringList l(st);
                l.append("");
                mcroot[code]=mcr=new QTreeWidgetItem(root,l);
                mcr->setData(0, kTreeChannelRole, code);
                mccnt[code]=0;
            } else {
                mcr=mcroot[code];
            }

            // number of digits required for count depends on total for day
            int numDigits = ceil(log10((schema::channel[code].isComputed() ? day->count(code) : day->deviceCount(code)) + 1));

            // Now we go through the event list for the *session* (not for the day)
            for (int z=0;z<m.value().size();z++) {
                EventList & ev=*(m.value()[z]);

                for (quint32 o=0;o<ev.count();o++) {
                    qint64 t=ev.time(o)+drift;

                    if ((code == CPAP_CSR) || (code == CPAP_PB)) { // center it in the middle of span
                        t -= float(ev.raw(o) / 2.0) * 1000.0;
                    }
                    // Add in postcontext to event display (e.g., 30 seconds)
                    // Note: a no-op by default (i.e., t_post_context = t)
                    qint64 t_post_context = t + (event_post_context_secs * 1000.0);
                    max_t_post_context = max(t_post_context, max_t_post_context);

                    QStringList a, a_all;
                    QDateTime d=QDateTime::fromMSecsSinceEpoch(t); // Localtime
                    QString s=QString("#%1: %2").arg((int)(++mccnt[code]),(int)numDigits,(int)10,QChar('0')).arg(d.toString("HH:mm:ss"));
                    QString s_all=QString("%1").arg(d.toString("HH:mm:ss"));
                    if (m.value()[z]->raw(o) > 0) {
                        QString duration_spec = QString(" (%3)").arg(m.value()[z]->raw(o));
                        s += duration_spec;
                        s_all += duration_spec;
                    }

                    a.append(s);
                    QTreeWidgetItem *item=new QTreeWidgetItem(a);
                    item->setData(0,Qt::UserRole,t_post_context);
                    mcr->addChild(item);

                    // Similarly add entry for consolidated node (the device's events only)
                    if (p_profile->cpap->consolidateEvents() && !schema::channel[code].isComputed()) {
                        s_all += " " + schema::channel[code].label();
                        a_all.append(s_all);
                        EventTreeWidgetItem item_all=EventTreeWidgetItem(a_all);
                        item_all.setData(0,Qt::UserRole,t_post_context);
                        all_events.append(item_all);
                    }
                }
            }
        }
    }
    // the device's event types first (sorted), OSCAR's analysis apart below
    QList<QTreeWidgetItem *> deviceNodes, analysisNodes;
    for (auto m = mcroot.cbegin(); m != mcroot.cend(); ++m) {
        (schema::channel[m.key()].isComputed() ? analysisNodes : deviceNodes) << m.value();
    }
    const auto byText = [](const QTreeWidgetItem *a, const QTreeWidgetItem *b) { return a->text(0) < b->text(0); };
    std::sort(deviceNodes.begin(), deviceNodes.end(), byText);
    std::sort(analysisNodes.begin(), analysisNodes.end(), byText);
    int cnt=0;
    for (QTreeWidgetItem *node : std::as_const(deviceNodes)) tree->insertTopLevelItem(cnt++, node);
    qDebug() << "Daily::UpdateEventsTree(): max_t_post_context:" << max_t_post_context;

    if (day->hasMachine(MT_CPAP) || day->hasMachine(MT_OXIMETER) || day->hasMachine(MT_POSITION)) {
        QTreeWidgetItem * start = new QTreeWidgetItem(QStringList(tr("Session Start Times")),eventTypeStart);
        QTreeWidgetItem * end = new QTreeWidgetItem(QStringList(tr("Session End Times")),eventTypeEnd);
        tree->insertTopLevelItem(cnt++ , start);
        tree->insertTopLevelItem(cnt++ , end);
        for (QList<Session *>::iterator s=day->begin(); s!=day->end(); ++s) {
            Session* sess = *s;
            if ( (sess->type() != MT_CPAP) && (sess->type() != MT_OXIMETER) && (sess->type() != MT_POSITION)) continue;
            QDateTime st = QDateTime::fromMSecsSinceEpoch(sess->first()); // Localtime
            QDateTime et = QDateTime::fromMSecsSinceEpoch(sess->last()); // Localtime

            QTreeWidgetItem * item = new QTreeWidgetItem(QStringList(st.toString("HH:mm:ss")));
            item->setData(0,Qt::UserRole, sess->first());
            start->addChild(item);

            item = new QTreeWidgetItem(QStringList(et.toString("HH:mm:ss")));
            item->setData(0,Qt::UserRole, sess->last());
            end->addChild(item);
        }
    }

    // Add consolidated list
    // Note: The test for consolidation is based on debugging output, so make
    // sure changes here are reflected in tests/eventstabtests.cpp. In addition,
    // mainwin is undefined during tests and access should be guarded elsewhere.
    qDebug() << "Daily::UpdateEventsTree(): consolidate:" << p_profile->cpap->consolidateEvents();
    if (p_profile->cpap->consolidateEvents()) {

        // Sort all items by date (e.g., so CA's interleaved w/ OA's, etc.)
        std::sort(all_events.begin(), all_events.end());

        // Number items to account for timestamp rank
        int numDigits_all=ceil(log10(all_events.count()+1));
        QStringList l_all=QStringList(tr("All"));
        EventTreeWidgetItem *all_numbered_events=new EventTreeWidgetItem(root,l_all);
        for (int event_num = 0; event_num < all_events.count(); event_num++) {
            // ex: "04:15:22 (12)" => "#16: 04:15:22 (12)"
            EventTreeWidgetItem child = all_events.at(event_num);
            QString label = child.text(0);
            QString new_label=QString("#%1: %2").arg((int)event_num + 1,(int)numDigits_all,(int)10,QChar('0')).arg(label);
            qDebug() << "Daily::UpdateEventsTree(): new_label:" << new_label;
            child.setText(0, new_label);
            all_numbered_events->addChild(new EventTreeWidgetItem(child));
        }

        // Add to control
        if (all_numbered_events->childCount()) {
            tree->insertTopLevelItem(cnt++,all_numbered_events);
        }
    }

    // OSCAR's analysis under its heading
    if (analysisShown && !analysisNodes.isEmpty()) {
        tree->addTopLevelItem(AnalysisMark::treeSeparator());   // the groups read apart (doctor 2026-10-23)
        tree->addTopLevelItem(AnalysisMark::treeHeading(tr("OSCAR analysis"), true));
        for (QTreeWidgetItem *node : std::as_const(analysisNodes)) tree->addTopLevelItem(node);
    } else {
        qDeleteAll(analysisNodes);
    }

    // the doctor's manual scoring last: click a row to go there, right-click to undo it
    if (QTreeWidgetItem *scoring = ScoringMenus::treeNode(ScoringMenus::editRows(day))) {
        tree->addTopLevelItem(AnalysisMark::treeSeparator());
        tree->addTopLevelItem(ManualMark::treeHeading(tr("Manual scoring")));   // green as everywhere
        tree->addTopLevelItem(scoring);
        scoring->setExpanded(true);
    }

    // Trace out event-type nodes
    qDebug() << "Daily::UpdateEventsTree(): final top-level items:";
    for (int level = 0; level < tree->topLevelItemCount(); level++) {
        qDebug() << "Daily::UpdateEventsTree(): " << tree->topLevelItem(level)->text(0);
    }
}

// Sets font appearence in calendar to reflect what data is present for that day.
void Daily::UpdateCalendarDay(QDate date)
{
    QFont font = ui->calendar->font();
    font.setPointSize(10);
    ui->calendar->setFont(font);

    QTextCharFormat charAttr;

    Day * cpapDay = p_profile->FindDay(date, MT_CPAP);
    bool hascpap = cpapDay != nullptr;
    bool hasoxi = p_profile->FindDay(date, MT_OXIMETER) != nullptr
                  || (cpapDay && (cpapDay->channelHasData(OXI_SPO2)
                                  || cpapDay->channelHasData(OXI_Pulse)
                                  || cpapDay->channelHasData(POS_Movement)));
    Day * journalDay = p_profile->FindDay(date, MT_JOURNAL);
    bool hasjournal = journalDay != nullptr;
    bool hasstage = p_profile->FindDay(date, MT_SLEEPSTAGE)!=nullptr;
    bool haspos = p_profile->FindDay(date, MT_POSITION)!=nullptr;

    bool hasbookmarks = hasjournal && journalDay->settingExists(Bookmark_Start)
                        && !journalDay->firstSession(MT_JOURNAL)->settings[Bookmark_Start].toList().isEmpty();

    charAttr.setFontWeight(QFont::DemiBold);        // Make everything a little darker

    if (hascpap) {
        if (hasoxi) {
            charAttr.setForeground(QBrush(COLOR_Red, Qt::SolidPattern)); // CPAP + Oxi
        } else {
            charAttr.setForeground(QBrush(COLOR_Blue, Qt::SolidPattern)); // CPAP, no Oxi
        }
        charAttr.setFontWeight(QFont::Black);        // Make everything a little darker
    } else if (hasoxi) {
        charAttr.setForeground(QBrush(COLOR_DarkGreen, Qt::SolidPattern)); // Oxi, no CPAP
        charAttr.setFontWeight(QFont::Black);        // Make everything a little darker
    }

    if (hasjournal) {
        charAttr.setFontUnderline(true);            // has sleep position info
    }

    if (hasbookmarks) {
        charAttr.setFontItalic(true);               // has bookmarks
    }

    if (hasstage) {
        charAttr.setBackground(QBrush(COLOR_Cyan, Qt::SolidPattern)); // has staging
    }

    if (haspos) {
        charAttr.setFontOverline(true);            // has sleep position info
    }

    if (ManualScoring::hasEdits(p_profile->GetDay(date))) {
        charAttr.setBackground(QBrush(QColor(0xC8, 0xE6, 0xC9), Qt::SolidPattern));   // scored by hand
    }

    ui->calendar->setDateTextFormat(date, charAttr);
/***
    QTextCharFormat nodata;
    QTextCharFormat cpaponly;
    QTextCharFormat cpapjour;
    QTextCharFormat oxiday;
    QTextCharFormat oxicpap;
    QTextCharFormat jourday;
    QTextCharFormat stageday;

    cpaponly.setForeground(QBrush(COLOR_Blue, Qt::SolidPattern));
    cpaponly.setFontWeight(QFont::Normal);
    cpapjour.setForeground(QBrush(COLOR_Blue, Qt::SolidPattern));
    cpapjour.setFontWeight(QFont::Bold);
    cpapjour.setFontUnderline(true);
    oxiday.setForeground(QBrush(COLOR_Red, Qt::SolidPattern));
    oxiday.setFontWeight(QFont::Normal);
    oxicpap.setForeground(QBrush(COLOR_Red, Qt::SolidPattern));
    oxicpap.setFontWeight(QFont::Bold);
    stageday.setForeground(QBrush(COLOR_Magenta, Qt::SolidPattern));
    stageday.setFontWeight(QFont::Bold);
    jourday.setForeground(QBrush(COLOR_DarkYellow, Qt::SolidPattern));
    jourday.setFontWeight(QFont::Bold);
    nodata.setForeground(QBrush(COLOR_Black, Qt::SolidPattern));
    nodata.setFontWeight(QFont::Normal);

    bool hascpap = p_profile->FindDay(date, MT_CPAP)!=nullptr;
    bool hasoxi = p_profile->FindDay(date, MT_OXIMETER)!=nullptr;
    bool hasjournal = p_profile->FindDay(date, MT_JOURNAL)!=nullptr;
    bool hasstage = p_profile->FindDay(date, MT_SLEEPSTAGE)!=nullptr;
    bool haspos = p_profile->FindDay(date, MT_POSITION)!=nullptr;
    if (hascpap) {
        if (hasoxi) {
            ui->calendar->setDateTextFormat(date, oxicpap);
        } else if (hasjournal) {
            ui->calendar->setDateTextFormat(date, cpapjour);
        } else if (hasstage || haspos) {
            ui->calendar->setDateTextFormat(date, stageday);
        } else {
            ui->calendar->setDateTextFormat(date, cpaponly);
        }
    } else if (hasoxi) {
        ui->calendar->setDateTextFormat(date, oxiday);
    } else if (hasjournal) {
        ui->calendar->setDateTextFormat(date, jourday);
    } else if (hasstage) {
        ui->calendar->setDateTextFormat(date, oxiday);
    } else if (haspos) {
        ui->calendar->setDateTextFormat(date, oxiday);
    } else {
        ui->calendar->setDateTextFormat(date, nodata);
    }
//    if (hasjournal) {
//        ui->calendar->setDateTextFormat(date, cpapjour);
//    }
***/
    ui->calendar->setHorizontalHeaderFormat(QCalendarWidget::ShortDayNames);
}

// Refreshes the calendar appearance for a list of dates whose data has changed
// outside of the normal load/unload cycle (for example after a range purge).
void Daily::updateCalendarDays(const QList<QDate> &dates)
{
    for (const QDate &date : dates) {
        if (date.isValid())
            UpdateCalendarDay(date);
    }
}

void Daily::LoadDate(QDate date)
{
    DEBUGXD O("Daily::LoadDate") O(date);
    if (!date.isValid()) {
        qDebug() << "Daily::LoadDate(): LoadDate called with invalid date";
        return;
    }
    selectCalendarDate(date);
    on_calendar_selectionChanged();
}

QStringList Daily::standardGraphNames() { return standardGraphOrder; }

QString Daily::helpKeyForGraph(const QString &name)
{
    static const QHash<QString, QString> graphs {
        { STR_GRAPH_SleepFlags, "event_flags" }, { STR_GRAPH_AnalysisFlags, "an_flags" }, { STR_GRAPH_AHI, "ahi" },
        { STR_GRAPH_TAP, "pressure" },
    };
    const QString key = graphs.value(name);
    return key.isEmpty() ? Glossary::keyForChannel(schema::channel[name].id()) : key;
}

void Daily::LoadDateNow(QDate date)
{
    if (!date.isValid()) return;
    selectCalendarDate(date);
    on_ReloadDay();
}

void Daily::selectCalendarDate(QDate date)
{
    ui->calendar->blockSignals(true);
    if (date.month()!=previous_date.month()) {
        on_calendar_currentPageChanged(date.year(),date.month());
    }
    ui->calendar->setSelectedDate(date);
    ui->calendar->blockSignals(false);
}

void Daily::on_calendar_selectionChanged()
{
    QTimer::singleShot(0, this, SLOT(on_ReloadDay()));
}

void Daily::on_ReloadDay()
{
    static volatile bool inReload = false;

    // Every date change (calendar click, day arrows, LoadDate) arrives here.
    if (m_alignSession && m_alignSession->isActive() && previous_date.isValid()
            && (ui->calendar->selectedDate() != previous_date) && !finishAlign(true)) {
        QSignalBlocker block(ui->calendar);
        ui->calendar->setSelectedDate(previous_date);
        return;
    }

    if (inReload) {
        qDebug() << "Daily::on_ReloadDay(): attempt to renter on_ReloadDay()";
    }
    inReload = true;
    graphView()->releaseKeyboard();
    QElapsedTimer time;
    time_t unload_time, load_time, other_time;
    time.start();

    this->setCursor(Qt::BusyCursor);
    if (previous_date.isValid()) {
       // GraphView->fadeOut();
        Unload(previous_date);
    }

    unload_time=time.restart();
    //bool fadedir=previous_date < ui->calendar->selectedDate();
    Load(ui->calendar->selectedDate());
    load_time=time.restart();

    //GraphView->fadeIn(fadedir);
    applyAnalysisShown();   // the analysis graphs and tab follow the "OSCAR analysis" switch
    // a scoring change reloaded the same night: the graphs stay where they were
    if (m_keepRange.second > m_keepRange.first && previous_date == m_keepRangeDate) {
        GraphView->SetXBounds(m_keepRange.first, m_keepRange.second);
    }
    m_keepRange = { 0, 0 };
    GraphView->redraw();
    ui->calButton->setText(QLocale().toString(ui->calendar->selectedDate(), MedDateFormat));
    ui->calendar->setFocus(Qt::ActiveWindowFocusReason);

#ifndef REMOVE_FITNESS
    ui->weightSpinBox->setDecimals(WEIGHT_SPIN_BOX_DECIMALS);
#endif
    this->setCursor(Qt::ArrowCursor);
    other_time=time.restart();

    qDebug() << "Daily::on_ReloadDay(): Page change time (in ms): Unload ="<<unload_time<<"Load =" << load_time << "Other =" << other_time;
    inReload = false;
}
void Daily::ResetGraphLayout()
{
    GraphView->resetLayout();
}
void Daily::ResetGraphOrder(int type)
{
    if (type == 0) {  // Auto order
        Day * day = p_profile->GetDay(previous_date,MT_CPAP);

        int cpapMode = day->getCPAPMode();
        //    qDebug() << "Daily::ResetGraphOrder(): cpapMode" << cpapMode;

        if (useAdvancedGraphs.contains(cpapMode))
            GraphView->resetGraphOrder(true, advancedGraphOrder);
        else
            GraphView->resetGraphOrder(true, standardGraphOrder);
    } else if (type == 2) { // Advanced order
        GraphView->resetGraphOrder(true, advancedGraphOrder);
    } else {                // type == 1, standard order
        GraphView->resetGraphOrder(true, standardGraphOrder);
    }

    // Enable all graphs (make them not hidden)
    showAllGraphs(true);
    showAllEvents(true);

    // Reset graph heights (and repaint)
    ResetGraphLayout();
}

void Daily::graphtogglebutton_toggled(bool b)
{
    Q_UNUSED(b)
    for (int i=0;i<GraphView->size();i++) {
        QString title=(*GraphView)[i]->title();
        (*GraphView)[i]->setVisible(GraphToggles[title]->isChecked());
    }
    GraphView->updateScale();
    GraphView->redraw();
}

QString Daily::getSessionInformation(Day * day)
{
    QString html;
    if (!day) return html;

    htmlLsbSectionHeader(html,tr("Session Information"),LSB_SESSION_INFORMATION );
    if (!leftSideBarEnable[LSB_SESSION_INFORMATION] ) {
        html+="<hr/>"; // Have sep at the end of sections.
        return html;
    }
    html+="<table cellpadding=0 cellspacing=0 border=0 width=100%>";
    html+="<tr><td colspan=5 align=center>&nbsp;</td></tr>";
    QFontMetrics FM(*defaultfont);

    QDateTime fd,ld;
    //bool corrupted_waveform=false;

    QString type;

    QHash<MachineType, Machine *>::iterator mach_end = day->machines.end();
    QHash<MachineType, Machine *>::iterator mi;

    for (mi = day->machines.begin(); mi != mach_end; ++mi) {
        if (mi.key() == MT_JOURNAL) continue;
        html += "<tr><td colspan=5 align=center><i>";
        switch (mi.key()) {
            case MT_CPAP: type="cpap";
                html+=tr("CPAP Sessions");
                break;
            case MT_OXIMETER: type="oxi";
                html+=tr("Oximetry Sessions");
                break;
            case MT_SLEEPSTAGE: type="stage";
                html+=tr("Sleep Stage Sessions");
                break;
            case MT_POSITION: type="position";
                html+=tr("Position Sensor Sessions");
                break;

            default:
                type="unknown";
                html+=tr("Unknown Session");
                break;
        }
        html+="</i></td></tr>\n";
        html+=QString("<tr>"
                      "<td>"+STR_TR_On+"</td>"
                      "<td>"+STR_TR_Date+"</td>"
                      "<td>"+STR_TR_Start+"</td>"
                      "<td>"+STR_TR_End+"</td>"
                      "<td>"+tr("Duration")+"</td></tr>");

        QList<Session *> sesslist = day->getSessions(mi.key(), true);

        for (QList<Session *>::iterator s=sesslist.begin(); s != sesslist.end(); ++s) {
            /*
            if (((*s)->type() == MT_CPAP) &&
                ((*s)->settings.find(CPAP_BrokenWaveform) != (*s)->settings.end()))
                    corrupted_waveform=true;
            */

            fd=QDateTime::fromSecsSinceEpoch((*s)->first()/1000L);
            ld=QDateTime::fromSecsSinceEpoch((*s)->last()/1000L);
            int len=(*s)->length()/1000L;
            int h=len/3600;
            int m=(len/60) % 60;
            int s1=len % 60;

            Session *sess=*s;

            QString tooltip = tr("Click to %1 this session.").arg(sess->enabled() ? tr("disable") : tr("enable"));
            html+=QString("<tr><td colspan=5 align=center>%2</td></tr>"
                          "<tr>"
                          "<td width=26>"
#ifdef DITCH_ICONS
                          "[<a href='toggle"+type+"session=%1'><b title='"+tooltip+"'>%4</b></a>]"
#else
                          "<a href='toggle"+type+"session=%1'><img src='qrc:/icons/session-%4.png' title=\""+tooltip+"\"></a>"
#endif
                          "</td>"
                          "<td align=left>%5</td>"
                          "<td align=left>%6</td>"
                          "<td align=left>%7</td>"
                          "<td align=left>%3</td></tr>"
                          )
                    .arg((*s)->session())
                    .arg(tr("%1 Session #%2").arg((*s)->machine()->loaderName()).arg((*s)->session(),8,10,QChar('0')))
                    .arg(tr("%1h %2m %3s").arg(h,2,10,QChar('0')).arg(m,2,10,QChar('0')).arg(s1,2,10,QChar('0')))
                    .arg((sess->enabled() ? "on" : "off"))
                    .arg(fd.date().toString(QLocale::system().dateFormat(QLocale::ShortFormat)))
                    .arg(fd.toString("HH:mm:ss"))
                    .arg(ld.toString("HH:mm:ss"));



#ifdef SESSION_DEBUG
            for (int i=0; i< sess->session_files.size(); ++i) {
                html+=QString("<tr><td colspan=5 align=center>%1</td></tr>").arg(sess->session_files[i].section("/",-1));
            }
#endif
        }
    }

    /*
    if (corrupted_waveform) {
        html+=QString("<tr><td colspan=5 align=center><i>%1</i></td></tr>").arg(tr("One or more waveform record(s) for this session had faulty source data. Some waveform overlay points may not match up correctly."));
    }
    */
    html+="</table>";
    html+="<hr/>"; // Have sep at the end of sections.
    return html;
}

QString Daily::getMachineSettings(Day * day) {
    QString html;

    Machine * cpap = day->machine(MT_CPAP);
    if (cpap && day->hasEnabledSessions(MT_CPAP)) {
        CPAPLoader * loader = qobject_cast<CPAPLoader *>(cpap->loader());
        if (!loader) {
            htmlLsbSectionHeader(html,tr("DEVICE SETTINGS ERROR"),LSB_DEVICE_SETTINGS );
            return html;
        }
        htmlLsbSectionHeader(html,tr("Device Settings"),LSB_DEVICE_SETTINGS );
        if (!leftSideBarEnable[LSB_DEVICE_SETTINGS] ) {
            return html;
        }
        html+="<table cellpadding=0 cellspacing=0 border=0 width=100%>";
        if (day->noSettings(cpap)) {
            html+="<tr><td colspan=5 align=center><i><font color='red'>"+tr("<b>Please Note:</b> All settings shown below are based on assumptions that nothing has changed since previous days.")+"</font></i></td></tr>\n";
        } else {
            html+="<tr><td colspan=5>&nbsp;</td></tr>";
        }
        QString fmt = QString("<tr><td colspan=3 width='60%'><p title='%2'>%1</p></td><td colspan=2 width='40%'>%3</td></tr>");

        QMap<QString, QString> other;
        Session * sess = day->firstSession(MT_CPAP);

        QHash<ChannelID, QVariant>::iterator it;
        QHash<ChannelID, QVariant>::iterator it_end;
        if (sess) {
            it_end = sess->settings.end();
            it = sess->settings.begin();
        }
        QMap<int, QString> first;

        ChannelID cpapmode = loader->CPAPModeChannel();
        // a setting's name explains itself: mode, pressure relief, APAP range, ramp, pressures
        auto settingLabel = [&](ChannelID code) {
            QString key;
            if (code == cpapmode) key = QStringLiteral("mode");
            else if (code == loader->PresReliefMode() || code == loader->PresReliefLevel()) key = QStringLiteral("relief");
            else if (code == CPAP_PressureMin || code == CPAP_PressureMax) key = QStringLiteral("apap_range");
            else if (code == CPAP_RampTime || code == CPAP_RampPressure) key = QStringLiteral("ramp");
            else key = Glossary::keyForChannel(code);
            return HelpTips::term(schema::channel[code].label(), key);
        };
        schema::Channel & chan = schema::channel[cpapmode];
        first[cpapmode] = QString(fmt)
                .arg(settingLabel(cpapmode))
                .arg(chan.description())
                .arg(day->getCPAPModeStr());

        // The order in which to present pressure settings, which will appear first.
        QVector<ChannelID> first_channels = { cpapmode, CPAP_Pressure, CPAP_PressureMin, CPAP_PressureMax, CPAP_EPAP, CPAP_EPAPLo, CPAP_EPAPHi, CPAP_IPAP, CPAP_IPAPLo, CPAP_IPAPHi, CPAP_PS, CPAP_PSMin, CPAP_PSMax };

        if (sess) for (; it != it_end; ++it) {
            ChannelID code = it.key();

            // OXI_SPO2Drop is not a device setting: calcSPO2Drop() parks the calculated
            // SpO2 *baseline percentage* in session settings under that key (calcs.cpp).
            // Rendered here it picked up the flag channel's label and units and displayed
            // as "SD  96.00 Events/hr" — a percentage shown as an event rate.  The value is
            // presented properly as "SpO2 Baseline Used" in the Oximeter Information panel.
            if ((code <= 1) || (code == RMS9_MaskOnTime) || (code == CPAP_Mode) || (code == cpapmode)
                || (code == CPAP_SummaryOnly) || (code == OXI_SPO2Drop))
                continue;

            schema::Channel & chan = schema::channel[code];

            QString data;

            if (chan.datatype() == schema::LOOKUP) {
                int value = it.value().toInt();
                data = chan.option(value);
                if (data.isEmpty()) {
                    data = QString().number(value) + " " + chan.units();;
                }
            } else if (chan.datatype() == schema::BOOL) {
                data = (it.value().toBool() ? STR_TR_Yes : STR_TR_No);
            } else if (chan.datatype() == schema::DOUBLE) {
                data = QString().number(it.value().toDouble(),'f',2) + " "+chan.units();
            } else if (chan.datatype() == schema::DEFAULT) {
                // Check for any options that override the default numeric display.
                int value = it.value().toInt();
                data = chan.option(value);
                if (data.isEmpty()) {
                    data = QString().number(it.value().toDouble(),'f',2) + " "+chan.units();
                }
            } else {
                // INTEGER and anything else.  A registered option overrides the numeric
                // rendering, matching the DEFAULT branch above: an integer setting whose
                // zero means "disabled" (BMC ramp time, SleepStyle EPR level and humidity)
                // registers an option for it so it reads "Off" rather than "0 Minutes".
                // Channels with no options behave exactly as before.
                data = chan.option(it.value().toInt());
                if (data.isEmpty()) {
                    data = it.value().toString() + " "+ chan.units();
                }
            }
            if (code ==0xe202)      // Format EPR relief correctly
                data = formatRelief(data);

            QString tmp = QString(fmt)
                    .arg(settingLabel(code))
                    .arg(schema::channel[code].description())
                    .arg(data);
            if (first_channels.contains(code)) {
                first[code] = tmp;
            } else {
                other[schema::channel[code].label()] = tmp;
            }
        }

        // A setting the device reports for some nights only: the Prisma's softPAP lock comes
        // from its current configuration, so only nights since that last changed have it.
        // The other nights show a dash, so that the row doesn't come and go between days.
        if (sess && Prisma_SoftPAPLock != 0 && !sess->settings.contains(Prisma_SoftPAPLock)) {
            bool reported = false;
            for (Session *s : std::as_const(cpap->sessionlist)) {
                if (s->settings.contains(Prisma_SoftPAPLock)) {
                    reported = true;
                    break;
                }
            }
            if (reported) {
                const QString label = schema::channel[Prisma_SoftPAPLock].label();
                other[label] = QString(fmt).arg(label)
                        .arg(tr("Not known for this night: the device reports it only for nights since its settings were last changed."))
                        .arg(QStringLiteral("&mdash;"));
            }
        }

        // Put the pressure settings in order.
        for (auto & code : first_channels) {
            if (first.contains(code)) html += first[code];
        }

        // TODO: add logical (rather than alphabetical) ordering to this list, preferably driven by loader somehow
        for (QMap<QString,QString>::iterator it = other.begin(); it != other.end(); ++it) {
            html += it.value();
        }

        html+="</table>";
        html+="<hr/>\n";
    }
    return html;
}

QString Daily::getOximeterInformation(Day * day)
{
    QString html;
    Machine * oxi = day->machine(MT_OXIMETER);
    if (oxi && day->hasEnabledSessions(MT_OXIMETER)) {
        htmlLsbSectionHeader(html,tr("Oximeter Information"),LSB_OXIMETER_INFORMATION );
        if (!leftSideBarEnable[LSB_OXIMETER_INFORMATION] ) {
            return html;
        }
        html+="<table cellpadding=0 cellspacing=0 border=0 width=100%>";
//        html+="<tr><td colspan=5 align=center>&nbsp;</td></tr>";
        html+="<tr><td colspan=5 align=center>"+oxi->brand()+" "+oxi->model()+"</td></tr>\n";
//        html+="<tr><td colspan=5 align=center>&nbsp;</td></tr>";
        if (oxi->loaderName() == applehealth_class_name) {
            // Per-machine, since day->count() would fold in a CPAP's SpO2/pulse from the same day
            EventDataType spo2Count = 0, pulseCount = 0;
            for (auto & sess : day->sessions) {
                if (!sess->enabled() || sess->machine() != oxi) continue;
                spo2Count += sess->count(OXI_SPO2);
                pulseCount += sess->count(OXI_Pulse);
            }
            html+=QString("<tr><td colspan=3 width='60%'>%1</td><td colspan=2 width='40%'>%2</td></tr>").arg(tr("SpO2 spot checks")).arg(int(spo2Count));
            html+=QString("<tr><td colspan=3 width='60%'>%1</td><td colspan=2 width='40%'>%2</td></tr>").arg(tr("Pulse readings")).arg(int(pulseCount));
            html+=QString("<tr><td colspan=5><i>%1</i></td></tr>").arg(tr("Spot-check data; desaturation detection is not applicable"));
        } else {
            // Include SpO2 and PC drops per hour of Oximetry data in case CPAP data is missing.
            // OSCAR's classic drop count, named with its thresholds so that it is not taken for
            // the analysis panel's ODI.
            const QString drops = tr("SpO2 drops (classic, %1% for %2 s)")
                                      .arg(p_profile->oxi->spO2DropPercentage()).arg(p_profile->oxi->spO2DropDuration());
            html+=QString("<tr><td colspan=5 align=center>%1: %2 (%3%) %4/h</td></tr>").arg(drops).arg(day->count(OXI_SPO2Drop)).arg((100.0/day->hours(MT_OXIMETER)) * (day->sum(OXI_SPO2Drop)/3600.0),0,'f',2).arg((day->count(OXI_SPO2Drop)/day->hours(MT_OXIMETER)),0,'f',2);
            html+=QString("<tr><td colspan=5 align=center>%1: %2 (%3%) %4/h</td></tr>").arg(tr("Pulse Change events")).arg(day->count(OXI_PulseChange)).arg((100.0/day->hours(MT_OXIMETER)) * (day->sum(OXI_PulseChange)/3600.0),0,'f',2).arg((day->count(OXI_PulseChange)/day->hours(MT_OXIMETER)),0,'f',2);
            html+=QString("<tr><td colspan=5 align=center>%1: %2%</td></tr>").arg(tr("SpO2 Baseline Used")).arg(day->settings_wavg(OXI_SPO2Drop),0,'f',2); // CHECKME: Should this value be wavg OXI_SPO2 isntead?
        }
        html+="</table>\n";
        html+="<hr/>\n";
    }
    return html;
}

QString Daily::getCPAPInformation(Day * day)
{
    QString html;
    if (!day)
        return html;

    Machine * cpap = day->machine(MT_CPAP);
    if (!cpap) return html;

    MachineInfo info = cpap->getInfo();
    htmlLsbSectionHeader(html , info.brand ,LSB_MACHINE_INFO );
    if (!leftSideBarEnable[LSB_MACHINE_INFO] ) {
        return html;
    }
    html+="<table cellspacing=0 cellpadding=0 border=0 width='100%'>\n";

    QString tooltip=tr("Model %1 - %2").arg(info.modelnumber).arg(info.serial);
    tooltip=tooltip.replace(" ","&nbsp;");
    html+="<tr><td align=center><p title=\""+tooltip+"\">"+info.model+"</p></td></tr>\n";
    html+="<tr><td align=center>";

    html+=tr("PAP Mode: %1").arg(day->getCPAPModeStr())+"<br/>";
    html+= day->getPressureSettings();
    html+="</td></tr>\n";
    if (day->noSettings(cpap)) {
        html+=QString("<tr><td align=center><font color='red'><i>%1</i></font></td></tr>").arg(tr("(Mode and Pressure settings missing; yesterday's shown.)"));
    }

    html+="</table>\n";
    html+="<hr/>\n";
    return html;
}


QString Daily::getStatisticsInfo(Day * day)
{
    if (day == nullptr) return QString();

    Machine *cpap = day->machine(MT_CPAP);
//            *oxi = day->machine(MT_OXIMETER),
//            *pos = day->machine(MT_POSITION);

    int mididx=p_profile->general->prefCalcMiddle();
    SummaryType ST_mid = ST_AVG;

    if (mididx==0) ST_mid=ST_PERC;
    if (mididx==1) ST_mid=ST_WAVG;
    if (mididx==2) ST_mid=ST_AVG;

    float percentile=p_profile->general->prefCalcPercentile()/100.0;

    SummaryType ST_max=p_profile->general->prefCalcMax() ? ST_PERC : ST_MAX;
    const EventDataType maxperc=0.995F;

    QString midname;
    if (ST_mid==ST_WAVG) midname=STR_TR_WAvg;
    else if (ST_mid==ST_AVG) midname=STR_TR_Avg;
    else if (ST_mid==ST_PERC) midname=STR_TR_Med;

    QString html;

    htmlLsbSectionHeader(html,tr("Statistics"),LSB_STATISTICS );
    if (!leftSideBarEnable[LSB_STATISTICS] ) {
        return html;
    }
    html+="<table cellspacing=0 cellpadding=0 border=0 width='100%'>\n";
    html+=QString("<tr><td><b>%1</b></td><td align=right><b>%2</b></td><td align=right><b>%3</b></td><td align=right><b>%4</b></td><td align=right><b>%5</b></td></tr>")
            .arg(STR_TR_Channel)
            .arg(STR_TR_Min)
            .arg(midname)
            .arg(QString("%1%2").arg(percentile*100,0,'f',0).arg(STR_UNIT_Percentage))
            .arg(ST_max == ST_MAX?STR_TR_Max:QString("99.5%"));

    ChannelID chans[]={
        CPAP_Pressure,CPAP_PressureSet,CPAP_EPAP,CPAP_EPAPSet,CPAP_IPAP,CPAP_IPAPSet,CPAP_PS,CPAP_PTB,
        PRS1_PeakFlow,
        Prisma_ObstructLevel, Prisma_PressureMeasured, Prisma_rRMV, Prisma_rMVFluctuation,
        CPAP_MinuteVent, CPAP_RespRate, CPAP_RespEvent,CPAP_FLG,
        RMVENT_AlvMinVent, RMVENT_SpontCyc, RMVENT_SpontTrig,
        CPAP_Leak, CPAP_LeakTotal, CPAP_Snore,  CPAP_IE,  CPAP_Ti,CPAP_Te, CPAP_TgMV,
        CPAP_TidalVolume, OXI_Pulse, OXI_SPO2, POS_Inclination, POS_Orientation, POS_Movement
        #if defined(STEADY_BREATHING)
        , CPAP_SteadyBreathing
        #endif
    };
    int numchans=sizeof(chans)/sizeof(ChannelID);
    int ccnt=0;
    EventDataType tmp,med,perc,mx,mn;

    for (int i=0;i<numchans;i++) {

        ChannelID code=chans[i];

        if (!day->channelHasData(code))
            continue;

        QString tooltip=schema::channel[code].description();

        if (!schema::channel[code].units().isEmpty()) tooltip+=" ("+schema::channel[code].units()+")";
//        if (!schema::channel[code].units().isEmpty() && schema::channel[code].units() != "0")
//            tooltip+=" ("+schema::channel[code].units()+")";

        if (ST_max == ST_MAX) {
            mx=day->Max(code);
        } else {
            mx=day->percentile(code,maxperc);
        }

        mn=day->Min(code);
        perc=day->percentile(code,percentile);

        if (ST_mid == ST_PERC) {
            med=day->percentile(code,0.5);
            tmp=day->wavg(code);
            if (tmp>0 || mx==0) {
                tooltip+=QString("<br/>"+STR_TR_WAvg+": %1").arg(tmp,0,'f',2);
            }
        } else if (ST_mid == ST_WAVG) {
            med=day->wavg(code);
            tmp=day->percentile(code,0.5);
            if (tmp>0 || mx==0) {
                tooltip+=QString("<br/>"+STR_TR_Median+": %1").arg(tmp,0,'f',2);
            }
        } else if (ST_mid == ST_AVG) {
            med=day->avg(code);
            tmp=day->percentile(code,0.5);
            if (tmp>0 || mx==0) {
                tooltip+=QString("<br/>"+STR_TR_Median+": %1").arg(tmp,0,'f',2);
            }
        }

//        QString oldtip = tooltip;
        tooltip.replace("'", "&apos;");
//        qDebug() << schema::channel[code].label() << "old tooltip" << oldtip << "; new tooltip" << tooltip ;

        const QString helpKey = Glossary::keyForChannel(code);
        html+=QString("<tr><td align=left title='%6'>%1</td><td align=right>%2</td><td align=right>%3</td><td align=right>%4</td><td align=right>%5</td></tr>")
            .arg(helpKey.isEmpty() ? schema::channel[code].label() : HelpTips::term(schema::channel[code].label(), helpKey))
            .arg(mn,0,'f',2)
            .arg(med,0,'f',2)
            .arg(perc,0,'f',2)
            .arg(mx,0,'f',2)
            .arg(tooltip);
        ccnt++;

    }

    if (GraphView->isEmpty() && ((ccnt>0) || (cpap && day->summaryOnly()))) {
        html+="<tr><td colspan=5>&nbsp;</td></tr>\n";
        html+=QString("<tr><td colspan=5 align=center><i>%1</i></td></tr>").arg("<b>"+STR_MessageBox_PleaseNote+"</b> "+
                    tr("This day just contains summary data, only limited information is available."));
    } else if (cpap) {
        html+="<tr><td colspan=5>&nbsp;</td></tr>";

        if ((cpap->loaderName() == STR_MACH_ResMed) || ((cpap->loaderName() == STR_MACH_PRS1) && (p_profile->cpap->resyncFromUserFlagging()))) {
            int ttia = day->sum(AllAhiChannels);
            int h = ttia / 3600;
            int m = ttia / 60 % 60;
            int s = ttia % 60;
            if (ttia > 0) {
                html+="<tr><td colspan=3 align='left' bgcolor='white'><b>"+tr("Total time in apnea") +
                       QString("</b></td><td colspan=2 bgcolor='white'>%1</td></tr>").arg(QString::asprintf("%02i:%02i:%02i",h,m,s));
            }

        }
        float hours = day->hours(MT_CPAP);

        if (p_profile->cpap->showLeakRedline()) {
            float rlt = day->timeAboveThreshold(CPAP_Leak, p_profile->cpap->leakRedline()) / 60.0;
            float pc = 100.0 / hours * rlt;
            html+="<tr><td colspan=3 align='left' bgcolor='white'><b>"+tr("Time over leak redline")+
                    QString("</b></td><td colspan=2 bgcolor='white'>%1%</td></tr>").arg(pc, 0, 'f', 3);
        }
        int l = day->sum(CPAP_Ramp);

        if (l > 0) {
            html+="<tr><td colspan=3 align='left' bgcolor='white'>"+tr("Total ramp time")+
                    QString("</td><td colspan=2 bgcolor='white'>%1:%2:%3</td></tr>").arg(l / 3600, 2, 10, QChar('0')).arg((l / 60) % 60, 2, 10, QChar('0')).arg(l % 60, 2, 10, QChar('0'));
            float v = (hours - (float(l) / 3600.0));
            int q = v * 3600.0;
            html+="<tr><td colspan=3 align='left' bgcolor='white'>"+tr("Time outside of ramp")+
                    QString("</td><td colspan=2 bgcolor='white'>%1:%2:%3</td></tr>").arg(q / 3600, 2, 10, QChar('0')).arg((q / 60) % 60, 2, 10, QChar('0')).arg(q % 60, 2, 10, QChar('0'));

//            EventDataType hc = day->count(CPAP_Hypopnea) - day->countInsideSpan(CPAP_Ramp, CPAP_Hypopnea);
//            EventDataType oc = day->count(CPAP_Obstructive) - day->countInsideSpan(CPAP_Ramp, CPAP_Obstructive);

            //EventDataType tc = day->count(CPAP_Hypopnea) + day->count(CPAP_Obstructive);
//            EventDataType ahi = (hc+oc) / v;
            // Not sure if i was trying to be funny, and left on my replication of Devilbiss's bug here...  :P

//            html+="<tr><td colspan=3 align='left' bgcolor='white'>"+tr("AHI excluding ramp")+
//                    QString("</td><td colspan=2 bgcolor='white'>%1</td></tr>").arg(ahi, 0, 'f', 2);
        }

    }


    html+="</table>\n";
    html+="<hr/>\n";
    return html;
}

QString Daily::getEventBreakdown(Day * cpap)
{
    Q_UNUSED(cpap)
    QString html;
    html+="<table cellspacing=0 cellpadding=0 border=0 width='100%'>\n";

    html+="</table>";
    return html;
}

QString Daily::getSleepTime(Day * day)
{
    //cpap, Day * oxi
    QString html;

    if (!day || (day->hours() < 0.0000001))
        return html;

#ifndef COMBINE_MODE_3
    htmlLsbSectionHeader(html , tr("General") ,LSB_SLEEPTIME_INDICES );
    if (!leftSideBarEnable[LSB_SLEEPTIME_INDICES] ) {
        return html;
    }
#else
    if (!leftSideBarEnable[LSB_MACHINE_INFO] )  return html;
#endif

    html+="<table cellspacing=0 cellpadding=0 border=0 width='100%'>\n";
    html+="<tr><td align='center'><b>"+STR_TR_Date+"</b></td><td align='center'><b>"+tr("Start")+"</b></td><td align='center'><b>"+tr("End")+"</b></td><td align='center'><b>"+STR_UNIT_Hours+"</b></td></tr>";
    int tt=qint64(day->total_time(MT_CPAP))/1000L;
    QDateTime date=QDateTime::fromSecsSinceEpoch(day->first()/1000L);
    QDateTime date2=QDateTime::fromSecsSinceEpoch(day->last()/1000L);

    int h=tt/3600;
    int m=(tt/60)%60;
    int s=tt % 60;
    html+=QString("<tr><td align='center'>%1</td><td align='center'>%2</td><td align='center'>%3</td><td align='center'>%4</td></tr>\n")
            .arg(date.date().toString(QLocale::system().dateFormat(QLocale::ShortFormat)))
            .arg(date.toString("HH:mm:ss"))
            .arg(date2.toString("HH:mm:ss"))
            .arg(QString::asprintf("%02i:%02i:%02i",h,m,s));
    html+="</table>\n";
    html+="<hr/>";

    return html;
}


QString Daily::ahiFiguresHtml(const QString &name, double deviceAhi, double analysisAhi, bool analysisShown, double manualAhi,
                              const QString &title)
{
    auto figure = [](double v, int decimals) { return std::isnan(v) ? QStringLiteral("—") : QString::number(v, 'f', decimals); };
    QString html = QString("<tr><td colspan=5 bgcolor='%1' align=center><div title='%5' style='white-space: nowrap;'><font size=+3 color='%2'><b>%3</b></font>"
                           "&nbsp;&nbsp;&nbsp;&nbsp; <font size=+3 color='%2'><b>%4</b></font></div></td></tr>\n")
                       .arg("#F88017", COLOR_Text.name(), name.toHtmlEscaped(), figure(deviceAhi, 2), title.toHtmlEscaped());
    // each part explains itself on hover
    QStringList parts;
    if (analysisShown) {
        parts << HelpTips::term(tr("OSCAR analysis — %1").arg(figure(analysisAhi, 1)).toHtmlEscaped(), QStringLiteral("an_ahi"))
                     + QStringLiteral(" ") + AnalysisMark::pill();
    }
    parts << HelpTips::term(tr("manual scoring — %1").arg(figure(manualAhi, 2)).toHtmlEscaped(), QStringLiteral("manual_scoring"));
    html += QString("<tr><td colspan=5 bgcolor='%1' align=center><font color='%2'>%3</font></td></tr>\n")
                .arg("#F88017", COLOR_Text.name(), parts.join(QStringLiteral(" | ")));
    return html;
}

QString Daily::blockSeparatorRow(int columns)
{
    return QStringLiteral("<tr><td colspan=%1 bgcolor='white' height=10>&nbsp;</td></tr>").arg(columns);
}

QString Daily::reiFiguresHtml(double rei, int apneas, int hypopneas, double manualRei)
{
    QString html = QString("<tr><td colspan=5 bgcolor='%1' align=center><div title='%5' style='white-space: nowrap;'><font size=+3 color='%2'><b>%3</b></font>"
                           "&nbsp;&nbsp;&nbsp;&nbsp; <font size=+3 color='%2'><b>%4</b></font></div></td></tr>\n")
                       .arg("#F88017", COLOR_Text.name(), tr("REI").toHtmlEscaped(), QString::number(rei, 'f', 1),
                            tr("Apneas and hypopneas per hour of the analysed recording, by OSCAR's analysis of the screener's nasal flow.").toHtmlEscaped());
    QString parts = HelpTips::term(tr("apneas %1, hypopneas %2").arg(apneas).arg(hypopneas).toHtmlEscaped(), QStringLiteral("rei"))
                  + QStringLiteral(" ") + AnalysisMark::pill();
    if (!std::isnan(manualRei)) {   // scored by hand on the nasal flow (doctor 2026-10-23)
        parts += QStringLiteral(" | ") + HelpTips::term(tr("manual scoring — %1").arg(QString::number(manualRei, 'f', 2)).toHtmlEscaped(),
                                                          QStringLiteral("manual_scoring"))
                 + QStringLiteral(" ") + ManualMark::pill();
    }
    html += QString("<tr><td colspan=5 bgcolor='%1' align=center><font color='%2'>%3</font></td></tr>\n")
                .arg("#F88017", COLOR_Text.name(), parts);
    return html;
}

QString Daily::manualAnalysisHtml(const QString &scoringBlock, double correctedAhi, double deviceAhi, const QString &name,
                                  bool cpapData, const QString &countsTable, bool baseIsAnalysis)
{
    if (!cpapData) return QStringLiteral("<p><i>%1</i></p>").arg(tr("No CPAP data this night.").toHtmlEscaped());
    if (scoringBlock.isEmpty()) {
        return QStringLiteral("<p><i>%1</i></p>").arg(tr("No manual scoring this night: switch Scoring on below to correct the events.").toHtmlEscaped());
    }
    return QStringLiteral("<p align=center><b>%1</b></p>")
               .arg((baseIsAnalysis ? tr("%1 after manual scoring: %2 (analysis %3)") : tr("%1 after manual scoring: %2 (device %3)"))
                        .arg(name, QString::number(correctedAhi, 'f', 2), QString::number(deviceAhi, 'f', 2))
                        .toHtmlEscaped())
        + countsTable + scoringBlock;
}

QString Daily::manualCountsHtml(Day *day)
{
    if (!day) return QString();
    const QList<ChannelID> codes = ManualScoring::countedChannels();
    QString rows;
    for (ChannelID code : codes) {
        if (day->deviceCount(code) == day->count(code)) continue;
        rows += QStringLiteral("<tr><td>%1</td><td align=right>%2</td></tr>\n")
                    .arg(eventTreeName(code).toHtmlEscaped(),
                         tr("%1 → %2").arg(QString::number(day->devicePerHour(code), 'f', 2), QString::number(day->perHour(code), 'f', 2)));
    }
    if (rows.isEmpty()) return QString();
    return QStringLiteral("<table width='100%' cellspacing=0 cellpadding=1>\n<tr><td colspan=2><i>%1</i></td></tr>\n%2</table>\n")
        .arg(tr("Events per hour: device → after manual scoring").toHtmlEscaped(), rows);
}

void Daily::ahiValues(Day *day, double *corrected, double *device)
{
    const bool rdi = p_profile->general->calculateRDI();
    const float hours = day->ahiHours();   // less the stretches excluded by manual scoring
    EventDataType ahi = day->count(AllAhiChannels);
    if (rdi) ahi += day->count(CPAP_RERA);
    ahi = hours > 0 ? ahi / hours : 0;
    double own = ahi;
    if (day->hasManualScoring()) {
        own = day->deviceAHI();
        if (rdi) {   // the device's RERA, before any stretch was left out
            double rera = 0;
            for (Session *s : day->sessions) {
                if (s->type() == MT_CPAP && s->enabled() && s->m_cnt.contains(CPAP_RERA)) rera += s->count(CPAP_RERA);
            }
            const double h = day->hours(MT_CPAP);
            if (h > 0) own += rera / h;
        }
    }
    if (corrected) *corrected = ahi;
    if (device) *device = own;
}

void Daily::updateManualPage(Day *day)
{
    if (!m_manualView) return;
    const QString name = p_profile && p_profile->general->calculateRDI() ? STR_TR_RDI : STR_TR_AHI;
    if (day && day->hours(MT_CPAP) <= 0) {
        // a sleep screener's night: its REI after manual scoring beside the analysis' (doctor 2026-10-23)
        const ManualScoring::ScreenerIndex rei = ManualScoring::screenerIndex(day);
        if (rei.valid) {
            m_manualView->setHtml(manualAnalysisHtml(getManualScoring(day), rei.rei, rei.analysisRei, tr("REI"), true, QString(), true));
            return;
        }
    }
    if (!day || day->hours(MT_CPAP) <= 0) {
        m_manualView->setHtml(manualAnalysisHtml(QString(), 0, 0, name, false));
        return;
    }
    double corrected = 0, device = 0;
    ahiValues(day, &corrected, &device);
    m_manualView->setHtml(manualAnalysisHtml(getManualScoring(day), corrected, device, name, true, manualFlowHtml(day) + manualCountsHtml(day)));
}

QString Daily::getAHI(Day * day, bool isBrick, double analysisAhi) {
    QString html;

    float hours=day->ahiHours();   // less the stretches excluded by manual scoring
    double ahi = 0, deviceAhi = 0;
    ahiValues(day, &ahi, &deviceAhi);

    html ="<table cellspacing=0 cellpadding=0 border=0 width='100%'>\n";

    // Show application font, for debugging font issues
    // QString appFont = QApplication::font().toString();
    // html +=QString("<tr><td colspan=5 align=center>%1</td></tr>").arg(appFont);

    if (!isBrick) {
        const bool rdi = p_profile->general->calculateRDI();
        // the device's own figure large; OSCAR's analysis and manual scoring beneath it
        const double manual = day->hasManualScoring() ? ahi : std::numeric_limits<double>::quiet_NaN();
        html += ahiFiguresHtml(rdi ? STR_TR_RDI : STR_TR_AHI, deviceAhi,
                               analysisAhi >= 0 ? analysisAhi : std::numeric_limits<double>::quiet_NaN(),
                               analysis::analysisShown(), manual, schema::channel[rdi ? CPAP_RDI : CPAP_AHI].fullname());
    } else {
        html +=QString("<tr><td colspan=5 bgcolor='%1' align=center><font size=+3 color='yellow'><b>%2</b></font></td></tr>\n")
                .arg("#F88017").arg(tr("This CPAP device does NOT record detailed data"));
    }

    // Obstructive and central breakdown of the same index, shown only for a device that
    // scores hypopneas by mechanism — for any other device OAHI would just restate AHI
    // (GitLab #261). The two always sum to AHI, so they are shown together on one line
    // directly beneath it. RERA is excluded even in RDI mode, since an arousal is
    // neither obstructive nor central.
    Machine * cpap = day->machine(MT_CPAP);
    if (!isBrick && hours > 0 && cpap && cpap->reportsHypopneaMechanism()) {
        // the device's own shares, like the large figure and the index rows (manual scoring has its page)
        EventDataType oahi = day->deviceOAHI();
        EventDataType cahi = day->deviceCAHI();
        html +="<tr>";
        html +=QString("<td colspan=5 bgcolor='%1' align=center><div title='  %2 \t  ' style='white-space: nowrap;'><font color='%3'>%4&nbsp;<b>%5</b>&nbsp;&nbsp;&nbsp;&nbsp;%6&nbsp;<b>%7</b></font></div></td>\n")
                .arg("#F88017")
                .arg(tr("Obstructive and Central shares of the %1").arg(STR_TR_AHI))
                .arg(COLOR_Text.name())
                .arg(STR_TR_OAHI).arg(oahi,0,'f',2)
                .arg(STR_TR_CAHI).arg(cahi,0,'f',2);
        html +="</tr>\n";
    }
    html +="</table>\n";

    return html;
}

QString Daily::getIndices(Day * day, QHash<ChannelID, EventDataType>& values, double analysedHours) {
    const QString html = indicesHtml(day, analysis::analysisShown(), values, analysedHours);
#ifndef COMBINE_MODE_3
    if (!leftSideBarEnable[LSB_SLEEPTIME_INDICES] )
#else
    if (!leftSideBarEnable[LSB_MACHINE_INFO] )
#endif
    {
        return QString();       // must calculate values first for pie chart.
    }
    return html;
}

namespace {

// A sleep screener's analysis events of channel \a code inside a CPAP session's time (graph time).
int screenerEventsUnderCpap(Day *day, ChannelID code)
{
    QVector<QPair<qint64, qint64>> cpap;
    for (Session *s : day->sessions) {
        if (s->enabled() && s->type() == MT_CPAP) cpap.append({ s->first(), s->last() });
    }
    if (cpap.isEmpty()) return 0;
    int n = 0;
    for (Session *s : day->sessions) {
        if (!s->enabled() || s->type() == MT_CPAP) continue;
        const qint64 shift = s->correctionMs();
        for (EventList *el : s->eventlist.value(code)) {
            for (quint32 i = 0; i < el->count(); ++i) {
                const qint64 t = el->time(i) + shift;
                for (const auto &c : cpap) {
                    if (t >= c.first && t <= c.second) {
                        ++n;
                        break;
                    }
                }
            }
        }
    }
    return n;
}

} // namespace

QString Daily::indicesHtml(Day *day, bool analysisShown, QHash<ChannelID, EventDataType> &values, double analysedHours)
{
    QString html;
    QString analysisHtml;   // OSCAR's analysis, under its own heading after the device's rows
    float hours=day->hours(MT_CPAP);

    html = "<table cellspacing=0 cellpadding=0 border=0 width='100%'>\n";

    quint32 zchans = schema::SPAN | schema::FLAG;
    bool show_minors = false; // true;
    if (p_profile->general->showUnknownFlags()) zchans |= schema::UNKNOWN;

    if (show_minors) zchans |= schema::MINOR_FLAG;
    QList<ChannelID> available = day->getSortedMachineChannels(zchans);
    available.removeIf([analysisShown](ChannelID c) { return !channelShown(c, analysisShown); });

    EventDataType val;
    for (int i=0; i < available.size(); ++i) {
        ChannelID code = available.at(i);
        schema::Channel & chan = schema::channel[code];
//                if (!chan.enabled()) continue;
        QString data;
        if (
            ( code == CPAP_UserFlag1 || code == CPAP_UserFlag2) &&
            ( ( !p_profile->cpap->userEventFlagging()) ||  (p_profile->cpap->clinicalMode()))  ){
            continue;
        }
        float channelHours = hours;
        // a sleep screener's night: the analysis' events per hour of its analysed recording
        const bool screenerRow = chan.isComputed() && chan.machtype() == MT_CPAP && hours <= 0 && analysedHours > 0;
        if (screenerRow) {
            channelHours = analysedHours;
        } else if (chan.machtype() != MT_CPAP) {
            // Use device type hours (if available) rather than CPAP hours, since
            // might have Oximetry (for example) longer or shorter than CPAP
            channelHours = day->hours(chan.machtype());
            if (channelHours <= 0) {
                channelHours = hours;
            }
        }
        if (chan.type() == schema::SPAN) {
            val = (100.0 / channelHours)*(day->sum(code)/3600.0);
            data = QString("%1%").arg(val,0,'f',2);
        } else if (code == CPAP_VSnore2) {  // TODO: This should be generalized rather than special-casing a single channel here.
            val = day->sum(code) / channelHours;
            data = QString("%1").arg(val,0,'f',2);
        } else {
            // the device's own events per hour (manual scoring has its own page); the analysis' as before
            if (chan.isComputed() && chan.machtype() == MT_CPAP && !screenerRow) {
                // a screener's events under the mask are the CPAP's: the day scores that time from its flow
                const double h = ManualScoring::countedChannels().contains(code) ? day->ahiHours() : double(day->hours(MT_CPAP));
                val = h > 0 ? (day->count(code) - screenerEventsUnderCpap(day, code)) / h : 0;
            } else if (chan.isComputed()) val = day->count(code) / channelHours;
            else val = chan.machtype() == MT_CPAP ? day->devicePerHour(code) : day->count(code) / channelHours;
            data = QString("%1").arg(val,0,'f',2);
        }
        // TODO: percentage would be another useful option here for things like
        // percentage of patient-triggered breaths, which is much more useful
        // than the duration of timed breaths per hour.
        values[code] = val;
        QString tooltip=schema::channel[code].description();
        if (HelpTips::instance()->enabled() && !Glossary::keyForChannel(code).isEmpty()) tooltip = Glossary::channelTooltip(code);
        tooltip.replace("'", "&apos;");
        QColor altcolor = (brightness(chan.defaultColor()) < 0.3) ? Qt::white : Qt::black; // pick a contrasting color
        const bool computed = chan.isComputed();
        // a type only manual scoring has (OH, CH on a device that records none): under «Manual analysis»
        if (!computed && chan.machtype() == MT_CPAP && day->deviceCount(code) == 0 && day->count(code) != 0) continue;
        (computed ? analysisHtml : html) += QString("<tr><td align='left' bgcolor='%1'><b>%7<font color='%2'><a href='event=%5' style='text-decoration:none;color:%2' title='<p>%6</p>'>%3</a></font></b></td><td width=20% bgcolor='%1'><b><font color='%2'>%4</font></b></td></tr>")
                .arg(chan.defaultColor().name())
                .arg(altcolor.name())
                .arg(computed ? analysis::channelBaseName(code) : chan.fullname())
                .arg(data)
                .arg(code)
                .arg(tooltip)
                .arg(computed ? AnalysisMark::barMark() : QString());
    }

    if (day->settingExists(AW_BreathingDisturbances)) {
        schema::Channel & chan = schema::channel[AW_BreathingDisturbances];
        QString tooltip=chan.description();
        tooltip.replace("'", "&apos;");
        QColor altcolor = (brightness(chan.defaultColor()) < 0.3) ? Qt::white : Qt::black;
        html+=QString("<tr><td align='left' bgcolor='%1' title='<p>%5</p>'><b><font color='%2'>%3</font></b></td><td width=20% bgcolor='%1'><b><font color='%2'>%4</font></b></td></tr>")
                .arg(chan.defaultColor().name())
                .arg(altcolor.name())
                .arg(tr("Breathing Disturbances (Apple)"))
                .arg(day->settings_wavg(AW_BreathingDisturbances),0,'f',2)
                .arg(tooltip);
    }
    if (day->settingExists(AW_WristTemp)) {
        schema::Channel & chan = schema::channel[AW_WristTemp];
        QString tooltip=chan.description();
        tooltip.replace("'", "&apos;");
        QColor altcolor = (brightness(chan.defaultColor()) < 0.3) ? Qt::white : Qt::black;
        html+=QString("<tr><td align='left' bgcolor='%1' title='<p>%5</p>'><b><font color='%2'>%3</font></b></td><td width=20% bgcolor='%1'><b><font color='%2'>%4</font></b></td></tr>")
                .arg(chan.defaultColor().name())
                .arg(altcolor.name())
                .arg(tr("Wrist Temperature"))
                .arg(QString("%1 %2").arg(day->settings_wavg(AW_WristTemp),0,'f',1).arg(chan.units()))
                .arg(tooltip);
    }

    struct Interval {
        qint64 start;
        qint64 end;
    };
    QVector<Interval> watchIntervals;
    QVector<Interval> maskIntervals;
    qint64 totalWatchSleep = 0;
    bool hasWatchSleep = false;
    bool hasCpap = false;
    // Sessions from different machines carry different clock corrections; compare in display time.
    for (Session *s : day->sessions) {
        if (!s->enabled()) {
            continue;
        }
        if (s->type() == MT_SLEEPSTAGE) {
            // Other stage loaders (Zeo, Dreem) share the machine type but aren't the watch.
            if (s->machine()->loaderName() != applehealth_class_name) {
                continue;
            }
            hasWatchSleep = true;
            const qint64 correction = s->correctionMs();
            for (const SessionSlice &slice : s->m_slices) {
                if (slice.end > slice.start) {
                    watchIntervals.append({slice.start + correction, slice.end + correction});
                    totalWatchSleep += slice.end - slice.start;
                }
            }
        } else if (s->type() == MT_CPAP) {
            hasCpap = true;
            const qint64 correction = s->correctionMs();
            if (s->m_slices.isEmpty()) {
                // No slices means the whole session was mask-on, as Session::hours() assumes.
                if (s->realLast() > s->realFirst()) {
                    maskIntervals.append({s->realFirst() + correction, s->realLast() + correction});
                }
            } else {
                for (const SessionSlice &slice : s->m_slices) {
                    if (slice.status == MaskOn && slice.end > slice.start) {
                        maskIntervals.append({slice.start + correction, slice.end + correction});
                    }
                }
            }
        }
    }

    if (hasWatchSleep && hasCpap && totalWatchSleep > 0) {
        std::sort(maskIntervals.begin(), maskIntervals.end(), [](const Interval &a, const Interval &b) {
            return a.start < b.start || (a.start == b.start && a.end < b.end);
        });
        QVector<Interval> mergedMaskIntervals;
        for (const Interval &interval : maskIntervals) {
            if (mergedMaskIntervals.isEmpty() || interval.start > mergedMaskIntervals.last().end) {
                mergedMaskIntervals.append(interval);
            } else {
                mergedMaskIntervals.last().end = std::max(mergedMaskIntervals.last().end, interval.end);
            }
        }

        qint64 maskedWatchSleep = 0;
        for (const Interval &watch : watchIntervals) {
            for (const Interval &mask : mergedMaskIntervals) {
                if (mask.end <= watch.start) continue;
                if (mask.start >= watch.end) break;
                maskedWatchSleep += std::min(watch.end, mask.end) - std::max(watch.start, mask.start);
            }
        }

        const qint64 unmaskedSleep = totalWatchSleep - maskedWatchSleep;
        const qint64 totalMinutes = unmaskedSleep / 60000;
        const int percentage = static_cast<int>(std::lround(100.0 * unmaskedSleep / totalWatchSleep));
        const QString data = QString("%1:%2 (%3%)")
                .arg(totalMinutes / 60)
                .arg(totalMinutes % 60, 2, 10, QChar('0'))
                .arg(percentage);
        const QColor color("darkred");
        const QColor altcolor = (brightness(color) < 0.3) ? Qt::white : Qt::black;
        QString tooltip = tr("Time within the watch's sleep session spent without the CPAP mask on, and its share of that session");
        tooltip.replace("'", "&apos;");
        html+=QString("<tr><td align='left' bgcolor='%1' title='<p>%5</p>'><b><font color='%2'>%3</font></b></td><td width=20% bgcolor='%1'><b><font color='%2'>%4</font></b></td></tr>")
                .arg(color.name())
                .arg(altcolor.name())
                .arg(tr("Unmasked Sleep"))
                .arg(data)
                .arg(tooltip);
    }

    // the types changed by hand, after manual scoring, under their own mark (the device's rows above
    // keep the device's own figures)
    QString manualHtml;
    for (ChannelID code : ManualScoring::countedChannels()) {
        if (day->deviceCount(code) == day->count(code)) continue;
        schema::Channel &chan = schema::channel[code];
        const QColor altcolor = (brightness(chan.defaultColor()) < 0.3) ? Qt::white : Qt::black;
        manualHtml += QString("<tr><td align='left' bgcolor='%1'><b>%5<font color='%2'>%3</font></b></td>"
                              "<td width=20% bgcolor='%1'><b><font color='%2'>%4</font></b></td></tr>")
                          .arg(chan.defaultColor().name(), altcolor.name(), chan.fullname().toHtmlEscaped(),
                               QString::number(day->perHour(code), 'f', 2), ManualMark::barMark());
    }
    // the device's, the manual and the analysis' figures as three blocks, an empty row between them
    if (!manualHtml.isEmpty()) html += blockSeparatorRow(2) + ManualMark::headingRow(tr("Manual analysis"), 2) + manualHtml;
    if (analysisShown && !analysisHtml.isEmpty()) html += blockSeparatorRow(2) + AnalysisMark::headingRow(tr("OSCAR analysis"), 2) + analysisHtml;
    html+="</table><hr/>";
    return html;
}


void Daily::htmlLsbSectionHeaderInit (bool section) {
    if (!section) {
        int bits = AppSetting->leftSideBarEnable();
        for (int i = 0; i < leftSideBarEnable.size(); i++)
            leftSideBarEnable.setBit(i, (bits >> i) & 1);
    }
    htmlLsbPrevSectionHeader = true;
}

QString Daily::lsbHeaderHtml(const QString &name, int checkBox, const QString &afterLink, bool on)
{
    return QString(
            "<table cellspacing=0 cellpadding=0 border=0 width='100%'>"
            "<tr>"
            "<td align=left>"
            #ifdef CONFIGURE_MODE
                "<a href='leftsidebarenable=%3'>" "<img src='qrc:/icons/session-%2.png'/a>"
            #else
                " "
            #endif
            "</td>"
            "<td align=centered;>"
                "<a href='leftsidebarenable=%3' style='text-decoration:none;color:black'>"
                   "<b>%1</b></a>%4"
            "</td>"
            "</table>\n"
            )
            .arg(name)
            .arg(on ? "on" : "off")
            .arg(checkBox)
            .arg(afterLink.isEmpty() ? QString() : QStringLiteral(" ") + afterLink);
}

void Daily::htmlLsbSectionHeader (QString&html , const QString& name,LEFT_SIDEBAR checkBox, const QString &afterLink) {
        QString handle = "leftsidebarenable";
        bool on   = leftSideBarEnable[checkBox];  // this section is enabled
        bool prev = htmlLsbPrevSectionHeader;  // prev section will be displayed
                                                // only false when just section name is display
                                                // true when full section should be displayed.
        htmlLsbPrevSectionHeader = on;

        if ( (!prev) && on) {
            html+="<hr/>";
        }
        html += lsbHeaderHtml(name, checkBox, afterLink, on);
}

QString Daily::getPieChart (float values, Day * day) {
    QString pieChartName = tr("Event Breakdown");
    QString html ;
    htmlLsbSectionHeader(html , pieChartName,LSB_PIE_CHART );
    if (!leftSideBarEnable[LSB_PIE_CHART] ) {
        return html;
    }
    // The table is pulled up 8px to sit snugly under the "Event Breakdown" title, and the
    // separator below gets 8px back to compensate.  That offset is absorbed by the empty
    // spacer row emitted below the table tag, so the spacer must be present in *both*
    // branches -- without it the "0.0!" image is dragged up over the title.
    html += "<table style='margin-top:-8px' cellspacing=0 cellpadding=0 border=0 width='100%'>";
    html += QString("<tr><td align=center><b>%1</b></td></tr>").arg("");
    if (values > 0) {
        eventBreakdownPie()->setShowTitle(false);

        int w=155;
        int h=155;
        QPixmap pixmap=eventBreakdownPie()->renderPixmap(w,h,false);
        if (!pixmap.isNull()) {
            QByteArray byteArray;
            QBuffer buffer(&byteArray); // use buffer to store pixmap into byteArray
            buffer.open(QIODevice::WriteOnly);
            pixmap.save(&buffer, "PNG");
            // Close section where pie chart is pressed
            html += QString("<tr><td align=center>"
                "<a href='%1' style='text-decoration:none;color:black'>"
                "<img src=\"data:image/png;base64," + byteArray.toBase64() + "\"></td></tr>\n")
                .arg("leftsidebarenable=%1").arg(LSB_PIE_CHART)
                ;
        } else {
            html += "<tr><td align=center>"+tr("Unable to display Pie Chart on this system")+"</td></tr>\n";
        }
    } else {
        // Show the "0.0!" image when the device scores these events but recorded none today.
        //
        // day->channelHasData() alone is not sufficient: a channel with a zero count and no
        // event list is never written to session_channels (Session::UpdateSummaries() rebuilds
        // m_availableChannels from the event lists, and StoreToDatabase() only persists those),
        // so on an event-free day it reports false for every AHI channel and the image was
        // silently dropped.  OSCAR 1.7 serialised the whole m_cnt hash, zero entries included,
        // which is why it still shows "0.0!" here.  Fall back to asking the day's device
        // whether it reports the channel at all -- Machine::m_availableChannels is the union
        // over every session, so a device that scores events on other days qualifies, while a
        // device that never reports them (a brick) still shows nothing.
        Machine * cpap = day->machine(MT_CPAP);
        auto reportsChannel = [&](ChannelID id) {
            return day->channelHasData(id) || (cpap && cpap->hasChannel(id));
        };

        bool gotsome = false;
        for (int i = 0; i < ahiChannels.size() && !gotsome; i++)
            gotsome = reportsChannel(ahiChannels.at(i));

        if (   gotsome
               || reportsChannel(CPAP_RERA)
               || reportsChannel(CPAP_FlowLimit)
               || reportsChannel(CPAP_SensAwake)
               ) {
            html += "<tr><td align=center><img src=\"qrc:/docs/0.0.gif\"></td></tr>\n";
        }
    }
    html+="</table>\n";
    html+="<hr style='margin-top:8px'/>\n";

    return html;
}

// honorPieChart true - show pie chart if it is enabled.  False, do not show pie chart
QString Daily::getLeftSidebar (bool honorPieChart) {
    QString html =   htmlLeftHeader
                   + htmlLeftAHI
                   + htmlLeftKeyFigures
                   + htmlLeftMachineInfo
                   + htmlLeftSleepTime
                   + htmlLeftIndices;
    // Include pie chart if wanted and enabled.
    if (honorPieChart && AppSetting->showPieChart())
        html += htmlLeftPieChart;

    html +=   htmlLeftNoHours
            + htmlLeftStatistics
            + htmlLeftAnalysis
            + htmlLeftOximeter
            + htmlLeftMachineSettings
            + htmlLeftSessionInfo
            + htmlLeftFooter;

    return html;
}

MyTextBrowser::MyTextBrowser(QWidget *parent) : QTextBrowser(parent)
{
    // hovering a term tells the help panel which one
    connect(this, &QTextBrowser::highlighted, this, [](const QUrl &url) { HelpTips::instance()->hover(HelpTips::keyOf(url)); });
    // Tab to a term and Enter: the keyboard's click
    connect(this, &QTextBrowser::anchorClicked, this, [](const QUrl &url) { HelpTips::instance()->open(HelpTips::keyOf(url)); });
}

void MyTextBrowser::mousePressEvent(QMouseEvent *e)
{
    m_pressedKey = e->button() == Qt::LeftButton ? HelpTips::keyOf(QUrl(anchorAt(e->position().toPoint()))) : QString();
    QTextBrowser::mousePressEvent(e);
}

void MyTextBrowser::mouseReleaseEvent(QMouseEvent *e)
{
    const QString key = HelpTips::keyOf(QUrl(anchorAt(e->position().toPoint())));
    const QString pressed = std::exchange(m_pressedKey, QString());
    // not the end of a drag-select, nor a selection inside the term
    if (e->button() == Qt::LeftButton && !key.isEmpty() && key == pressed && !textCursor().hasSelection()) {
        HelpTips::instance()->open(key);
        e->accept();
        return;
    }
    QTextBrowser::mouseReleaseEvent(e);
}

QVariant MyTextBrowser::loadResource(int type, const QUrl &url)
{
    if (type == QTextDocument::ImageResource && url.scheme().compare(QLatin1String("data"), Qt::CaseInsensitive) == 0) {
        static QRegularExpression re("^image/[^;]+;base64,.+={0,2}$");
        QRegularExpressionMatch match = re.match(url.path());
        if (match.hasMatch())
            return QVariant();
    }
    return QTextBrowser::loadResource(type, url);
}


QString Daily::scoringLink(const QString &what, qint64 id)
{
    // no colon: in a link's first part it makes the link invalid, and Qt hands on an empty one
    return QStringLiteral("scoring=%1/%2").arg(what).arg(id);
}

bool Daily::parseScoringLink(const QUrl &url, QString *what, qint64 *id)
{
    const QString link = url.toString();
    if (!link.startsWith(QLatin1String("scoring="))) return false;
    const QString data = link.mid(8);
    bool ok = false;
    const qint64 n = data.section(QLatin1Char('/'), 1).toLongLong(&ok);
    if (!ok) return false;
    if (what) *what = data.section(QLatin1Char('/'), 0, 0);
    if (id) *id = n;
    return true;
}

void Daily::setAnalysisButtonChecked(bool on)
{
    if (!analysisButton) return;
    const QSignalBlocker block(analysisButton);
    analysisButton->setChecked(on);
}

void Daily::applyAnalysisShown()
{
    const bool shown = analysis::analysisShown();
    for (auto it = graphlist.cbegin(); it != graphlist.cend(); ++it) {
        const bool analysisGraph = it.key() == STR_GRAPH_AnalysisFlags || schema::channel[it.key()].isComputed();
        const bool glasgowOff = analysis::isGlasgowGraph(it.key()) && !p_profile->analysis->showGlasgow();
        if (it.value()) it.value()->setSuppressed((!shown && analysisGraph) || glasgowOff);
    }
    if (m_analysisTab && m_tabButtons) m_tabButtons->setPageVisible(m_analysisTab, shown);
    updateGraphCombo();   // the list and the "N graphs" count leave out the hidden ones
    GraphView->updateScale();
    GraphView->redraw();
}

bool Daily::channelShown(ChannelID code, bool analysisShown)
{
    return analysisShown || !schema::channel[code].isComputed();
}

QString Daily::eventTreeName(ChannelID code)
{
    schema::Channel &chan = schema::channel[code];
    return chan.isNull() || chan.fullname().isEmpty() ? tr("Channel %1").arg(code) : chan.fullname();
}

void Daily::Load(QDate date)
{
    updateScoringLayer(nullptr);   // cleared until the night is loaded
    updateManualPage(nullptr);
    PERF_TIMER_SCOPE("Daily::Load()");

    qDebug() << "Daily::Load(): Called for" << date.toString() << "using" << QApplication::font().toString();

//    qDebug() << "Setting App font in Daily::Load";
    setApplicationFont();

    dateDisplay->setText("<i>"+date.toString(QLocale::system().dateFormat(QLocale::ShortFormat))+"</i>");
    previous_date=date;

    Day * day = p_profile->GetDay(date);
    Machine *cpap = nullptr,
            *oxi = nullptr,
            //*stage = nullptr,
            *posit = nullptr;

    if (day) {
        cpap = day->machine(MT_CPAP);
        oxi = day->machine(MT_OXIMETER);
   //     stage = day->machine(MT_SLEEPSTAGE);
        posit = day->machine(MT_POSITION);
    }
    else {
        qWarning() << "Daily::Load(): Warning: unable to load day" << date.toString(QLocale::system().dateFormat(QLocale::ShortFormat));
    }

    PERF_TIMER_START("Daily::Load::Sessions");
    if (!AppSetting->cacheSessions()) {
        // Getting trashed on purge last day...

        // lastcpapday can get purged and be invalid
        if (lastcpapday && (lastcpapday!=day)) {
            for (QMap<QDate, Day *>::iterator di = p_profile->daylist.begin(); di!= p_profile->daylist.end(); ++di) {
                Day * d = di.value();
                if (d->eventsLoaded()) {
                    if (d->useCounter() == 0) {
                        d->CloseEvents();
                    }
                }
            }
        }
    }
    PERF_TIMER_STOP("Daily::Load::Sessions");

    lastcpapday=day;

    // Clear the components of the left sidebar prior to recreating them
    htmlLeftAHI.clear();
    htmlLeftKeyFigures.clear();
    htmlLeftMachineInfo.clear();
    htmlLeftSleepTime.clear();
    htmlLeftIndices.clear();
    htmlLeftPieChart.clear();
    htmlLeftNoHours.clear();
    htmlLeftStatistics.clear();
    htmlLeftOximeter.clear();
    htmlLeftAnalysis.clear();
    htmlLeftMachineSettings.clear();
    htmlLeftSessionInfo.clear();

    htmlLeftHeader = "<html><head>"
    "<style>body { line-height: 0.95; }</style>"
    "</head>"
    "<body leftmargin=0 rightmargin=0 topmargin=0 marginwidth=0 marginheight=0>";

    PERF_TIMER_START("Daily::Load::OpenEvents");
    if (day) {
        day->OpenEvents();
    }
    loadAnalysis(day);   // may add or replace analysis channels: before the graphs get the day
    updateScoringLayer(day);   // CPAP events, and stretches on an oximeter-only night too
    GraphView->setDay(day);
    PERF_TIMER_STOP("Daily::Load::OpenEvents");


    UpdateEventsTree(ui->treeWidget, day, analysis::analysisShown());
    updateAlignButton(day);

    // FIXME:
    // Generating entire statistics because bookmarks may have changed.. (This updates the side panel too)
    PERF_TIMER_START("Daily::Load::GenerateStatistics");
    if (mainwin) {
        mainwin->GenerateStatistics();
    }
    PERF_TIMER_STOP("Daily::Load::GenerateStatistics");

    snapGV->setDay(day);

    QString modestr;
    CPAPMode mode=MODE_UNKNOWN;
    QString a;
    bool isBrick=false;

    PERF_TIMER_START("Daily::Load::UpdateCombos");

    updateGraphCombo();

    updateEventsCombo(day);
    PERF_TIMER_STOP("Daily::Load::UpdateCombos");

    if (!cpap) {
        GraphView->setEmptyImage(QPixmap(":/icons/logo-md.png"));
    }
    // The night's key figures, as the start screen shows them for the latest night.
    const NightSummary figures = day ? buildNightSummaryFor(p_profile, mainwin ? mainwin->analysisService() : nullptr,
                                                            day->date(), QDate::currentDate(), false)
                                     : NightSummary();
    htmlLeftKeyFigures = NightSummaryView::keyFiguresHtml(figures);
    if (cpap) {
        float hours=day->hours(MT_CPAP);
        if (GraphView->isEmpty() && (hours>0)) {
            // TODO: Eventually we should get isBrick from the loader, since some summary days
            // on a non-brick might legitimately have no graph data.
            bool gotsome = false;
            for (int i = 0; i < ahiChannels.size() && !gotsome ; i++) {
                gotsome = p_profile->hasChannel(ahiChannels.at(i));
            }
            if (!gotsome) {
                GraphView->setEmptyText(STR_Empty_Brick);

                GraphView->setEmptyImage(QPixmap(":/icons/sadface.png"));
                isBrick=true;
            } else {
                GraphView->setEmptyImage(QPixmap(":/icons/logo-md.png"));
            }
        }

        mode=(CPAPMode)(int)day->settings_max(CPAP_Mode);

        PERF_TIMER_START("Daily::Load::LeftPanel");
        modestr=schema::channel[CPAP_Mode].m_options[mode];
        if (hours>0) {
            htmlLeftAHI= getAHI(day,isBrick, figures.hasAnalysisAhi ? figures.analysisAhi : -1);
            updateManualPage(day);

            htmlLeftMachineInfo = getCPAPInformation(day);

            htmlLsbSectionHeaderInit();

            htmlLeftSleepTime = getSleepTime(day);

            QHash<ChannelID, EventDataType> values;
            htmlLeftIndices = getIndices(day,values);

            htmlLeftPieChart = getPieChart((values[CPAP_Obstructive] + values[CPAP_Hypopnea] + values[CPAP_AllApnea] +
                                            values[CPAP_ObstructiveHypopnea] + values[CPAP_CentralHypopnea] +
                                            values[CPAP_ClearAirway] + values[CPAP_Apnea] + values[CPAP_RERA] +
                                            values[CPAP_FlowLimit] + values[CPAP_SensAwake]), day);
            htmlLsbSectionHeaderInit();

        } else {  // No hours
            htmlLeftNoHours+="<table cellspacing=0 cellpadding=0 border=0 width='100%'>\n";
            if (!isBrick) {
                htmlLeftNoHours+="<tr><td colspan='5'>&nbsp;</td></tr>\n";
                if (day->size()>0) {
                    htmlLeftNoHours+="<tr><td colspan=5 align='center'><font size='+3'>"+tr("Sessions all off!")+"</font></td></tr>";
                    htmlLeftNoHours+="<tr><td colspan=5 align='center><img src='qrc:/icons/logo-md.png'></td></tr>";
                    htmlLeftNoHours+="<tr bgcolor='#89abcd'><td colspan=5 align='center'><i><font color=white size=+1>"+tr("Sessions exist for this day but are switched off.")+"</font></i></td></tr>\n";
                    GraphView->setEmptyText(STR_Empty_NoSessions);
                } else {
                    htmlLeftNoHours+="<tr><td colspan=5 align='center'><b><h2>"+tr("Impossibly short session")+"</h2></b></td></tr>";
                    htmlLeftNoHours+="<tr><td colspan=5 align='center'><i>"+tr("Zero hours??")+"</i></td></tr>\n";
                }
            } else { // Device is a brick
                htmlLeftNoHours+="<tr><td colspan=5 align='center'><b><h2>"+tr("no data :(")+"</h2></b></td></tr>";
                htmlLeftNoHours+="<tr><td colspan=5 align='center'><i>"+tr("Sorry, this device only provides compliance data.")+"</i></td></tr>\n";
                htmlLeftNoHours+="<tr><td colspan=5 align='center'><i>"+tr("Complain to your Equipment Provider!")+"</i></td></tr>\n";
            }
            htmlLeftNoHours+="<tr><td colspan='5'>&nbsp;</td></tr>\n";
            htmlLeftNoHours+="</table><hr/>\n";
        }

    } else { // if (!CPAP)

        htmlLeftSleepTime = getSleepTime(day);
    }
    PERF_TIMER_STOP("Daily::Load::LeftPanel");
    if (day) {
        htmlLeftOximeter = getOximeterInformation(day);
        htmlLeftAnalysis = getAnalysisInformation(day);
        htmlLeftMachineSettings = getMachineSettings(day);
        htmlLeftSessionInfo= getSessionInformation(day);
    }

    if ((cpap && !isBrick && (day->hours()>0)) || oxi || posit) {

        if ( (!cpap) && (!isBrick) ) {
            // add message when there is no cpap data but there exists oximeter data.
            QString  msg = tr("No CPAP data is available for this day");
            QString  beg = "<table cellspacing=0 cellpadding=0 border=0 width='100%'>"
            "<tr><td colspan=5 bgcolor='#89abcd' align=center><p title=''> &nbsp; <b><font size=+0 color=white>";
            htmlLeftAHI  = QString("%1 %2 </b></td></tr></table>").arg(beg).arg(msg);
            if (figures.screener && analysis::analysisShown()) {
                // a sleep screener's night: OSCAR's analysis of its nasal flow, per hour of the recording
                htmlLeftAHI += QStringLiteral("<table cellspacing=0 cellpadding=0 border=0 width='100%'>\n")
                             + reiFiguresHtml(figures.analysisAhi, figures.reiApneas, figures.reiHypopneas, figures.reiManual) + QStringLiteral("</table>\n");
                QHash<ChannelID, EventDataType> values;
                htmlLeftIndices = getIndices(day, values, figures.reiHours);
            }
        }

        htmlLeftStatistics = getStatisticsInfo(day);

    } else {
        if (cpap && day->hours(MT_CPAP)<0.0000001) {
        } else if (!isBrick) {
            htmlLeftAHI.clear();  // clear AHI (no cpap data) msg when there is no oximeter data
            htmlLeftSessionInfo.clear(); // clear session info

            htmlLeftStatistics ="<table cellspacing=0 cellpadding=0 border=0 height=100% width=100%>";
            htmlLeftStatistics+="<tr height=25%><td align=center></td></tr>";
            htmlLeftStatistics+="<tr><td align=center><font size='+3'>"+tr("\"Nothing's here!\"")+"</font></td></tr>";
            htmlLeftStatistics+="<tr><td align=center><img src='qrc:/icons/logo-md.png'></td></tr>";
            htmlLeftStatistics+="<tr height=5px><td align=center></td></tr>";
            htmlLeftStatistics+="<tr bgcolor='#89abcd'><td align=center><i><font size=+1 color=white>"+tr("No data is available for this day.")+"</font></i></td></tr>";
            htmlLeftStatistics+="<tr height=25%><td align=center></td></tr>";
            htmlLeftStatistics+="</table>\n";
        }

    }

    htmlLeftFooter ="</body></html>";
    PERF_TIMER_STOP("Daily::Load::LeftPanel");

    // SessionBar colors.  Colors alternate.
    QColor cols[]={
        COLOR_Gold,
//      QColor("light blue"),
        QColor("skyblue"),
    };
    const int maxcolors=sizeof(cols)/sizeof(QColor);
    QList<Session *>::iterator i;

    sessionbar->clear();    // clear sessionbar as some days don't have sessions

    if (cpap) {
        int c=0;

        for (i=day->begin();i!=day->end();++i) {
            Session * s=*i;
            if ((*s).type() == MT_CPAP)
                sessionbar->add(s, cols[c % maxcolors]);
            c++;
        }
    }
    //sessbar->update();


    // Generate HTML shown in [Details] tab
    // Note: Outputs to local file if debugging
    QString html = getLeftSidebar(true);
    webView->setHtml(html);
    if (m_keepSidebarScroll >= 0 && m_keepSidebarDate == date) restoreSidebarScroll(m_keepSidebarScroll);   // a session switched on or off: stay put
    m_keepSidebarScroll = -1;
    
#if defined(DEBUG_DAILY_HTML) || defined(UNITTEST_MODE)
    QString name = GetAppData()+"/test.html";
    QFile file(name);
    if (file.open(QFile::WriteOnly)) {
        const QByteArray & b = html.toLocal8Bit();
        file.write(b.data(), b.size());
        file.close();
    }
#endif

    ui->JournalNotes->clear();

    ui->bookmarkTable->clearContents();
    ui->bookmarkTable->setRowCount(0);
    QStringList sl;
    ui->bookmarkTable->setHorizontalHeaderLabels(sl);
#ifndef REMOVE_FITNESS
    user_height_cm  = p_profile->user->height();
    set_ZombieUI(0);
    set_WeightUI(0);

#endif
    BookmarksChanged=false;
    Session *journal=GetJournalSession(date);
    if (journal) {
        if (journal->settings.contains(Journal_Notes)) {
            set_NotesUI(journal->settings[Journal_Notes].toString());
        }

#ifndef REMOVE_FITNESS
        bool ok;
        if (journal->settings.contains(Journal_Weight)) {
            double kg=journal->settings[Journal_Weight].toDouble(&ok);
            set_WeightUI(kg);
        }

        if (journal->settings.contains(Journal_ZombieMeter)) {
            int value = journal->settings[Journal_ZombieMeter].toInt(&ok);
            set_ZombieUI(value);
        }
#endif

        if (journal->settings.contains(Bookmark_Start)) {
            QVariantList start=journal->settings[Bookmark_Start].toList();
            QVariantList end=journal->settings[Bookmark_End].toList();
            QStringList notes=journal->settings[Bookmark_Notes].toStringList();

            if (start.size() > 0) {
                // Careful with drift here - apply to the label but not the
                // stored data (which will be saved if journal changes occur).
                qint64 drift = 0;
                Day * dday=p_profile->GetDay(previous_date,MT_CPAP);
                if (dday) {
                    for (Session* s : dday->sessions)
                        if (s->type() == MT_CPAP) { drift = s->correctionMs(); break; }
                }
                set_BookmarksUI(start ,end , notes, drift);
            }
        } // if (journal->settings.contains(Bookmark_Start))
    } // if (journal)

    emit dateLoaded(date);
}

void Daily::UnitsChanged()
{
#ifndef REMOVE_FITNESS
    // Called from newprofile when height changed or when units changed metric / english
    // just as if weight changed. may make bmi visible.
    on_weightSpinBox_editingFinished();
#endif
}

double  Daily::calculateBMI(double weight_kg, double height_cm) {
    double height = height_cm/100.0;
    double bmi    = weight_kg/(height * height);
    return bmi;
}


QString Daily::convertHtmlToPlainText( QString html) {
    QTextDocument doc;
    doc.setHtml(html);
    QString plain = doc.toPlainText();
    return plain.simplified();
}

void Daily::set_JournalZombie(QDate& date, int value) {
    Session *journal=GetJournalSession(date);
    if (!journal) {
        journal=CreateJournalSession(date);
    }
    if (!journal) { return; }
    if (value==0) {
        // should delete zombie entry here. if null.
        auto jit = journal->settings.find(Journal_ZombieMeter);
        if (jit != journal->settings.end()) {
           journal->settings.erase(jit);
        }
    } else {
        journal->settings[Journal_ZombieMeter]=value;
    }
    journal->SetChanged(true);
};


void Daily::set_JournalWeightValue(QDate& date, double kg) {
    Session *journal=GetJournalSession(date);
    if (!journal) {
        journal=CreateJournalSession(date);
    }
    if (!journal) { return; }

    if (journal->settings.contains(Journal_Weight)) {
        QVariant old = journal->settings[Journal_Weight];
        if (abs(old.toDouble() - kg) < zeroD  && kg > zeroD) {
            // No change to weight - skip
            return ;
        }
    } else if (kg < zeroD) {
        // Still zero - skip
        return ;
    }
    if (kg > zeroD) {
        journal->settings[Journal_Weight]=kg;
        // Save BMI alongside weight so the Overview BMI graph has data
        if (user_height_cm > zeroD) {
            journal->settings[Journal_BMI] = calculateBMI(kg, user_height_cm);
        }
    } else {
        // Weight now zero - remove weight and BMI from journal
        auto jit = journal->settings.find(Journal_Weight);
        if (jit != journal->settings.end()) {
            journal->settings.erase(jit);
        }
        auto bit = journal->settings.find(Journal_BMI);
        if (bit != journal->settings.end()) {
            journal->settings.erase(bit);
        }
    }
    journal->SetChanged(true);
    return ;
}

void Daily::set_JournalNotesHtml(QDate& date, QString html) {
    QString newHtmlPlaintText = convertHtmlToPlainText(html); // have a look as plaintext to see if really empty.
    bool newHtmlHasContent = !ui->JournalNotes->document()->isEmpty() ;
    Session* journal = GetJournalSession(date,false);
    QString prevHtml;
    if (journal) {
        auto jit = journal->settings.find(Journal_Notes);
        if (jit != journal->settings.end()) {
            prevHtml = journal->settings[Journal_Notes].toString();
        }
    }
    if (!newHtmlHasContent) {
        if (!journal)  {
            return ; //no action required
        }
        // removing previous notes.
        auto jit = journal->settings.find(Journal_Notes);
        if (jit != journal->settings.end()) {
            journal->settings.erase(jit);
            journal->SetChanged(true);
        }
        return;
    } else if (html == prevHtml) {
        return ; //no action required
    }
    if (!journal) {
        journal = GetJournalSession(date,true);
        if (!journal) {
            journal = CreateJournalSession(date);
        }
        if (!journal) { return; }
    }
    journal->settings[Journal_Notes] = html;
    journal->SetChanged(true);
}


void Daily::clearLastDay()
{
    lastcpapday=nullptr;
}

void Daily::detachDay()
{
    // A repaint while the sessions are being deleted (the purge's progress dialog runs
    // the event loop) would otherwise reach freed sessions and event lists.
    sessionbar->clear();
    graphView()->setDay(nullptr);
    lastcpapday = nullptr;
}

void Daily::clearJournalNotesEditor()
{
    ui->JournalNotes->clear();
}

/*! \brief Returns true if the journal session has no user-visible content.
 *  LastUpdated is intentionally excluded — it is not user-authored data.
 *  Bookmarks with an empty list count as absent. */
static bool isJournalSessionEmpty(Session *journal)
{
    static const QList<ChannelID> s_meaningfulKeys = {
        Journal_Notes, Journal_Weight, Journal_BMI, Journal_ZombieMeter
    };
    for (ChannelID key : s_meaningfulKeys) {
        if (journal->settings.contains(key)) return false;
    }
    if (journal->settings.contains(Bookmark_Start) &&
        !journal->settings[Bookmark_Start].toList().isEmpty()) {
        return false;
    }
    return true;
}

void Daily::deleteJournalSession(Session *journal, QDate date)
{
    qint64 rowId = journal->sessionRowId();

    Day *day = p_profile->GetDay(date, MT_JOURNAL);
    if (day) {
        day->removeSession(journal);
    }

    if (rowId > 0) {
        SessionRepository repo;
        if (!repo.remove(rowId)) {
            qWarning() << "Daily::deleteJournalSession(): Failed to remove session from database";
        }
    }

    delete journal;
}

void Daily::Unload(QDate date)
{
    finishAlign(false);   // profile close, import, purge and app exit cannot be cancelled

    if (!date.isValid()) {
        date = getDate();
        if (!date.isValid()) {
            graphView()->setDay(nullptr);
            return;
        }
    }
    saveJournal(date);
}

// Stores the journal notes of \a date. Also used on its own when the notes editor loses focus,
// which must not end time alignment (Unload does).
void Daily::saveJournal(QDate date)
{
    // Update the journal notes
    set_JournalNotesHtml(date, ui->JournalNotes->toHtml());
    Session *journal = GetJournalSession(date);
    if (journal) {
        if (journal->IsChanged()) {
            if (isJournalSessionEmpty(journal)) {
                deleteJournalSession(journal, date);
            } else {
                journal->settings[LastUpdated] = QDateTime::currentDateTime();
                journal->StoreToDatabase();
                journal->SetChanged(false);
            }
        }
    }
    UpdateCalendarDay(date);
}

void Daily::on_JournalNotesItalic_clicked()
{
    QTextCursor cursor = ui->JournalNotes->textCursor();
    if (!cursor.hasSelection())
        cursor.select(QTextCursor::WordUnderCursor);

    QTextCharFormat format=cursor.charFormat();

    format.setFontItalic(!format.fontItalic());


    cursor.mergeCharFormat(format);

}

void Daily::on_JournalNotesBold_clicked()
{
    QTextCursor cursor = ui->JournalNotes->textCursor();
    if (!cursor.hasSelection())
        cursor.select(QTextCursor::WordUnderCursor);

    QTextCharFormat format=cursor.charFormat();

    int fw=format.fontWeight();
    if (fw!=QFont::Bold)
        format.setFontWeight(QFont::Bold);
    else
        format.setFontWeight(QFont::Normal);

    cursor.mergeCharFormat(format);

}

QVector<int> journalNotesFontSizeArray={10,15,20};
//QVector<int> journalNotesFontSizeArray={10,15,25};

void Daily::on_JournalNotesFontsize_activated(int index)
{
    int fontsize = journalNotesFontSizeArray[index];

    QTextCursor cursor = ui->JournalNotes->textCursor();
    if (cursor.atEnd()  && cursor.atStart() ) {
        // set default font size
        QFont defaultFont = ui->JournalNotes->font();
        defaultFont.setPointSize(fontsize);
        defaultFont.setItalic(false);
        defaultFont.setBold(false);
        ui->JournalNotes->setFont(defaultFont);
    }

    if (!cursor.hasSelection())
        cursor.select(QTextCursor::WordUnderCursor);
    QTextCharFormat format=cursor.charFormat();

    QFont font=format.font();
    font.setPointSize(fontsize);
    format.setFont(font);

    cursor.mergeCharFormat(format);
}

void Daily::on_JournalNotesColour_clicked()
{
    QColor col=QColorDialog::getColor(COLOR_Black,this,tr("Pick a Colour")); //,QColorDialog::NoButtons);
    if (!col.isValid()) return;

    QTextCursor cursor = ui->JournalNotes->textCursor();
    if (!cursor.hasSelection())
        cursor.select(QTextCursor::WordUnderCursor);

    QBrush b(col);
    QPalette newPalette = palette();
    newPalette.setColor(QPalette::ButtonText, col);
    ui->JournalNotesColour->setPalette(newPalette);

    QTextCharFormat format=cursor.charFormat();

    format.setForeground(b);

    cursor.setCharFormat(format);
}
Session * Daily::CreateJournalSession(QDate date)
{
    return GetOrCreateJournalSession(date);
}

Session * Daily::GetJournalSession(QDate date , bool create) // Get the first journal session
{
    Day *day=p_profile->GetDay(date, MT_JOURNAL);
    if (day) {
        Session * session = day->firstSession(MT_JOURNAL);
        if (!session && create) {
            session = CreateJournalSession(date);
        }
        return session;
    }
    return nullptr;
}


void Daily::redrawWithZoom()
{
    if (!GraphView || GraphView->isEmpty()) return;

    // Save current viewport from the first visible graph with a valid range
    qint64 savedMin = 0, savedMax = 0;
    for (int i = 0; i < GraphView->size(); ++i) {
        gGraph* g = (*GraphView)[i];
        if (g->visible() && g->min_x < g->max_x) {
            savedMin = g->min_x;
            savedMax = g->max_x;
            break;
        }
    }

    // Force each graph to recalculate its physical extent from the corrected session times,
    // then clamp the saved viewport to the new physical bounds
    qint64 newMin = 0, newMax = 0;
    for (int i = 0; i < GraphView->size(); ++i) {
        gGraph* g = (*GraphView)[i];
        qint64 gMin = g->MinX();
        qint64 gMax = g->MaxX();
        if (gMin < gMax) {
            if (newMin == 0 || gMin < newMin) newMin = gMin;
            if (gMax > newMax) newMax = gMax;
        }
    }

    if (newMin == 0 || newMax <= newMin) {
        GraphView->redraw();
        return;
    }

    if (savedMin == 0 || savedMax <= savedMin) {
        // No prior zoom — show full extent
        GraphView->SetXBounds(newMin, newMax);
        return;
    }

    // Clamp saved viewport to new physical extent
    qint64 clampedMin = qMax(savedMin, newMin);
    qint64 clampedMax = qMin(savedMax, newMax);
    if (clampedMax <= clampedMin) {
        clampedMin = newMin;
        clampedMax = newMax;
    }
    GraphView->SetXBounds(clampedMin, clampedMax);
}

void Daily::RedrawGraphs()
{
    // setting this here, because it needs to be done when preferences change
    if (p_profile->cpap->showLeakRedline()) {
        schema::channel[CPAP_Leak].setUpperThreshold(p_profile->cpap->leakRedline());
    } else {
        schema::channel[CPAP_Leak].setUpperThreshold(0); // switch it off
    }

    QFont appFont = QApplication::font();
    dateDisplay->setFont(appFont);

    GraphView->redraw();
}

void Daily::on_LineCursorUpdate(double time)
{
    if (time > 1) {
        // use local time since this string is displayed to the user
        QDateTime dt = QDateTime::fromMSecsSinceEpoch(time, QTimeZone::systemTimeZone());
        QString txt = QLocale().toString(dt, "MMM dd HH:mm:ss.zzz");
        dateDisplay->setText(txt);
    } else dateDisplay->setText(QString(GraphView->emptyText()));
}

void Daily::on_RangeUpdate(double minx, double /*maxx*/)
{
    if (minx > 1) {
        dateDisplay->setText(GraphView->getRangeString());
    } else {
        dateDisplay->setText(QString(GraphView->emptyText()));
    }
}


void Daily::on_treeWidget_itemClicked(QTreeWidgetItem *item, int )
{
    if (!item) return;
    QTreeWidgetItem* parent = item->parent();
    if (!parent) return;
    gGraph *g=GraphView->findGraph(STR_GRAPH_SleepFlags);
    if (!g) return;
    QDateTime d;
    if (!item->data(0,Qt::UserRole).isNull()) {
        int eventType = parent->type();
        qint64 time = item->data(0,Qt::UserRole).toLongLong();

        // for events display 3 minutes before and 20 seconds after
        // for start time skip abit before graph
        // for end   time skip abut after graph

        qint64 period = qint64(p_profile->general->eventWindowSize())*60000L;  // eventwindowsize units  minutes
        qint64 small  = period/10;

        qint64 start,end;
        if (eventType == ScoringMenus::kTreeNodeType) {   // a manual edit: centred
            start = time - period / 2;
            end = time + period / 2;
        } else if (eventType == eventTypeStart ) {
            start = time - small;
            end = time + period;
        } else {
            start = time - period;
            end   = time + small;
        }

        GraphView->SetXBounds(start,end);
    }
}

void Daily::on_treeWidget_itemSelectionChanged()
{
    if (ui->treeWidget->selectedItems().size()==0) return;
    QTreeWidgetItem *item=ui->treeWidget->selectedItems().at(0);
    if (!item) return;
    on_treeWidget_itemClicked(item, 0);
}

void Daily::on_JournalNotesUnderline_clicked()
{
    QTextCursor cursor = ui->JournalNotes->textCursor();
    if (!cursor.hasSelection())
        cursor.select(QTextCursor::WordUnderCursor);

    QTextCharFormat format=cursor.charFormat();

    format.setFontUnderline(!format.fontUnderline());

    cursor.mergeCharFormat(format);
}

void Daily::on_prevDayButton_clicked()
{
    // These leave the day before on_ReloadDay runs, so ask about an unsaved shift here.
    if (!finishAlign(true)) return;
    if (previous_date.isValid()) {
         Unload(previous_date);
    }
    if (!p_profile->ExistsAndTrue("SkipEmptyDays")) {
        LoadDate(previous_date.addDays(-1));
    } else {
        QDate d=previous_date;
        for (int i=0;i<90;i++) {
            d=d.addDays(-1);
            if (p_profile->GetDay(d)) {
                LoadDate(d);
                break;
            }
        }
    }
}

bool Daily::eventFilter(QObject *object, QEvent *event)
{
    // a drop-down list of the scoring bar closed by a click on the graph: that click is not a zoom
    if (event->type() == QEvent::Hide && ((m_scoringType && object == m_scoringType->view()->window())
                                          || (m_scoringWindow && object == m_scoringWindow->view()->window()))) {
        GraphView->ignoreMouseFor(400);
        return false;
    }
    if (object == ui->JournalNotes && event->type() == QEvent::FocusOut) {
        // Trigger immediate save of journal when we focus out from it so we never
        // lose any journal entry text...
        if (previous_date.isValid()) {
            saveJournal(previous_date);
        }
    }
    return false;
}

void Daily::on_nextDayButton_clicked()
{
    // These leave the day before on_ReloadDay runs, so ask about an unsaved shift here.
    if (!finishAlign(true)) return;
    if (previous_date.isValid()) {
         Unload(previous_date);
    }
    if (!p_profile->ExistsAndTrue("SkipEmptyDays")) {
        LoadDate(previous_date.addDays(1));
    } else {
        QDate d=previous_date;
        for (int i=0;i<90;i++) {
            d=d.addDays(1);
            if (p_profile->GetDay(d)) {
                LoadDate(d);
                break;
            }
        }
    }
}

void Daily::on_calButton_toggled(bool checked)
{
    bool b=checked;
    ui->calendarFrame->setVisible(b);
    AppSetting->setCalendarVisible(b);

    if (!b) {
        ui->calButton->setArrowType(Qt::DownArrow);
    } else {
        ui->calButton->setArrowType(Qt::UpArrow);
    }
}


void Daily::on_todayButton_clicked()
{
    // These leave the day before on_ReloadDay runs, so ask about an unsaved shift here.
    if (!finishAlign(true)) return;
    if (previous_date.isValid()) {
         Unload(previous_date);
    }
//    QDate d=QDate::currentDate();
//    if (d > p_profile->LastDay()) {
        QDate lastcpap = p_profile->LastDay(MT_CPAP);
        QDate lastoxi = p_profile->LastDay(MT_OXIMETER);

        QDate d = qMax(lastcpap, lastoxi);
//    }
    LoadDate(d);
}

void Daily::on_evViewSlider_valueChanged(int value)
{
    ui->evViewLCD->display(value);
    p_profile->general->setEventWindowSize(value);

    int winsize=value*60;

    gGraph *g=GraphView->findGraph(STR_GRAPH_SleepFlags);
    if (!g) return;
    qint64 st=g->min_x;
    qint64 et=g->max_x;
    qint64 len=et-st;
    qint64 d=st+len/2.0;

    st=d-(winsize/2)*1000;
    et=d+(winsize/2)*1000;
    if (st<g->rmin_x) {
        st=g->rmin_x;
        et=st+winsize*1000;
    }
    if (et>g->rmax_x) {
        et=g->rmax_x;
        st=et-winsize*1000;
    }
    GraphView->SetXBounds(st,et);
}

static QRegularExpression emptyStr("^\\s*$") ;
void Daily::verifyBookMarkName(QTableWidgetItem* item) {
    if (!item) {
        return;
    }

    int column=item->column();
    if (column != 1) {
        int row=item->row();
        item = ui->bookmarkTable->item(row,1);
    }
    // item now points to bookmarks that has notes (text).
    if (item->text().contains(emptyStr) ) {
        bool ok=false;
        qint64 start=item->data(Qt::UserRole).toLongLong(&ok);
        QDateTime d=QDateTime::fromSecsSinceEpoch(start/1000L, QTimeZone::systemTimeZone());
        QString text = tr("Bookmark at %1").arg(d.time().toString("HH:mm:ss"));
        item->setText(text);
    }
}

void Daily::on_bookmarkTable_currentItemChanged(QTableWidgetItem *item, QTableWidgetItem *item2)
{
    if(!item) {
        // can get here at times.
        if(item2) {
            DEBUGCI QQ(row,item2->row()) QQ(col,item2->column()) O(item2->text());
        }
        return;
    }
    int row=item->row();
    qint64 st,et;

    qint64 drift = 0;
    Day * dday=p_profile->GetDay(previous_date,MT_CPAP);
    if (dday) {
        for (Session* s : dday->sessions)
            if (s->type() == MT_CPAP) { drift = s->correctionMs(); break; }
    }

    QTableWidgetItem *it=ui->bookmarkTable->item(row,1);
    bool ok;

    // Add drift back in (it was removed in addBookmark)
    st=it->data(Qt::UserRole).toLongLong(&ok) + drift;
    et=it->data(Qt::UserRole+1).toLongLong(&ok) + drift;
    qint64 st2=0,et2=0,st3,et3;
    Day * day=p_profile->GetGoodDay(previous_date,MT_CPAP);
    if (day) {
        st2=day->first();
        et2=day->last();
    }
    Day * oxi=p_profile->GetGoodDay(previous_date,MT_OXIMETER);
    if (oxi) {
        st3=oxi->first();
        et3=oxi->last();
    }
    if (oxi && day) {
        st2=qMin(st2,st3);
        et2=qMax(et2,et3);
    } else if (oxi) {
        st2=st3;
        et2=et3;
    } else if (!day) return;
    if ((et<st2) || (st>et2)) {
        mainwin->Notify(tr("This bookmark is in a currently disabled area.."));
        return;
    }

    if (st<st2) st=st2;
    if (et>et2) et=et2;
    GraphView->SetXBounds(st,et);
    GraphView->redraw();
}

void Daily::addBookmark(qint64 st, qint64 et, QString text)
{
    ui->bookmarkTable->blockSignals(true);
    QDateTime d=QDateTime::fromSecsSinceEpoch(st/1000L, QTimeZone::systemTimeZone());
    int row=ui->bookmarkTable->rowCount();
    ui->bookmarkTable->insertRow(row);
    QTableWidgetItem *tw=new QTableWidgetItem(text);
    QTableWidgetItem *dw=new QTableWidgetItem(d.time().toString("HH:mm:ss"));
    dw->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEnabled);
    ui->bookmarkTable->setItem(row,0,dw);
    ui->bookmarkTable->setItem(row,1,tw);
    qint64 drift = 0;
    Day * day=p_profile->GetDay(previous_date,MT_CPAP);
    if (day) {
        for (Session* s : day->sessions)
            if (s->type() == MT_CPAP) { drift = s->correctionMs(); break; }
    }

    // Counter correction for storage, in case user changes it later on
    // This won't fix the text string names..

    tw->setData(Qt::UserRole,st-drift);
    tw->setData(Qt::UserRole+1,et-drift);

    ui->bookmarkTable->blockSignals(false);
    update_Bookmarks();
    mainwin->updateFavourites();

}

void Daily::on_addBookmarkButton_clicked()
{
    qint64 st,et;
    GraphView->GetXBounds(st,et);
    QDateTime d=QDateTime::fromSecsSinceEpoch(st/1000L, QTimeZone::systemTimeZone());
    addBookmark(st,et,"" );
}

void Daily::update_Bookmarks()
{
    QVariantList start;
    QVariantList end;
    QStringList notes;
    QTableWidgetItem *item;
    for (int row=0;row<ui->bookmarkTable->rowCount();row++) {
        item=ui->bookmarkTable->item(row,1);
        verifyBookMarkName(item);

        start.push_back(item->data(Qt::UserRole));
        end.push_back(item->data(Qt::UserRole+1));
        notes.push_back(item->text());
    }
    Session *journal=GetJournalSession(previous_date);
    if (!journal) {
        journal=CreateJournalSession(previous_date);
    }
    if (!journal) { return; }

    journal->settings[Bookmark_Start]=start;
    journal->settings[Bookmark_End]=end;
    journal->settings[Bookmark_Notes]=notes;
    journal->settings[LastUpdated]=QDateTime::currentDateTime();
    journal->SetChanged(true);
    BookmarksChanged=true;
    mainwin->updateFavourites();
}

void Daily::on_removeBookmarkButton_clicked()
{
    int row=ui->bookmarkTable->currentRow();
    if (row>=0) {
        ui->bookmarkTable->blockSignals(true);
        ui->bookmarkTable->removeRow(row);
        ui->bookmarkTable->blockSignals(false);
        update_Bookmarks();
    }
    mainwin->updateFavourites();
}

#ifndef REMOVE_FITNESS
void Daily::set_NotesUI(QString htmlNote) {
    ui->JournalNotes->setHtml(htmlNote);
};

void Daily::set_BmiUI(double user_weight_kg) {
    if ((user_height_cm>zeroD) && (user_weight_kg>zeroD)) {
        double bmi = calculateBMI(user_weight_kg, user_height_cm);
        QString label=QString("B.M.I   %1").arg(bmi,0,'f',2);
        ui->BMIlabel->setText(label);
        ui->BMIlabel->setVisible(true);
    } else {
        // BMI now zero - remove it
        // And make it invisible
        ui->BMIlabel->setVisible(false);
    }
    if (mainwin) {
        mainwin->updateOverview();
    }
};

void Daily::set_WeightUI(double kg) {
    ui->weightSpinBox->blockSignals(true);
    ui->weightSpinBox->setDecimals(WEIGHT_SPIN_BOX_DECIMALS);
    if (p_profile->general->unitSystem()==US_Metric) {
        ui->weightSpinBox->setSuffix(QString(" %1").arg(STR_UNIT_KG));
        ui->weightSpinBox->setValue(kg);
    } else {
        double lbs = kg * pounds_per_kg;
        ui->weightSpinBox->setSuffix(QString(" %1").arg(STR_UNIT_POUND));
        ui->weightSpinBox->setValue(lbs);
    }
    ui->weightSpinBox->blockSignals(false);
    set_BmiUI(kg);
};

void Daily::set_BookmarksUI( QVariantList& start , QVariantList& end , QStringList& notes, qint64 drift) {
    ui->bookmarkTable->blockSignals(true);
    ui->bookmarkTable->setRowCount(0);
    // Careful with drift here - apply to the label but not the
    // stored data (which will be saved if journal changes occur).
    bool ok;
    int qty = start.size();
    for (int i=0;i<qty;i++) {
        qint64 st=start.at(i).toLongLong(&ok);
        qint64 et=end.at(i).toLongLong(&ok);

        QDateTime d=QDateTime::fromSecsSinceEpoch((st+drift)/1000L);
        ui->bookmarkTable->insertRow(i);
        QTableWidgetItem *tw=new QTableWidgetItem(notes.at(i));
        QTableWidgetItem *dw=new QTableWidgetItem(d.time().toString("HH:mm:ss"));
        dw->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEnabled);
        ui->bookmarkTable->setItem(i,0,dw);
        ui->bookmarkTable->setItem(i,1,tw);
        tw->setData(Qt::UserRole,st);
        tw->setData(Qt::UserRole+1,et);
        verifyBookMarkName(tw);
    }
    ui->bookmarkTable->blockSignals(false);
}

void Daily::on_bookmarkTable_itemChanged(QTableWidgetItem *)
{
    update_Bookmarks();
}

/*
Feelings (historically called "ZombieMeter" in code)

Values are stored in the database as an integer in the range 0–100, where 0 means "not set".
The UI offers two display modes, toggled by the /10 / /100 button:
  - /100 mode: spinbox shows 0–100, single-step 10
  - /10  mode: spinbox shows 0.0–10.0 (value/10), single-step 1
The slider always moves in the 0–100 range and maps directly to the stored value.

Historical note: OSCAR 1.x used a mixed encoding — old data used 0–10 (5 = not set),
newer 1.x data used value+20 (stored 20–120 for 0–100). Both encodings were normalised
to 0–100 during the 1.x → 2.0 import.
*/
void Daily::setup_ZombieUIWidgets(int zombieValue, bool zombieMode, bool setup) {
    ui->ZombieSpinBox->blockSignals(true);
    ui->ZombieSlider->blockSignals(true);
    // Feelings values are stored as 0–100 (0 = not set). Clamp any out-of-range value.
    int value100 = qBound(0, zombieValue, 100);

    ui->ZombieSlider->setValue(value100);

    // new setup spin box
    double spinValue = value100;
    if (setup) {
        ui->ZombieSpinBox->setMaximum(zombieMode ?  100 : 10);
        ui->ZombieSpinBox->setDecimals(zombieMode ?  0 : 1);
        ui->ZombieSpinBox->setSingleStep(zombieMode ?  10 : 1);
        ui->Units10_100->setText(zombieMode ? QStringLiteral("0 .. 100") : QStringLiteral("0 .. 10.0"));
    }
    ui->ZombieSpinBox->setValue(zombieMode ? spinValue  : (spinValue/10.0));

    ui->ZombieSlider->blockSignals(false);
    ui->ZombieSpinBox->blockSignals(false);
}

void Daily::set_ZombieUI(int zombieValue, bool init)
{
    setup_ZombieUIWidgets(zombieValue, p_profile->appearance->zombieMode(),init );
}

void Daily::on_ZombieSlider_valueChanged(int uiValue)
{
    // Slider position is the value (0–100 = not set to maximum).
    set_ZombieUI(uiValue);
    set_JournalZombie(previous_date, uiValue);
    mainwin->updateOverview();
}

void Daily::on_ZombieSpinBox_valueChanged(double spinValue)
{
    if (ui->ZombieSpinBox->decimals() == 1) {
        spinValue *=10;
    }
    on_ZombieSlider_valueChanged(spinValue);
}

void Daily::on_Units10_100_clicked(){
    bool mode=p_profile->appearance->zombieMode();
    p_profile->appearance->setZombieMode(!mode);
    int uiValue = ui->ZombieSlider->value();
    set_ZombieUI(uiValue, true);
}

void Daily::on_weightSpinBox_valueChanged(double )
{
    on_weightSpinBox_editingFinished();
}

void Daily::on_weightSpinBox_editingFinished()
{
    user_height_cm = p_profile->user->height();
    double kg = ui->weightSpinBox->value();
    if (p_profile->general->unitSystem()==US_English) {
        double lbs = ui->weightSpinBox->value();
        kg =  lbs*kgs_per_pound; // convert pounds to kg.
    }
    if (kg < zeroD) kg = 0.0;
    set_JournalWeightValue(previous_date,kg) ;
    set_BmiUI(kg);
    gGraphView *gv=mainwin->getOverview()->graphView();
    gGraph *g;
    if (gv) {
        g=gv->findGraph(STR_GRAPH_Weight);
        if (g) g->setDay(nullptr);
    }
    if (gv) {
        g=gv->findGraph(STR_GRAPH_BMI);
        if (g) g->setDay(nullptr);
    }
    mainwin->updateOverview();
}
#endif

QString Daily::GetDetailsText()
{
    QTextDocument * doc = webView->document();
    QString content = doc->toHtml();

    return content;
}

void Daily::setGraphText () {
    int numOff = 0;
    int numTotal = 0;

    gGraph *g;
    for (int i=0;i<GraphView->size();i++) {
        g=(*GraphView)[i];
        if (!g->isEmpty()) {
            numTotal++;
            if (!g->visible()) {
                numOff++;
            }
        }
    }
    ui->graphCombo->setItemIcon(0, numOff ? *icon_warning : *icon_up_down);
    QString graphText;
    int lastIndex = ui->graphCombo->count()-1;  // account for hideshow button
    if (numOff == 0) {
        // all graphs are shown
        graphText = QObject::tr("%1 Graphs").arg(numTotal);
        ui->graphCombo->setItemText(lastIndex,STR_HIDE_ALL_GRAPHS);
    } else {
        // some graphs are hidden
        graphText = QObject::tr("%1 of %2 Graphs").arg(numTotal-numOff).arg(numTotal);
        if (numOff == numTotal) {
            // all graphs are hidden
            ui->graphCombo->setItemText(lastIndex,STR_SHOW_ALL_GRAPHS);
        }
    }
    ui->graphCombo->setItemText(0, graphText);
    ui->graphCombo->model()->setData(
        ui->graphCombo->model()->index(lastIndex, 0),
        numOff == 0 ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
}

void Daily::setFlagText () {
    int numOff = 0;
    int numTotal = 0;

    int lastIndex = ui->eventsCombo->count()-1;  // account for hideshow button
    for (int i=1; i < lastIndex; ++i) {
        numTotal++;
        ChannelID code = ui->eventsCombo->itemData(i, Qt::UserRole).toUInt();
        #if defined(STEADY_BREATHING)
        if (AppSetting->steadyBreathing()!=SB_ACTIVE) {
            if (code == CPAP_SteadyBreathing || code == CPAP_SteadyBreathingFlag)  {
                continue;
            }
        }
        #endif
        schema::Channel * chan = &schema::channel[code];

        if (!chan->enabled())
            numOff++;
    }

    int numOn=numTotal;
    ui->eventsCombo->setItemIcon(0, numOff ? *icon_warning : *icon_up_down);
    QString flagsText;
    if (numOff == 0) {
        flagsText = (QObject::tr("%1 Event Types")+"       ").arg(numTotal);
        ui->eventsCombo->setItemText(lastIndex,STR_HIDE_ALL_EVENTS);
    } else {
        numOn-=numOff;
        flagsText = QObject::tr("%1 of %2 Event Types").arg(numOn).arg(numTotal);
        if (numOn==0) ui->eventsCombo->setItemText(lastIndex,STR_SHOW_ALL_EVENTS);
    }

    ui->eventsCombo->setItemText(0, flagsText);
    ui->eventsCombo->model()->setData(
        ui->eventsCombo->model()->index(lastIndex, 0),
        numOff == 0 ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
    sleepFlagsGroup->refreshConfiguration(sleepFlags); // need to know display changes before painting.
    analysisFlagsGroup->refreshConfiguration(analysisFlags);   // its rows must not overlap either
}

void Daily::showAllGraphs(bool show) {
    //Skip over first button - label for comboBox
    int lastIndex = ui->graphCombo->count()-1;
    for (int i=1;i<lastIndex;i++) {
        showGraph(i,show);
    }
    setGraphText();
    updateCube();
    GraphView->updateScale();
    GraphView->redraw();
}

void Daily::showGraph(int index,bool show, bool updateGraph) {
    ui->graphCombo->setItemData(index,show,Qt::UserRole);
    ui->graphCombo->setItemIcon(index, show ? *icon_on : *icon_off);
    ui->graphCombo->model()->setData(
        ui->graphCombo->model()->index(index, 0),
        show ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
    if (!updateGraph) return;
    gGraph* graph=GraphView->findGraph(ui->graphCombo->itemData(index, kGraphNameRole).toString());   // the list's text may be shared
    if (graph) graph->setVisible(show);
}

void Daily::on_graphCombo_activated(int index)
{
    if (index<0) return;
    int lastIndex = ui->graphCombo->count()-1;
    if (index > 0) {
        bool nextOn =!ui->graphCombo->itemData(index,Qt::UserRole).toBool();
        if ( index == lastIndex ) {
            // user just pressed hide show button - toggle sates of the button and apply the new state
            showAllGraphs(nextOn);
            showGraph(index,nextOn,false);
        } else {
            showGraph(index,nextOn,true);
        }
        reopenComboPopup(ui->graphCombo);
    }
    ui->graphCombo->setCurrentIndex(0);
    setGraphText();
    updateCube();
    GraphView->updateScale();
    GraphView->redraw();
}

void Daily::updateCube()
{
    //brick..
    if ((GraphView->visibleGraphs()==0)) {
        if (ui->graphCombo->count() > 0) {
            GraphView->setEmptyText(STR_Empty_NoGraphs);
        } else {
            if (!p_profile->GetGoodDay(getDate(), MT_CPAP)
              && !p_profile->GetGoodDay(getDate(), MT_OXIMETER)
              && !p_profile->GetGoodDay(getDate(), MT_SLEEPSTAGE)
              && !p_profile->GetGoodDay(getDate(), MT_POSITION)) {
                GraphView->setEmptyText(STR_Empty_NoData);

            } else {
                if (GraphView->emptyText() != STR_Empty_Brick)
                    GraphView->setEmptyText(STR_Empty_SummaryOnly);
            }
        }
    }
}


void Daily::updateGraphCombo()
{
    ui->graphCombo->clear();
    gGraph *g;

    ui->graphCombo->addItem(*icon_up_down, "", true);   // text updated in setGRaphText

    for (int i=0;i<GraphView->size();i++) {
        g=(*GraphView)[i];
        if (g->isEmpty()) continue;

        bool vis = g->visible();
        ui->graphCombo->addItem(vis ? *icon_on : *icon_off, g->listName(), vis);
        int idx = ui->graphCombo->count() - 1;
        ui->graphCombo->setItemData(idx, g->name(), kGraphNameRole);
        ui->graphCombo->model()->setData(
            ui->graphCombo->model()->index(idx, 0),
            vis ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
        if (g->isComputed()) {   // OSCAR's own graphs stand out in the list as on the page
            ui->graphCombo->model()->setData(ui->graphCombo->model()->index(idx, 0), gGraph::computedBackground(), Qt::BackgroundRole);
        }
    }
    ui->graphCombo->addItem(*icon_on,STR_HIDE_ALL_GRAPHS,true);
    ui->graphCombo->setCurrentIndex(0);
    setGraphText();
    updateCube();
}

void Daily::updateEventsCombo(Day* day) {

    quint32 chans = schema::SPAN | schema::FLAG | schema::MINOR_FLAG;
    if (p_profile->general->showUnknownFlags()) chans |= schema::UNKNOWN;

    QList<ChannelID> available;
    if (day) available.append(day->getSortedMachineChannels(chans));
    const bool analysisOn = analysis::analysisShown();
    available.removeIf([analysisOn](ChannelID c) { return !channelShown(c, analysisOn); });
    available = analysis::analysisChannelsLast(available);

    ui->eventsCombo->clear();
    ui->eventsCombo->addItem(*icon_up_down, "", 0);   // text updated in setflagText
    for (int i=0; i < available.size(); ++i) {
        ChannelID code = available.at(i);
        #if false && defined(STEADY_BREATHING)
        if (!AppSetting->steadyBreathing()==SB_ACTIVE) {
            if (code == CPAP_SteadyBreathing || code == CPAP_SteadyBreathingFlag)  {
                continue;
            }
        }
        #endif
        int comboxBoxIndex = i+1;
        schema::Channel & chan = schema::channel[code];
        bool on = chan.enabled();
        ui->eventsCombo->addItem(on ? *icon_on : *icon_off, chan.label(), code);
        ui->eventsCombo->setItemData(comboxBoxIndex, chan.fullname(), Qt::ToolTipRole);
        ui->eventsCombo->model()->setData(
            ui->eventsCombo->model()->index(comboxBoxIndex, 0),
            on ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
        if (chan.isComputed()) {   // OSCAR's own stand out in the list as the graphs do
            ui->eventsCombo->model()->setData(ui->eventsCombo->model()->index(comboxBoxIndex, 0), gGraph::computedBackground(), Qt::BackgroundRole);
        }
        dailySearchTab->updateEvents(code,chan.fullname());
    }
    ui->eventsCombo->addItem(*icon_on,"" , Qt::ToolTipRole);
    ui->eventsCombo->setCurrentIndex(0);
    setFlagText();
}

void Daily::syncEventsCombo()
{
    const int lastIndex = ui->eventsCombo->count() - 1;
    for (int i = 1; i < lastIndex; i++) {
        const bool on = schema::channel[ui->eventsCombo->itemData(i, Qt::UserRole).toUInt()].enabled();
        ui->eventsCombo->setItemIcon(i, on ? *icon_on : *icon_off);
        ui->eventsCombo->model()->setData(ui->eventsCombo->model()->index(i, 0), on ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
    }
    setFlagText();
}

void Daily::showAllEvents(bool show) {
    // Mark all events as active
    int lastIndex = ui->eventsCombo->count()-1;  // account for hideshow button
    for (int i=1;i<lastIndex;i++) {
        // If disabled, emulate a click to enable the event
        ChannelID code = ui->eventsCombo->itemData(i, Qt::UserRole).toUInt();
        #if false && defined(STEADY_BREATHING)
        if (!AppSetting->steadyBreathing()==SB_ACTIVE) {
            if (code == CPAP_SteadyBreathing || code == CPAP_SteadyBreathingFlag)  {
                continue;
            }
        }
        #endif
        schema::Channel * chan = &schema::channel[code];
        if (chan->enabled()!=show) {
            Daily::on_eventsCombo_activated(i);
        }
    }
    ui->eventsCombo->setItemData(lastIndex,show,Qt::UserRole);
    ui->eventsCombo->setCurrentIndex(0);
    setFlagText();
}

void Daily::on_eventsCombo_activated(int index)
{
    if (index<0)
        return;

    int lastIndex = ui->eventsCombo->count()-1;
    if (index > 0) {
        if ( index == lastIndex ) {
            bool nextOn =!ui->eventsCombo->itemData(index,Qt::UserRole).toBool();
            showAllEvents(nextOn);
        } else {
            ChannelID code = ui->eventsCombo->itemData(index, Qt::UserRole).toUInt();
            schema::Channel * chan = &schema::channel[code];

            bool b = !chan->enabled();
            chan->setEnabled(b);
            ui->eventsCombo->setItemIcon(index,b ? *icon_on : *icon_off);
            ui->eventsCombo->model()->setData(
                ui->eventsCombo->model()->index(index, 0),
                b ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
        }
        reopenComboPopup(ui->eventsCombo);
    }

    ui->eventsCombo->setCurrentIndex(0);
    setFlagText();
    GraphView->redraw();
}

void Daily::on_splitter_2_splitterMoved(int, int)
{
    int size = ui->splitter_2->sizes()[0];
    if (size == 0) return;
//  qDebug() << "Left Panel width set to " << size;
    AppSetting->setDailyPanelWidth(size);
}

void Daily::on_graphHelp_clicked() {
    if (!saveGraphLayoutSettings) {
        saveGraphLayoutSettings= new SaveGraphLayoutSettings("daily",this);
    }
    if (saveGraphLayoutSettings) {
        saveGraphLayoutSettings->hintHelp();
    }
}

void Daily::on_layout_clicked() {
    if (!saveGraphLayoutSettings) {
        saveGraphLayoutSettings= new SaveGraphLayoutSettings("daily",this);
    }
    if (saveGraphLayoutSettings) {
        saveGraphLayoutSettings->triggerLayout(GraphView);
    }
}

// ---------------------------------------------------------------------------
// Time alignment (Align bar)
// ---------------------------------------------------------------------------

QList<Machine *> Daily::alignCandidates(Day *day) const
{
    QList<Machine *> result;
    if (!day) return result;
    for (Session *sess : day->sessions) {
        Machine *mach = sess ? sess->machine() : nullptr;
        if (!mach || (mach->type() == MT_CPAP) || !Machine::isCorrectableType(mach->type())) continue;
        if ((mach->getDatabaseId() <= 0) || result.contains(mach)) continue;
        result.append(mach);
    }
    // Oximeters first: they are the usual reason to align.
    std::stable_partition(result.begin(), result.end(), [](Machine *m) { return m->type() == MT_OXIMETER; });
    return result;
}

QSet<QString> Daily::alignTargetGraphs(Machine *mach, Day *day) const
{
    QSet<QString> names;
    if (!mach || !day) return names;
    for (auto it = graphlist.constBegin(); it != graphlist.constEnd(); ++it) {
        if (!it.value()) continue;
        const ChannelID code = schema::channel[it.key()].id();
        if (code == 0) continue;   // not a channel graph (event flags, pie, ...)
        for (Session *sess : day->sessions) {
            if (sess && (sess->machine() == mach) && sess->channelExists(code)) {
                names.insert(it.value()->name());
                break;
            }
        }
    }
    return names;
}

void Daily::updateAlignButton(Day *day)
{
    if (alignButton) alignButton->setVisible(!alignCandidates(day).isEmpty());
}

void Daily::startAlign(Machine *mach)
{
    Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;
    if (!day || !mach) {
        stopAlign();
        return;
    }
    if (mainwin && mainwin->timeCorrectionsDialogHasStagedChange()) {
        GraphView->releaseKeyboard();   // see finishAlign()
        QMessageBox::information(this, tr("Align Device Time"),
            tr("Save or cancel the change in the Time Corrections window first."));
        stopAlign();
        return;
    }
    if (!m_alignSession->begin(mach, previous_date)) {
        stopAlign();
        return;
    }
    m_alignBar->setDevices(alignCandidates(day), mach);
    m_alignBar->setOffset(m_alignSession->offsetMs());
    m_alignBar->setSameAsLastNightEnabled(m_alignSession->previousNightOffset().has_value());
    refreshAlignStatus();
    m_alignBar->show();
    {
        QSignalBlocker block(alignButton);
        alignButton->setChecked(true);
    }
    GraphView->setAlignMode(true, alignTargetGraphs(mach, day));
}

// Leaves the mode; the session must already be committed or cancelled.
void Daily::stopAlign()
{
    m_alignSession->end();
    GraphView->setAlignMode(false);
    m_alignBar->hide();
    {
        QSignalBlocker block(alignButton);
        alignButton->setChecked(false);
    }
    redrawWithZoom();
}

void Daily::afterAlignSaved()
{
    stopAlign();
    if (Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr) {
        UpdateEventsTree(ui->treeWidget, day, analysis::analysisShown());   // event times include the correction
    }
    if (mainwin) {
        mainwin->refreshTimeCorrectionsDialog();
        mainwin->timeCorrectionsChanged();
    }
}

bool Daily::finishAlign(bool allowCancel)
{
    if (!m_alignSession || !m_alignSession->isActive()) return true;
    if (m_alignSession->isDirty()) {
        // The graph view grabs the keyboard while the mouse is over it; keys meant for the
        // message box would otherwise reach the graph view (Enter = save again, Esc = cancel).
        GraphView->releaseKeyboard();
        QMessageBox::StandardButtons buttons = QMessageBox::Save | QMessageBox::Discard;
        if (allowCancel) buttons |= QMessageBox::Cancel;
        const auto answer = QMessageBox::question(this, tr("Align Device Time"),
            tr("Save the time shift of %1 for %2?")
                .arg(TimeAlignBar::deviceLabel(m_alignSession->machine()),
                     QLocale().toString(m_alignSession->night(), QLocale::ShortFormat)),
            buttons, QMessageBox::Save);
        if (answer == QMessageBox::Cancel) return false;
        if (answer == QMessageBox::Save) {
            if (m_alignSession->commit()) {
                afterAlignSaved();
                return true;
            }
            QMessageBox::warning(this, tr("Align Device Time"), tr("Couldn't save the time correction."));
            if (allowCancel) return false;
        }
    }
    m_alignSession->cancel();
    stopAlign();
    return true;
}

void Daily::refreshAlignStatus()
{
    if (!m_alignSession->isActive()) return;
    QStringList notes;
    TimeAlignBar::Severity severity = TimeAlignBar::Severity::Info;
    Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;
    if (day && !day->machine(MT_CPAP)) {
        notes << tr("No CPAP data this night to align against.");
    }
    const qint64 other = m_alignSession->otherCorrectionsMs();
    if (other != 0) {
        notes << tr("Other corrections also apply: %1").arg(TimeAlignSession::formatOffset(other));
    }
    if (qAbs(m_alignSession->offsetMs()) > TimeAlignSession::kLargeOffsetMs) {
        notes << tr("Large offset - check the device clock or use a date-range correction.");
        severity = TimeAlignBar::Severity::Warning;
    }
    if (notes.isEmpty()) {
        notes << tr("Drag the framed graphs or use the buttons. Arrow keys: 10 s, Shift+arrow: 1 min.");
    }
    m_alignBar->setStatus(notes.join(QStringLiteral("  ")), severity);
}

void Daily::onAlignButtonClicked(bool checked)
{
    if (!checked) {
        if (!finishAlign(true)) {
            QSignalBlocker block(alignButton);
            alignButton->setChecked(true);
        }
        return;
    }
    const QList<Machine *> candidates = alignCandidates(p_profile ? p_profile->GetDay(previous_date) : nullptr);
    if (candidates.isEmpty()) {
        QSignalBlocker block(alignButton);
        alignButton->setChecked(false);
        return;
    }
    startAlign(candidates.first());
}

void Daily::onAlignRequestedForGraph(gGraph *graph)
{
    Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;
    for (Machine *mach : alignCandidates(day)) {
        if (!alignTargetGraphs(mach, day).contains(graph->name())) continue;
        if (m_alignSession->machine() == mach) return;             // already aligning it
        if (m_alignSession->isActive() && !finishAlign(true)) return;
        startAlign(mach);
        return;
    }
}

void Daily::onAlignDeviceChosen(Machine *mach)
{
    Machine *current = m_alignSession->machine();
    if (!mach || (mach == current)) return;
    if (!finishAlign(true)) {
        Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;
        m_alignBar->setDevices(alignCandidates(day), current);    // put the picker back
        return;
    }
    startAlign(mach);
}

void Daily::onAlignOffsetChanged(qint64 ms)
{
    m_alignBar->setOffset(ms);
    refreshAlignStatus();
    GraphView->timedRedraw(0);
}

void Daily::onAlignNudge(qint64 deltaMs)
{
    if (!m_alignSession->isActive()) return;
    m_alignSession->nudge(deltaMs);
    redrawWithZoom();
}

void Daily::onAlignDragStarted()
{
    m_alignDragBaseMs = m_alignSession->offsetMs();
}

void Daily::onAlignDragMoved(double rawDeltaMs, double msPerPx)
{
    if (!m_alignSession->isActive()) return;
    m_alignSession->setOffsetMs(m_alignDragBaseMs + TimeAlignSession::snapDelta(rawDeltaMs, msPerPx));
    const qint64 now = m_alignSession->offsetMs();
    GraphView->showAlignLabel(tr("%1  (Δ %2)")
        .arg(TimeAlignSession::formatOffset(now), TimeAlignSession::formatOffset(now - m_alignDragBaseMs)));
}

void Daily::onAlignDragFinished()
{
    redrawWithZoom();   // the device's first/last times moved: recompute the graph bounds
}

void Daily::onAlignSameAsLastNight()
{
    if (const auto previous = m_alignSession->previousNightOffset()) {
        m_alignSession->setOffsetMs(*previous);
        redrawWithZoom();
    }
}

void Daily::onAlignMoreOptions()
{
    Machine *mach = m_alignSession->machine();
    if (!finishAlign(true)) return;
    if (mainwin) mainwin->openTimeCorrections(mach);
}

void Daily::onAlignSave()
{
    if (!m_alignSession->isActive()) return;
    if (!m_alignSession->commit()) {
        GraphView->releaseKeyboard();   // see finishAlign()
        QMessageBox::warning(this, tr("Align Device Time"), tr("Couldn't save the time correction."));
        return;
    }
    afterAlignSaved();
}

void Daily::onAlignCancel()
{
    if (m_alignSession->isActive()) m_alignSession->cancel();
    stopAlign();
}

void Daily::loadAnalysis(Day *day)
{
    m_analysisResult = analysis::DayResult();
    m_analysisSource.clear();
    m_analysisShown = false;
    analysis::AnalysisService *service = mainwin ? mainwin->analysisService() : nullptr;
    if (day && service && service->params().enabled && analysis::analysisShown() && !analysis::analysableSessions(day).isEmpty()) {
        m_loadingAnalysis = true;   // its own daysChanged() is no reason to reload
        m_analysisResult = service->dayResult(day, &m_analysisSource);
        m_loadingAnalysis = false;
        m_analysisShown = m_analysisResult.hasAnalysis();   // a screener without SpO2 has its flow's
    }
    updateDifferenceOverlay();
    if (m_desatFill) {   // the shading follows the desaturations as scored, the doctor's own included
        if (m_analysisShown && m_analysisResult.hasOximetry) {
            m_desatFill->setDesaturations(m_analysisResult.oxi.desaturations, ManualScoring::oximetryOverrides(day).removeDesat);
        } else {
            m_desatFill->clearDesaturations();
        }
    }
    if (!m_analysisTab) return;
    if (m_analysisShown) m_analysisTab->setResult(m_analysisResult);
    else m_analysisTab->clear();
}

void Daily::updateDifferenceOverlay()
{
    if (!m_differenceOverlay) return;
    const bool show = m_analysisShown && p_profile && p_profile->analysis->showFlowDifferences();
    m_differenceOverlay->setSpans(show ? AnalysisPanel::differences(m_analysisResult) : QVector<DifferenceSpan>());
}

QString Daily::getAnalysisInformation(Day *day)
{
    QString html;
    analysis::AnalysisService *service = mainwin ? mainwin->analysisService() : nullptr;
    if (day && analysis::analysisShown() && service && !service->params().enabled) {   // shown, but nothing is computed
        htmlLsbSectionHeader(html, tr("Analysis (second opinion)"), LSB_ANALYSIS, AnalysisMark::pill());
        if (leftSideBarEnable[LSB_ANALYSIS]) html += AnalysisPanel::notComputedHtml() + "<hr/>\n";
        return html;
    }
    if (!day || !m_analysisShown) return html;
    htmlLsbSectionHeader(html, tr("Analysis (second opinion)"), LSB_ANALYSIS, AnalysisMark::pill());
    if (!leftSideBarEnable[LSB_ANALYSIS]) return html;
    html += AnalysisPanel::sidebarHtml(day, m_analysisResult, m_analysisSource, p_profile->analysis->spo2Thresholds(),
                                       p_profile->analysis->showGlasgowAdapted(), p_profile->analysis->showGlasgow());
    html += "<hr/>\n";
    return html;
}

void Daily::onAnalysisDaysChanged(const QList<QDate> &dates)
{
    if (m_loadingAnalysis || !dates.contains(previous_date)) return;
    refreshAnalysis();
}

void Daily::refreshAnalysis()
{
    Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;
    loadAnalysis(day);
    htmlLeftAnalysis = getAnalysisInformation(day);
    if (webView && !htmlLeftHeader.isEmpty()) setSidebarHtml(getLeftSidebar(true));

    // The graphs pick up the new channels with the day; keep the zoom.
    const QPair<qint64, qint64> shown = shownRange();
    GraphView->setDay(day);
    if (shown.second > shown.first) GraphView->SetXBounds(shown.first, shown.second);
    else GraphView->redraw();
}

QPair<qint64, qint64> Daily::shownRange() const
{
    for (int i = 0; i < GraphView->size(); ++i) {
        gGraph *g = (*GraphView)[i];
        if (g->visible() && g->min_x < g->max_x) return { g->min_x, g->max_x };
    }
    return { 0, 0 };
}

// ---- Manual scoring

void Daily::restoreSidebarScroll(int at)
{
    QScrollBar *bar = webView->verticalScrollBar();
    if (bar->maximum() >= at) {
        bar->setValue(at);
    } else {   // a long page is laid out bit by bit: once it reaches that far
        auto *once = new QMetaObject::Connection;
        *once = connect(bar, &QScrollBar::rangeChanged, this, [bar, at, once](int, int max) {
            if (max < at) return;
            bar->setValue(at);
            QObject::disconnect(*once);
            delete once;
        });
    }
}

void Daily::setSidebarHtml(const QString &html)
{
    // the same night drawn again (its analysis came in, a session switched): the list stays where
    // it was, not back at the top (doctor 2026-10-16, again 2026-10-23)
    const int at = webView->verticalScrollBar()->value();
    webView->setHtml(html);
    if (at > 0) restoreSidebarScroll(at);
}

void Daily::keepSidebarScroll()
{
    m_keepSidebarScroll = webView->verticalScrollBar()->value();
    m_keepSidebarDate = previous_date;
}

void Daily::setScoringMode(bool on)
{
    if (scoringButton) scoringButton->setChecked(on);
}

void Daily::onScoringButtonToggled(bool on)
{
    emit scoringModeChanged(on);
    GraphView->setScoringMode(on);
    m_scoringBanner->setVisible(on);
    if (!on) setRepeatType(0);   // the repeat lasts while scoring is on
    if (on) GraphView->setFocus();
}

namespace {

//! The enabled sessions of \a day that carry SpO2: an oximeter's; a CPAP's own only when no oximeter has any.
QList<Session *> spo2Sessions(Day *day)
{
    QList<Session *> oximeter, cpap;
    for (Session *s : day ? day->sessions : QList<Session *>()) {
        if (!ManualScoring::isStretchSession(s)) continue;
        const bool has = s->eventlist.contains(OXI_SPO2) || s->m_availableChannels.contains(OXI_SPO2);
        if (!has) continue;
        (s->type() == MT_CPAP ? cpap : oximeter).append(s);
    }
    return oximeter.isEmpty() ? cpap : oximeter;
}

//! The session of \a day an edit at \a t goes to (the CPAP's, or a screener's: ManualScoring::sessionForEdit).
Session *scoringSessionAt(Day *day, qint64 t, bool nasalFlow)
{
    return ManualScoring::sessionForEdit(day, t, nasalFlow);
}

QString scoringTime(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).time().toString(QStringLiteral("HH:mm:ss")); }

} // namespace

void Daily::applyScoring(const QVariantMap &choice, qint64 startMs, qint64 endMs)
{
    Day *day = p_profile->GetDay(previous_date);   // a night with only an oximeter takes stretches too
    if (!day) return;
    using ManualScoring::Kind;
    const QString action = choice.value(QStringLiteral("action")).toString();
    const ChannelID channel = choice.value(QStringLiteral("channel")).toUInt();
    const qint64 timeMs = choice.value(QStringLiteral("timeMs")).toLongLong();
    ManualScoring::Edit e;
    e.channel = channel;
    if (action == QLatin1String("add")) {
        e.kind = Kind::Add;
        e.startMs = startMs;
        e.endMs = endMs;
        if (Session *s = scoringSessionAt(day, endMs, m_scoringNasal)) ManualScoring::addEdit(s, e);
    } else if (action == QLatin1String("exclude") || action == QLatin1String("mark") || action == QLatin1String("keep")) {
        e.kind = action == QLatin1String("mark") ? Kind::Mark : action == QLatin1String("keep") ? Kind::Keep : Kind::Exclude;
        e.startMs = startMs;
        e.endMs = endMs;
        // every session the stretch touches: a flow limitation mark on the CPAP's, «Артефакт» and
        // «Не артефакт» on the oximeter's too (they change the oximetry)
        // chosen on SpO2: the sessions that carry it (an oximeter's, else a CPAP's own oximetry),
        // so an artefact there leaves the CPAP's breathing alone (review 2026-10-24)
        const QList<Session *> spo2 = m_scoringSpo2 ? spo2Sessions(day) : QList<Session *>();
        for (Session *s : day->sessions) {
            const bool takes = e.kind == Kind::Mark ? s->type() == MT_CPAP
                             : m_scoringSpo2 ? spo2.contains(s) : ManualScoring::isStretchSession(s);
            if (takes && s->first() < endMs && s->last() > startMs) ManualScoring::addEdit(s, e);
        }
    } else if (action == QLatin1String("remove") || action == QLatin1String("retype")) {
        e.kind = action == QLatin1String("remove") ? Kind::Remove : Kind::Retype;
        e.newChannel = choice.value(QStringLiteral("newChannel")).toUInt();
        e.startMs = timeMs;
        e.endMs = timeMs;
        // the event's own session: a screener's or the CPAP's, whichever drew it
        bool screener = false;
        for (const ManualScoring::EffectiveEvent &ev : m_scoringDrawn->events) {
            if (ev.originalChannel == channel && qAbs(ev.originalEndMs - timeMs) <= 1000) screener = ev.screener;
        }
        if (Session *s = ManualScoring::sessionOfKind(day, timeMs, screener)) ManualScoring::addEdit(s, e);
    } else if (action == QLatin1String("retypeAll") || action == QLatin1String("removeAll")) {
        const ChannelID to = action == QLatin1String("retypeAll") ? choice.value(QStringLiteral("newChannel")).toUInt() : 0;
        // plan first: the question names the events that will actually change
        QList<QPair<Session *, ManualScoring::BulkPlan>> plans;
        int n = 0;
        for (Session *s : day->sessions) {
            // the sessions of the clicked event's kind: the CPAP's, or a screener's (review 2026-10-24)
            const bool ofKind = m_scoringScreenerEvent ? ManualScoring::isScreenerSession(s) : s->type() == MT_CPAP;
            if (!ofKind || !s->enabled()) continue;
            plans.append({ s, ManualScoring::bulkEdits(ManualScoring::resultFor(s), channel, to) });
            n += plans.last().second.count;
        }
        if (n == 0) return;
        const QString question = to ? tr("Change all %1 events of type \"%2\" to \"%3\"?").arg(n).arg(ScoringMenus::typeName(channel), ScoringMenus::typeName(to))
                                    : tr("Remove all %1 events of type \"%2\"? They will no longer count.").arg(n).arg(ScoringMenus::typeName(channel));
        if (QMessageBox::question(this, tr("Manual scoring"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        for (const auto &p : plans) {
            if (!p.second.add.isEmpty() || !p.second.undo.isEmpty()) ManualScoring::applyBulk(p.first, p.second);
        }
    } else if (action == QLatin1String("undo")) {
        ManualScoring::undoEdit(day, choice.value(QStringLiteral("editId")).toLongLong());
    } else if (action == QLatin1String("removeAllMarks")) {
        ManualScoring::removeAllMarks(day);
    } else if (action == QLatin1String("desat")) {   // a desaturation scored by hand on SpO2 (doctor 2026-10-23)
        e.kind = Kind::Desat;
        e.startMs = startMs;
        e.endMs = endMs;
        for (Session *s : spo2Sessions(day)) {
            if (s->first() < endMs && s->last() > startMs) ManualScoring::addEdit(s, e);
        }
    } else if (action == QLatin1String("removedesat")) {   // one of the analysis' taken out, by its end
        e.kind = Kind::RemoveDesat;
        e.startMs = e.endMs = timeMs;
        for (Session *s : spo2Sessions(day)) {
            if (timeMs >= s->first() - 2000 && timeMs <= s->last() + 2000) {
                ManualScoring::addEdit(s, e);
                break;
            }
        }
    } else if (action == QLatin1String("retypeAdded")) {   // only this event added by hand
        ManualScoring::retypeEdit(day, choice.value(QStringLiteral("editId")).toLongLong(),
                                  choice.value(QStringLiteral("newChannel")).toUInt());
    } else {
        return;
    }
    scoringChanged();
}

void Daily::scoringChanged()
{
    Statistics::forgetRXChanges();   // the cached settings rows hold the old counts
    ManualScoring::storeDaySummary(p_profile->GetDay(previous_date, MT_CPAP));   // read by the SQL reports
    UpdateCalendarDay(previous_date);
    // as when a session is switched off: every page shows the corrected figures; the night reloads,
    // and the graphs stay where the doctor was looking
    // (LoadDate reloads on the next turn of the event loop: the range is put back after that reload)
    m_keepRange = shownRange();
    m_keepRangeDate = previous_date;
    if (mainwin) mainwin->refreshAnalysisViews();
    else LoadDate(previous_date);
}

void Daily::onScoringRange(gGraph *graph, qint64 startMs, qint64 endMs, QPoint globalPos)
{
    m_scoringNasal = graph && graph->name() == STR_GRAPH_Oxi_NasalFlow;   // a screener's events (doctor 2026-10-23)
    m_scoringSpo2 = graph && graph->name() == STR_GRAPH_Oxi_SPO2;
    if (m_scoringSpo2) {   // desaturations scored by hand, artefacts
        if (!m_analysisShown) return;   // the desaturations are the analysis': nothing to see without it
        QScopedPointer<QMenu> menu(ScoringMenus::forSpo2Range(endMs - startMs, this));
        QAction *title = new QAction(menu->title(), menu.data());
        title->setEnabled(false);
        menu->insertAction(menu->actions().value(0), title);
        QAction *chosen = menu->exec(globalPos);
        GraphView->ignoreMouseFor(400);   // the click that closed it must not zoom (Windows)
        if (chosen) applyScoring(chosen->data().toMap(), startMs, endMs);
        return;
    }
    if (m_repeatType) {   // the type chosen last is put at once; right-click the event (or T) to change it
        applyScoring(ScoringMenus::repeatChoice(m_repeatType), startMs, endMs);
        return;
    }
    QScopedPointer<QMenu> menu(ScoringMenus::forRange(endMs - startMs, this, !m_scoringNasal));   // no flow limitation on a cannula
    QAction *title = new QAction(menu->title(), menu.data());
    title->setEnabled(false);
    menu->insertAction(menu->actions().value(0), title);
    QAction *chosen = menu->exec(globalPos);
    GraphView->ignoreMouseFor(400);   // the click that closed it must not zoom (Windows)
    if (chosen) {
        const QVariantMap choice = chosen->data().toMap();
        setRepeatType(ScoringMenus::repeatAfterChoice(choice, m_noRepeat && m_noRepeat->isChecked()));
        applyScoring(choice, startMs, endMs);
    }
}

void Daily::onScoringContext(gGraph *graph, qint64 timeMs, QPoint globalPos)
{
    Day *day = p_profile->GetDay(previous_date);   // stretches on an oximeter-only night too
    if (!day || !graph) return;
    // a few pixels' worth of slack around the mark
    const int plotWidth = qMax(1, graph->rect().width() - graph->left - graph->right);
    const qint64 slack = qMax<qint64>(2000, qint64(8.0 * double(graph->max_x - graph->min_x) / plotWidth));
    const ManualScoring::EffectiveEvent *best = nullptr;
    QList<ManualScoring::EffectiveEvent> events;
    // the graph's own events: the CPAP's on the flow rate, a screener's on the nasal flow (both on the flags)
    const bool nasal = graph->name() == STR_GRAPH_Oxi_NasalFlow, flowRate = graph->name() == STR_GRAPH_FlowRate;
    for (Session *s : day->sessions) {
        const bool screener = ManualScoring::isScreenerSession(s);
        if ((s->type() != MT_CPAP && !screener) || !s->enabled()) continue;
        if ((nasal && !screener) || (flowRate && screener)) continue;
        events += ManualScoring::resultFor(s).events;
    }
    qint64 bestGap = slack + 1;
    const QList<ChannelID> scored = ManualScoring::scoredChannels();
    for (const ManualScoring::EffectiveEvent &e : events) {
        if (!scored.contains(e.channel)) continue;   // RERA, OH/CH: not edited by hand
        const qint64 start = e.endMs - qint64(e.durationSec * 1000);
        const qint64 gap = (timeMs >= start && timeMs <= e.endMs) ? 0 : qMin(qAbs(timeMs - e.endMs), qAbs(timeMs - start));
        if (gap < bestGap) {
            best = &e;
            bestGap = gap;
        }
    }
    QScopedPointer<QMenu> menu;
    if (graph->name() == STR_GRAPH_Oxi_SPO2) {
        // a desaturation under the pointer, as scored (the doctor's own too): deleted or undone
        best = nullptr;
        for (const analysis::Desaturation &d : m_analysisResult.oxi.desaturations) {
            if (timeMs < d.start - slack || timeMs > d.end + slack) continue;
            qint64 editId = 0;
            if (d.manual) {
                for (Session *s : day->sessions) {
                    const qint64 c = s->correctionMs();
                    for (const ManualScoring::Edit &e : ManualScoringRepository::editsForSession(ManualScoring::keyOf(s))) {
                        if (e.kind == ManualScoring::Kind::Desat && qAbs(e.startMs + c - d.start) <= 1500 && qAbs(e.endMs + c - d.end) <= 1500) editId = e.id;
                    }
                }
            }
            menu.reset(ScoringMenus::forDesat(d.end, editId, this));
            break;
        }
    }
    if (menu) {
    } else if (best) {
        m_scoringScreenerEvent = best->screener;   // whose events "all of a type" means
        QList<ManualScoring::EffectiveEvent> same;
        for (const ManualScoring::EffectiveEvent &e : events) {
            if (e.screener == best->screener) same.append(e);
        }
        menu.reset(ScoringMenus::forEvent(*best, this, ManualScoring::countOf(same, best->channel)));
    } else {
        // inside an excluded or a marked stretch? (stored in device time, the graph shows it corrected)
        for (Session *s : day->sessions) {
            const qint64 c = s->correctionMs();
            for (const ManualScoring::Edit &e : ManualScoringRepository::editsForSession(ManualScoring::keyOf(s))) {
                if (timeMs < e.startMs + c || timeMs > e.endMs + c) continue;
                if (e.kind == ManualScoring::Kind::Exclude) menu.reset(ScoringMenus::forExcluded(e.id, this));
                else if (e.kind == ManualScoring::Kind::Mark) menu.reset(ScoringMenus::forMark(e.id, this, ManualScoring::markCount(day)));
                else if (e.kind == ManualScoring::Kind::Keep) menu.reset(ScoringMenus::forKept(e.id, this));
            }
        }
    }
    if (!menu) {   // nothing to edit here: the right click zooms out, as outside scoring mode
        graph->zoomAround(1.33, timeMs);
        return;
    }
    QAction *chosen = menu->exec(globalPos);
    GraphView->ignoreMouseFor(400);   // the click that closed it must not zoom (Windows)
    if (chosen) applyScoring(chosen->data().toMap(), 0, 0);
}

QString Daily::getManualScoring(Day *day)
{
    if (!ManualScoring::hasEdits(day)) return QString();   // marks alone are listed too
    using ManualScoring::Kind;
    int added = 0, removed = 0, retyped = 0, resized = 0, notFound = 0;
    qint64 excludedMs = 0;
    QSet<QPair<qint64, qint64>> stretches;
    for (Session *s : day->sessions) {
        if ((s->type() != MT_CPAP && !ManualScoring::isScreenerSession(s)) || !s->enabled()) continue;   // the sessions that count
        excludedMs += s->manualExcludedMs();
        notFound += s->manualNotFound();
        for (const ManualScoring::Edit &e : ManualScoringRepository::editsForSession(ManualScoring::keyOf(s))) {
            switch (e.kind) {
            case Kind::Add: ++added; break;
            case Kind::Remove: ++removed; break;
            case Kind::Retype: ++retyped; break;
            case Kind::Exclude: stretches.insert({ e.startMs, e.endMs }); break;
            case Kind::Resize: ++resized; break;
            case Kind::Mark: break;   // listed with the edits; its total is on the page above
            case Kind::Keep: break;   // listed with the edits; it changes only the oximetry
            case Kind::Desat: break;         // the oximetry's too
            case Kind::RemoveDesat: break;
            }
        }
    }
    QString rows;
    for (const ScoringMenus::EditRow &r : ScoringMenus::editRows(day)) {
        rows += QStringLiteral("<tr><td colspan=4><a href='%1'>%2</a> %3</td><td align=right><a href='%4' title='%5'>&#x2715;</a></td></tr>\n")
                    .arg(scoringLink(QStringLiteral("jump"), r.editId), scoringTime(r.timeMs), r.text.toHtmlEscaped(),
                         scoringLink(QStringLiteral("undo"), r.editId), tr("Undo this change").toHtmlEscaped());
    }
    QString html = QStringLiteral("<table cellspacing=0 cellpadding=1 border=0 width='100%'>\n");
    html += QStringLiteral("<tr><td colspan=5 align=center>%1<b>%2</b> %3</td></tr>\n")
                .arg(ManualMark::barMark(), HelpTips::term(tr("Manual scoring"), QStringLiteral("manual_scoring")), ManualMark::pill());
    html += QStringLiteral("<tr><td colspan=5>%1</td></tr>\n")
                .arg(tr("added %1, removed %2, type changed %3, bounds changed %4, %5 (%6 stretches)")
                         .arg(added).arg(removed).arg(retyped).arg(resized).arg(ScoringMenus::excludedText(excludedMs)).arg(stretches.size())
                         .toHtmlEscaped());
    if (notFound > 0) {
        html += QStringLiteral("<tr><td colspan=5><font color='#c0392b'>%1</font></td></tr>\n")
                    .arg(tr("%n change(s) refer to an event that is no longer there", nullptr, notFound).toHtmlEscaped());
    }
    html += rows;
    html += QStringLiteral("<tr><td colspan=5 align=center><a href='scoring=clear'>%1</a></td></tr>\n").arg(tr("Undo all scoring of this night").toHtmlEscaped());
    html += QStringLiteral("</table>\n");
    return html;
}

QPair<qint64, qint64> Daily::scoringLimits(const ScoringResize::Target &t)
{
    Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;   // stretches on an oximeter-only night too
    QPair<qint64, qint64> out(std::numeric_limits<qint64>::min() / 2, std::numeric_limits<qint64>::max() / 2);
    if (!day || !m_scoringDrawn) return out;
    // on the graphs' clock: the device time plus its correction
    auto span = [](Session *s) { return qMakePair(s->first() + s->correctionMs(), s->last() + s->correctionMs()); };
    if (t.kind == ScoringResize::Target::Event && t.eventIndex >= 0 && t.eventIndex < m_scoringDrawn->events.size()) {
        const ManualScoring::EffectiveEvent &ev = m_scoringDrawn->events.at(t.eventIndex);
        if (Session *s = ManualScoring::sessionOfKind(day, ev.originalEndMs, ev.screener)) return span(s);
        return out;
    }
    bool any = false;
    for (Session *s : day->sessions) {   // a stretch: within the night's sessions
        if (s->type() != MT_CPAP || !s->enabled()) continue;
        const auto sp = span(s);
        out = any ? qMakePair(qMin(out.first, sp.first), qMax(out.second, sp.second)) : sp;
        any = true;
    }
    return out;
}

void Daily::onScoringResized(const ScoringResize::Target &t, qint64 startMs, qint64 endMs)
{
    Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;   // stretches on an oximeter-only night too
    if (!day || !m_scoringDrawn) return;
    if (!ScoringResize::stillTargets(*m_scoringDrawn, t)) return;   // the night was rebuilt during the drag
    if (t.kind == ScoringResize::Target::Excluded || t.kind == ScoringResize::Target::Marked) {
        ManualScoring::updateEdit(day, t.editId, startMs, endMs);
    } else if (t.kind == ScoringResize::Target::Event && t.eventIndex >= 0 && t.eventIndex < m_scoringDrawn->events.size()) {
        const ManualScoring::EffectiveEvent ev = m_scoringDrawn->events.at(t.eventIndex);
        if (ev.origin == ManualScoring::Origin::Added) {
            ManualScoring::updateEdit(day, ev.editId, startMs, endMs);
        } else if (Session *s = ManualScoring::sessionOfKind(day, ev.originalEndMs, ev.screener)) {
            ManualScoring::resizeEvent(s, ev, startMs, endMs);
        }
    } else {
        return;
    }
    scoringChanged();
}

void Daily::updateScoringLayer(Day *day)
{
    if (!m_scoringDrawn) return;
    *m_scoringDrawn = ManualScoring::Result();
    m_stepIndex = -1;   // the events are new
    // every CPAP session: the events are drawn as boxes and stepped through, scored or not;
    // an oximeter's session adds its «Артефакт» / «Не артефакт» stretches (once, if a CPAP has them too)
    QSet<QPair<qint64, qint64>> excluded, kept;
    for (Session *s : day ? day->sessions : QList<Session *>()) {
        if (!ManualScoring::isStretchSession(s)) continue;
        const ManualScoring::Result r = ManualScoring::resultFor(s);
        if (s->type() == MT_CPAP || ManualScoring::isScreenerSession(s)) {   // a screener's events on its nasal flow
            m_scoringDrawn->events += r.events;
            m_scoringDrawn->markEdits += r.markEdits;
            m_scoringDrawn->flowLimitedSpans += r.flowLimitedSpans;
        }
        for (const ManualScoring::ExcludeEdit &x : r.excludeEdits) {
            if (excluded.contains({ x.startMs, x.endMs })) continue;
            excluded.insert({ x.startMs, x.endMs });
            m_scoringDrawn->excludeEdits.append(x);
        }
        for (const auto &span : r.excludedSpans) {
            if (!m_scoringDrawn->excludedSpans.contains(span)) m_scoringDrawn->excludedSpans.append(span);
        }
        for (const auto &span : r.keptSpans) {
            if (kept.contains(span)) continue;
            kept.insert(span);
            m_scoringDrawn->keptSpans.append(span);
        }
    }
    updateScoringTypes();
}

void Daily::updateScoringTypes()
{
    if (!m_scoringType || !m_scoringDrawn) return;
    const ChannelID shown = m_scoringType->currentData().toUInt();
    QSignalBlocker block(m_scoringType);
    m_scoringType->clear();
    // the counts are the events that count, as in the menus
    const QList<ManualScoring::EffectiveEvent> &events = m_scoringDrawn->events;
    m_scoringType->addItem(tr("All events [%1]").arg(ManualScoring::countOf(events, 0)), 0u);
    for (ChannelID c : ManualScoring::scoredChannels()) {
        bool present = false;   // listed while any are left, removed ones too (to review them)
        for (const ManualScoring::EffectiveEvent &e : events) present = present || e.channel == c;
        if (present) m_scoringType->addItem(QStringLiteral("%1 [%2]").arg(ScoringMenus::typeName(c)).arg(ManualScoring::countOf(events, c)), c);
    }
    const int i = m_scoringType->findData(shown);
    m_scoringType->setCurrentIndex(i < 0 ? 0 : i);
}

void Daily::stepScoring(bool forward)
{
    gGraph *flow = GraphView->findGraph(STR_GRAPH_FlowRate);
    if (!flow || !m_scoringDrawn) return;
    const QList<ManualScoring::EffectiveEvent> &events = m_scoringDrawn->events;
    const qint64 window = qint64(m_scoringWindow->currentData().toInt()) * 60000;
    qint64 fromMs;
    int fromIndex;
    if (m_stepIndex >= 0 && m_stepIndex < events.size() && flow->min_x == m_stepMin && flow->max_x == m_stepMax) {
        fromMs = events.at(m_stepIndex).endMs;   // from the event shown by the last step
        fromIndex = m_stepIndex;
    } else if (flow->max_x - flow->min_x > 2 * window) {
        fromMs = forward ? flow->min_x : flow->max_x;   // a wide view: from its start (or end)
        fromIndex = forward ? -1 : INT_MAX;
    } else {
        fromMs = (flow->min_x + flow->max_x) / 2;
        fromIndex = forward ? INT_MAX : -1;
    }
    const int i = ManualScoring::stepEvent(events, m_scoringType->currentData().toUInt(), fromMs, fromIndex, forward);
    if (i < 0) return;
    // the whole event in the middle of the window
    const ManualScoring::EffectiveEvent &e = events.at(i);
    const qint64 middle = e.endMs - qint64(e.durationSec * 500);
    GraphView->SetXBounds(middle - window / 2, middle + window / 2);
    m_stepIndex = i;
    m_stepMin = flow->min_x;
    m_stepMax = flow->max_x;
}

void Daily::setRepeatType(ChannelID type)
{
    m_repeatType = type;
    if (!m_repeatLabel) return;
    m_repeatLabel->setText(type ? ScoringMenus::repeatText(type) : QString());
    m_repeatLabel->setVisible(type != 0);
}

Daily::NightScroll Daily::nightScroll(qint64 nightFirst, qint64 nightLast, qint64 shownFirst, qint64 shownLast)
{
    NightScroll s;
    const qint64 night = (nightLast - nightFirst) / 1000, width = (shownLast - shownFirst) / 1000;
    if (night <= 0 || width <= 0 || width >= night) return s;
    s.enabled = true;
    s.pageStep = int(width);
    s.maximum = int(night - width);
    s.value = int(qBound<qint64>(0, (shownFirst - nightFirst) / 1000, qint64(s.maximum)));
    return s;
}

QPair<qint64, qint64> Daily::scrolledRange(qint64 nightFirst, qint64 shownFirst, qint64 shownLast, int value)
{
    const qint64 start = nightFirst + qint64(value) * 1000;
    return { start, start + (shownLast - shownFirst) };
}

void Daily::updateNightScroll(qint64 from, qint64 to)
{
    if (!m_nightScroll) return;
    Day *day = p_profile ? p_profile->GetDay(previous_date) : nullptr;
    m_nightFirst = day ? day->first() : 0;
    m_nightLast = day ? day->last() : 0;
    const NightScroll s = nightScroll(m_nightFirst, m_nightLast, from, to);
    const QSignalBlocker block(m_nightScroll);   // following the graphs, not moving them
    m_nightScroll->setEnabled(s.enabled);
    m_nightScroll->setRange(0, s.maximum);
    m_nightScroll->setPageStep(qMax(1, s.pageStep));
    m_nightScroll->setSingleStep(qMax(1, s.pageStep / 10));
    m_nightScroll->setValue(s.value);
}

QString Daily::manualFlowHtml(Day *day)
{
    if (!day) return QString();
    const qint64 ms = ManualScoring::flowLimitedMs(day);
    const double hours = day->ahiHours();
    if (ms <= 0 || hours <= 0) return QString();
    const QString percent = QString::number(qRound(100.0 * ms / (hours * 3600000.0)));
    const QString minutes = QString::number(qRound(ms / 60000.0));
    return QStringLiteral("<p>%1</p>\n").arg(tr("Flow limitation (manual scoring): %1% of the night, %2 min").arg(percent, minutes).toHtmlEscaped());
}
