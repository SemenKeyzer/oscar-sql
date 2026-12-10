/* Stay-open menu Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef STAYOPENMENUTESTS_H
#define STAYOPENMENUTESTS_H

#include "tests/AutoTest.h"

class QApplication;

/*! \class StayOpenMenuTests
    \brief StayOpenMenu: ticking a row of a graph's Plots, Overlays or Dotted Lines sub-menu
    reports the row once and leaves the menu open, by a click on the tick box, a click beside
    it, or Enter; a plain item such as "Hide All Events" still closes it. The click and key
    tests first show that a plain QMenu wired the old way closes, so a pass means
    StayOpenMenu did the work. */
class StayOpenMenuTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void testClickOnBoxKeepsMenuOpen();
    void testClickBesideBoxKeepsMenuOpen();
    void testEnterKeepsMenuOpen();
    void testPlainCheckableRowKeepsMenuOpen();
    void testPlainItemStillCloses();
    void testReleaseWithoutPressDoesNothing();

private:
    //! Menus are widgets, which need a QApplication; each suite owns its own
    QApplication *m_app = nullptr;
};
DECLARE_TEST(StayOpenMenuTests)

#endif // STAYOPENMENUTESTS_H
