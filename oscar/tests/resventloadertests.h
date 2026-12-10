/* Resvent Loader Unit Tests
 *
 * Imports synthetic Resvent iBreeze cards (THERAPY/CONFIG and THERAPY/RECORD) written to a
 * temporary folder: a usage added to a day folder after an earlier import is imported, the
 * waveforms end where the card's data ends, damaged text values and folder names are skipped,
 * and waveform files whose header does not parse are passed over in their place.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef RESVENTLOADERTESTS_H
#define RESVENTLOADERTESTS_H

#include "AutoTest.h"

class QGuiApplication;
class QTemporaryDir;

class ResventLoaderTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void testLaterUsageOfDayImported();
    void testWaveformsEndWithTheirData();
    void testPartialChunkNotPadded();
    void testNonNumericValuesSkipped();
    void testLinesWithoutValueSkipped();
    void testNonNumericFolderNamesSkipped();
    void testUnreadableWaveformHeaderPassedOver();
    void testUnknownChannelNameIgnored();
    void cleanupTestCase();

private:
    QGuiApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
};

DECLARE_TEST(ResventLoaderTests)

#endif // RESVENTLOADERTESTS_H
