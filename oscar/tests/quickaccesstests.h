/* Quick Access Panel Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef QUICKACCESSTESTS_H
#define QUICKACCESSTESTS_H

#include "tests/AutoTest.h"

//! \brief Tests for the quick access panel on the tab row.
class QuickAccessTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();
    void testChosenShown();
    void testUnknownCommandsIgnored();
    void testTickInSettingsMenu();
    void testButtonRunsAction();
    void testButtonFollowsAction();
    void testMenuCommand();
    void testDefaults();

private:
    class QApplication *m_app = nullptr;
};
DECLARE_TEST(QuickAccessTests)

#endif // QUICKACCESSTESTS_H
