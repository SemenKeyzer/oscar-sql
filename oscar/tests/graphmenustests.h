#pragma once
#include "tests/AutoTest.h"

class QApplication;

class GraphMenusTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void testTickKeepsMenuOpen();
    void testTickBesideItsTextKeepsMenuOpen();
    void testPlainItemClosesMenu();
    void testReleaseWithoutPressDoesNothing();
    void cleanupTestCase();
private:
    QApplication *m_app = nullptr;
};
DECLARE_TEST(GraphMenusTests)
