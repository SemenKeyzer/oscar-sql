/* Respiratory Events Unit Tests
 *
 * Tests that re-saving a session replaces its respiratory_events rows rather than
 * appending another copy, and that the load-time repair rebuilds rows written before
 * that was fixed (#335).  Also tests that a row's start and end are those of the event,
 * whose flag marks its end, and the repair of rows written with the two the wrong way
 * round (#461), that event_type marks the channels counted toward AHI (#464), and that an
 * SpO2 drop's depth is stored (#470).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef RESPIRATORYEVENTSTESTS_H
#define RESPIRATORYEVENTSTESTS_H

#include "AutoTest.h"

class Machine;
class Session;
class QCoreApplication;
class QTemporaryDir;

class RespiratoryEventsTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    //! \brief A row runs from flag time minus duration to the flag time (#461)
    void testRowTimesAreThoseOfTheEvent();
    //! \brief event_type is 1 exactly for the channels OSCAR counts toward AHI (#464)
    void testEventTypeFollowsAhiChannels();
    void testResaveReplacesRows();
    void testRepairRebuildsDuplicatedRows();
    //! \brief Rows written before #461 are rebuilt from the stored event lists
    void testRepairRebuildsRowTimes();
    //! \brief The repair can run again without changing anything
    void testRepairRowTimesTwice();
    //! \brief The depth of an SpO2 drop is stored with its row, also by the rebuild (#470)
    void testSpO2DropDepthIsStored();
    void cleanupTestCase();

private:
    //! \brief Number of respiratory_events rows for the session's database row
    int rowCount(const Session *sess) const;
    //! \brief The session's rows as "channel start end duration type", in time order
    QStringList rows(const Session *sess) const;
    //! \brief What rows() must return for the session built in initTestCase()
    QStringList expectedRows() const;

    QCoreApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
    Machine *m_machine = nullptr;
    Session *m_session = nullptr;
};

DECLARE_TEST(RespiratoryEventsTests)

#endif // RESPIRATORYEVENTSTESTS_H
