/* Preferences Search Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PREFERENCESSEARCHTESTS_H
#define PREFERENCESSEARCHTESTS_H

#include "tests/AutoTest.h"

class QApplication;

/*! \class PreferencesSearchTests
    \brief PreferencesSearch and PreferencesSearchBox on tab widgets built for the test: what
    a search finds, how a setting is shown and highlighted, and what Enter and Escape do in a
    dialog whose OK button is the default. None of it opens the real Preferences dialog. */
class PreferencesSearchTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void testNormalized();
    void testFind();
    void testReveal();
    void testRevealRowWithSameNameElsewhere();

    void testHighlightUsesThemeColour();
    void testHighlightEndsWithOwnStyle();
    void testRevealTwiceEndsWithOwnStyle();
    void testHighlightOnRuleStyleSheet();
    void testHighlightStaysOffChildren();

    void testEnterOnEmptyFieldLeftToDialog();
    void testEnterWithTextGoesToSetting();
    void testEnterInResultsGoesToSetting();
    void testEnterOnLabelOrGroupGoesToItsField();
    void testEscapeClearsThenLeftToDialog();
    void testResultsTakeOnlyTheirRows();
    void testResultRowsAreCompact();
    void testHighlightLastsFiveSeconds();
    void testRevealChangesNoSettingOnRealForm();
    void testHighlightKeepsTickBoxLook();

private:
    //! The tests use widgets, which need a QApplication; each suite owns its own
    QApplication *m_app = nullptr;
};
DECLARE_TEST(PreferencesSearchTests)

#endif // PREFERENCESSEARCHTESTS_H
