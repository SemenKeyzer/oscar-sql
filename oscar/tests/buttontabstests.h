/* Button tabs Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "tests/AutoTest.h"

//! \brief Tests for UiKit::buttonTabsStyleSheet(), the Modern look of the main, sidebar and Preferences tabs
class ButtonTabsTests : public QObject
{
    Q_OBJECT
private slots:
    void testFollowsLightAndDarkPalettes();
    void testTextIsReadableOnItsButton();
    void testStylesOnlyTheTabs();
};
DECLARE_TEST(ButtonTabsTests)
