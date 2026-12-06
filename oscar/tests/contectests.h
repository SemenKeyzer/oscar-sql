/* Contec Bluetooth LE protocol unit tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef CONTECTESTS_H
#define CONTECTESTS_H

#include "AutoTest.h"

class ContecTests : public QObject
{
    Q_OBJECT

  private slots:
    void initTestCase();
    void cleanupTestCase();
    void testCommands();
    void testSplitter();
    void testRecordingHeader();
    void testFormat1();
    void testFormat3();
    void testRunCoded();
    void testAesCtr();
    void testKeyExchangeFrames();
    void testEncryptedWrapper();
    void testInfoAndList();
    void testNothingStored();
    void testDownload_data();
    void testDownload();
    void testEncryptedDownload();
    void testResendsBadPacket();
    void testAnyOrder();
    void testCableSequence();
    void testUnknownStepsPassedOver();
    void testManualRecording();
    void testRealPackets();
    void testCapturedRecordings();
    void testSkipsExisting();
    void testNeverDeletes();
    void testClockOnlyIfAsked();
    void testKeepAlive();
    void testSilentDevice();

  private:
    QCoreApplication *m_app = nullptr;
};
DECLARE_TEST(ContecTests)

#endif // CONTECTESTS_H
