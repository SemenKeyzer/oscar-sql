#pragma once
#include "tests/AutoTest.h"

class PrismaBackupTests : public QObject
{
    Q_OBJECT

private slots:
    void testBackupRefreshesAGrowingTherapyFile();
    void testBackupKeepsTheOldTherapyFileWhenSessionsWouldBeLost();
    void testBackupKeepsReadableCopyWhenIncomingArchiveIsInvalid();
};

DECLARE_TEST(PrismaBackupTests)
