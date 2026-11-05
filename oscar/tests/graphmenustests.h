/* Graph Menus and Lists Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef GRAPHMENUSTESTS_H
#define GRAPHMENUSTESTS_H

#include "tests/AutoTest.h"

//! \brief Tests for the graphs' menus and lists (doctor 2026-11-05).
class GraphMenusTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();
    void testTickKeepsMenuOpen();
    void testTickBesideItsTextKeepsMenuOpen();
    void testPlainItemClosesMenu();
    void testReleaseWithoutPressDoesNothing();
    void testReopenedListKeepsItsPlace();
    void testAnalysisChannelsLast();
    void testFoundByListName();
    void testComputedGraphsLast();
    void testGlasgowGraphs();
    void testStatisticsBanner();

private:
    class QApplication *m_app = nullptr;
    class Preferences *m_savedPref = nullptr;
    class AppWideSetting *m_savedSetting = nullptr;
    QString m_prefPath;
};
DECLARE_TEST(GraphMenusTests)

#endif // GRAPHMENUSTESTS_H
