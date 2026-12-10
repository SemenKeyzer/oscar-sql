/* Contec RS01 Import Page
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "rs01page.h"

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QDebug>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QProcess>
#include <QPushButton>
#include <QStorageInfo>
#include <QTreeWidget>
#include <QVBoxLayout>
#include "SleepLib/loader_plugins/rs01_clocksetter.h"
#include "SleepLib/loader_plugins/rs01_import.h"
#include "SleepLib/loader_plugins/rs01_reader.h"
#include "SleepLib/viatomble/viatomble_usb.h"

namespace {

const QString kVolumeName = QStringLiteral("SLEEP METER");
constexpr int kPathRole = Qt::UserRole + 1;

// The recording's length from its header and the segment sizes, without reading the samples.
int recordingSeconds(const QString &folder, QDateTime *start)
{
    QFile hd(rs01HeaderFile(folder));
    if (!hd.open(QIODevice::ReadOnly)) return -1;
    const RS01Header h = rs01ParseHeader(hd.readAll());
    if (!h.valid) return -1;
    if (start) *start = h.start;
    qint64 records = 0;
    for (const QFileInfo &seg : QDir(folder).entryInfoList({ QStringLiteral("*.seg") }, QDir::Files))
        records += qMax<qint64>(0, (seg.size() - h.segHeaderBytes) / h.recordBytes());
    return int(records * h.recordSeconds);
}

} // namespace

RS01Page::RS01Page(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);
    m_warning = new QLabel(this);
    m_warning->setObjectName(QStringLiteral("rs01Warning"));
    m_warning->setWordWrap(true);
    m_warning->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_warning->setStyleSheet(QStringLiteral("QLabel { background: #FFF3CD; color: #000000; border: 1px solid #E0B252; padding: 6px; }"));
    m_warning->hide();
    layout->addWidget(m_warning);
    m_list = new QTreeWidget(this);
    m_list->setObjectName(QStringLiteral("rs01Recordings"));
    m_list->setColumnCount(2);
    m_list->setHeaderLabels({ tr("Recording"), tr("Status") });
    m_list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_list->setRootIsDecorated(false);
    m_list->setMinimumHeight(220);
    layout->addWidget(m_list, 1);
    auto *buttons = new QHBoxLayout;
    m_folderButton = new QPushButton(tr("Choose folder…"), this);
    m_folderButton->setObjectName(QStringLiteral("rs01Folder"));
    m_folderButton->setToolTip(tr("A folder with the device's recordings (MMDDhhmm folders), or the device itself"));
    buttons->addWidget(m_folderButton);
    m_clockButton = new QPushButton(tr("Set the RS01's clock"), this);
    m_clockButton->setObjectName(QStringLiteral("rs01Clock"));
    m_clockButton->setToolTip(tr("Sets the RS01's clock to this computer's time, over its USB cable. "
                                 "Recordings already made keep the time they were made at."));
    m_clockButton->setVisible(RS01ClockSetter::available());
    buttons->addWidget(m_clockButton);
    m_permissionButton = new QPushButton(tr("Allow OSCAR to use the RS01"), this);
    m_permissionButton->setObjectName(QStringLiteral("rs01Permission"));
    m_permissionButton->hide();
    buttons->addWidget(m_permissionButton);
    m_clock = new QLabel(this);
    m_clock->setObjectName(QStringLiteral("rs01ClockLine"));
    m_clock->setWordWrap(true);
    buttons->addWidget(m_clock, 1);
    layout->addLayout(buttons);
    connect(m_folderButton, &QPushButton::clicked, this, &RS01Page::chooseFolder);
    connect(m_clockButton, &QPushButton::clicked, this, &RS01Page::setDeviceClock);
    connect(m_permissionButton, &QPushButton::clicked, this, &RS01Page::installPermission);
    m_clockSetter = new RS01ClockSetter(this);
    connect(m_clockSetter, &RS01ClockSetter::finished, this,
            [this](bool ok, const QDateTime &when, RS01ClockSetter::Error error) {
        m_clock->setText(clockText(ok, when, RS01ClockSetter::errorText(error)));
        m_clockButton->setEnabled(true);
        // Linux: the logged-in user may not open the device until a udev rule says so.
        m_permissionButton->setVisible(error == RS01ClockSetter::Error::NoPermission
                                       && ViatomBle::Usb::canInstallPermission());
        m_permissionButton->setEnabled(true);
        if (error == RS01ClockSetter::Error::NoPermission && !ViatomBle::Usb::canInstallPermission()) {
            m_clock->setToolTip(ViatomBle::Usb::permissionHint());
        }
    });
    connect(m_list, &QTreeWidget::itemChanged, this, [this]() { emit selectionChanged(); });

    // The device can be plugged in while the page is showing.
    m_searchTimer.setInterval(2000);
    connect(&m_searchTimer, &QTimer::timeout, this, [this]() {
        if (showDevice()) m_searchTimer.stop();
    });
}

QString RS01Page::writableWarning(const QString &mountPoint, const QString &device)
{
    return tr("The device is mounted with write access. macOS may then write its own files to it, and the "
              "device damages its recordings after that. Unplugging is not enough: unmount it and mount it "
              "read-only in Terminal, then press Choose folder…:")
         + QStringLiteral("\n  diskutil unmount \"%1\"\n  diskutil mount readOnly %2").arg(mountPoint, device)
         + QStringLiteral("\n") + tr("OSCAR itself never writes to the device.");
}

QString RS01Page::clockText(bool ok, const QDateTime &when, const QString &error)
{
    return ok ? tr("The RS01's clock was set to %1.").arg(QLocale().toString(when, QLocale::ShortFormat)
                                                          + when.toString(QStringLiteral(":ss")))
              : tr("The clock was not set: %1.").arg(error);
}

void RS01Page::setDeviceClock()
{
    if (m_clockSetter->isBusy()) return;
    m_clockButton->setEnabled(false);
    m_clock->setToolTip(QString());
    m_clock->setText(tr("Setting the clock…"));
    m_clockSetter->start();
}

void RS01Page::installPermission()
{
    const QStringList cmd = ViatomBle::Usb::installPermissionCommand();
    auto *process = new QProcess(this);
    m_permissionButton->setEnabled(false);
    m_clock->setText(tr("Waiting for your password..."));
    qDebug().noquote() << "RS01: installing the udev rule with" << cmd.first();
    connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) {
        const QString err = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
        process->deleteLater();
        qDebug().noquote() << "RS01: udev rule install finished, exit" << code << err;
        if (status == QProcess::NormalExit && code == 0) {
            m_permissionButton->hide();
            // once udev has applied the rule
            QTimer::singleShot(500, this, &RS01Page::setDeviceClock);
            return;
        }
        m_permissionButton->setEnabled(true);
        m_clock->setText(code == 126 ? tr("Not changed: the password prompt was cancelled.")
                                     : tr("The permission could not be set up (%1).")
                                           .arg(err.isEmpty() ? tr("exit code %1").arg(code) : err));
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
            m_permissionButton->setEnabled(true);
            m_clock->setText(ViatomBle::Usb::permissionHint());
        }
    });
    process->start(cmd.first(), cmd.mid(1));
}

QString RS01Page::findDevice()
{
    QString byContent;
    for (const QStorageInfo &v : QStorageInfo::mountedVolumes()) {
        if (!v.isValid() || !v.isReady() || v.isRoot()) continue;
        if (v.name().compare(kVolumeName, Qt::CaseInsensitive) == 0) return v.rootPath();
        // Without the name (a card formatted elsewhere): its recordings on a FAT volume.
        const QByteArray fs = v.fileSystemType().toLower();
        if (byContent.isEmpty() && (fs.contains("fat") || fs.contains("msdos"))
                && !rs01FindRecordings(v.rootPath()).isEmpty()) {
            byContent = v.rootPath();
        }
    }
    return byContent;
}

bool RS01Page::showDevice()
{
    const QString root = findDevice();
    if (root.isEmpty()) return false;
    qDebug().noquote() << "RS01: device disk at" << root;
#ifdef Q_OS_MACOS
    const QStorageInfo v(root);
    if (!v.isReadOnly()) {
        m_warning->setText(writableWarning(v.rootPath(), QString::fromLocal8Bit(v.device())));
        m_warning->show();
    }
#endif
    listRecordings(root);
    return true;
}

void RS01Page::start()
{
    m_imported = 0;
    m_failed = 0;
    m_list->clear();
    m_warning->hide();
    m_clock->clear();
    m_permissionButton->hide();
    m_searchTimer.stop();
    if (!showDevice()) {
        m_status->setText(tr("Plug the RS01 in (switched on before the cable): OSCAR lists its recordings when its "
                             "disk appears. Or choose a folder with a copy of its recordings."));
        m_searchTimer.start();
        emit selectionChanged();
    }
}

void RS01Page::hideEvent(QHideEvent *event)
{
    m_searchTimer.stop();
    QWidget::hideEvent(event);
}

void RS01Page::chooseFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("RS01 recordings"), QString(), QFileDialog::ShowDirsOnly);
    if (dir.isEmpty()) return;
    m_searchTimer.stop();
    // the folder of one recording or the folder that holds them, wherever the copy came from
    listRecordings(dir);
}

void RS01Page::listRecordings(const QString &root)
{
    m_list->clear();
    RS01Importer importer;
    const QLocale locale;
    for (const QString &folder : rs01FindRecordings(root)) {
        QDateTime start;
        const int seconds = recordingSeconds(folder, &start);
        auto *item = new QTreeWidgetItem(m_list);
        item->setData(0, kPathRole, folder);
        if (seconds < 0) {
            item->setText(0, QFileInfo(folder).fileName());   // the folder: it has no readable header
            item->setText(1, tr("the header can't be read"));
            item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
            continue;
        }
        item->setText(0, tr("%1, %2").arg(locale.toString(start, QLocale::ShortFormat),
                                          QTime(0, 0).addSecs(seconds).toString(QStringLiteral("H:mm:ss"))));
        const bool there = importer.alreadyImported(folder);
        item->setCheckState(0, there ? Qt::Unchecked : Qt::Checked);
        if (there) item->setText(1, tr("already in OSCAR"));
    }
    const int n = m_list->topLevelItemCount();
    qDebug().noquote() << "RS01:" << n << "recording(s) in" << root;
    m_status->setText(n ? tr("%n recording(s) in %1. Tick the ones to import.", nullptr, n).arg(QDir::toNativeSeparators(root))
                        : tr("No RS01 recordings in %1.").arg(QDir::toNativeSeparators(root)));
    emit selectionChanged();
}

bool RS01Page::canImport() const
{
    if (m_busy) return false;
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        if (m_list->topLevelItem(i)->checkState(0) == Qt::Checked) return true;
    }
    return false;
}

void RS01Page::importChosen()
{
    if (!canImport()) return;
    RS01Importer importer;
    m_busy = true;
    m_folderButton->setEnabled(false);
    emit busyChanged(true);   // nothing leaves the page while it imports
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_list->topLevelItem(i);
        if (item->checkState(0) != Qt::Checked) continue;
        item->setText(1, tr("importing…"));
        m_list->scrollToItem(item);
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);   // show it: a night takes a few seconds
        QString error;
        const QString folder = item->data(0, kPathRole).toString();
        switch (importer.import(folder, &error)) {
        case RS01Importer::Result::Imported:
            ++m_imported;
            item->setText(1, tr("imported"));
            qDebug().noquote() << "RS01: imported" << folder;
            break;
        case RS01Importer::Result::AlreadyThere:
            item->setText(1, tr("already in OSCAR"));
            break;
        case RS01Importer::Result::Failed:
            ++m_failed;
            item->setText(1, error);
            qWarning().noquote() << "RS01: import of" << folder << "failed:" << error;
            break;
        }
        item->setCheckState(0, Qt::Unchecked);
    }
    QApplication::restoreOverrideCursor();
    m_folderButton->setEnabled(true);
    m_busy = false;
    m_status->setText(m_failed ? tr("Imported %1, failed %2: see the list.").arg(m_imported).arg(m_failed)
                               : tr("Imported %1.").arg(m_imported));
    emit busyChanged(false);
    emit selectionChanged();
}
