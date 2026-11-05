/* Scoring Menus Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "scoringmenustests.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QSignalSpy>
#include <QTreeWidgetItem>

#include "SleepLib/schema.h"
#include "scoringmenus.h"

using ManualScoring::EffectiveEvent;
using ManualScoring::Origin;

namespace {

//! The texts of the menu's actions (submenus by their titles), separators skipped.
QStringList texts(QMenu *menu)
{
    QStringList out;
    for (QAction *a : menu->actions()) {
        if (!a->isSeparator()) out << a->text().section(QLatin1Char('\t'), 0, 0);   // without the key column
    }
    return out;
}

QAction *find(QMenu *menu, const QString &text)
{
    for (QAction *a : menu->actions()) {
        if (a->text().section(QLatin1Char('\t'), 0, 0) == text) return a;
        if (a->menu()) {
            if (QAction *in = find(a->menu(), text)) return in;
        }
    }
    return nullptr;
}

EffectiveEvent scoredEvent(Origin origin, ChannelID channel, ChannelID original, qint64 editId)
{
    return { channel, original, 300000, 11, origin, editId, false, 300000, 11, 0 };
}

} // namespace

void ScoringMenusTests::initTestCase()
{
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char appName[] = "test";
        static char *argv[] = { appName, nullptr };
        m_app = new QApplication(argc, argv);
    }
    if (CPAP_Obstructive == 0) schema::init();
}

void ScoringMenusTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void ScoringMenusTests::testRangeMenu()
{
    QScopedPointer<QMenu> m(ScoringMenus::forRange(15000, nullptr));
    QCOMPARE(m->title(), QStringLiteral("Selected: 15 s"));
    QCOMPARE(texts(m.data()), QStringList({ QStringLiteral("Obstructive apnea"), QStringLiteral("Central apnea"),
                                            QStringLiteral("Mixed apnea"), QStringLiteral("Apnea"), QStringLiteral("Hypopnea"),
                                            QStringLiteral("Obstructive hypopnea"), QStringLiteral("Central hypopnea"),
                                            QStringLiteral("Flow limitation"), QStringLiteral("Artifact"),
                                            QStringLiteral("Not an artifact") }));
    const QVariantMap oa = find(m.data(), QStringLiteral("Obstructive apnea"))->data().toMap();
    QCOMPARE(oa.value(QStringLiteral("action")).toString(), QStringLiteral("add"));
    QCOMPARE(oa.value(QStringLiteral("channel")).toUInt(), CPAP_Obstructive);
    const QVariantMap ex = find(m.data(), QStringLiteral("Artifact"))->data().toMap();
    QCOMPARE(ex.value(QStringLiteral("action")).toString(), QStringLiteral("exclude"));
    // «Не артефакт» cancels the oximetry analysis' own artefact calls in the stretch
    QCOMPARE(find(m.data(), QStringLiteral("Not an artifact"))->data().toMap().value(QStringLiteral("action")).toString(),
             QStringLiteral("keep"));
    QCOMPARE(ScoringMenus::actionForKey(m.data(), QStringLiteral("k")), find(m.data(), QStringLiteral("Not an artifact")));
    QCOMPARE(ScoringMenus::actionForKey(m.data(), QStringLiteral("л")), find(m.data(), QStringLiteral("Not an artifact")));   // Russian layout
}

void ScoringMenusTests::testShortEventWarning()
{
    QScopedPointer<QMenu> shortMenu(ScoringMenus::forRange(9900, nullptr));
    QVERIFY(find(shortMenu.data(), QStringLiteral("Obstructive hypopnea — shorter than 10 s")));
    QVERIFY(find(shortMenu.data(), QStringLiteral("Artifact")));   // no warning for excluding
    QScopedPointer<QMenu> tenSeconds(ScoringMenus::forRange(10000, nullptr));
    QVERIFY(find(tenSeconds.data(), QStringLiteral("Obstructive hypopnea")));
}

void ScoringMenusTests::testEventMenu()
{
    QScopedPointer<QMenu> m(ScoringMenus::forEvent(scoredEvent(Origin::Device, CPAP_ClearAirway, CPAP_ClearAirway, 0), nullptr));
    QCOMPARE(texts(m.data()), QStringList({ QStringLiteral("Delete episode (do not count)"), QStringLiteral("Change type") }));
    const QVariantMap remove = find(m.data(), QStringLiteral("Delete episode (do not count)"))->data().toMap();
    QCOMPARE(remove.value(QStringLiteral("action")).toString(), QStringLiteral("remove"));
    QCOMPARE(remove.value(QStringLiteral("channel")).toUInt(), CPAP_ClearAirway);
    QCOMPARE(remove.value(QStringLiteral("timeMs")).toLongLong(), qint64(300000));
    QMenu *types = find(m.data(), QStringLiteral("Change type"))->menu();
    QCOMPARE(texts(types), QStringList({ QStringLiteral("Obstructive apnea"), QStringLiteral("Mixed apnea"), QStringLiteral("Apnea"),
                                         QStringLiteral("Hypopnea"),
                                         QStringLiteral("Obstructive hypopnea"), QStringLiteral("Central hypopnea") }));
    const QVariantMap retype = types->actions().first()->data().toMap();
    QCOMPARE(retype.value(QStringLiteral("action")).toString(), QStringLiteral("retype"));
    QCOMPARE(retype.value(QStringLiteral("channel")).toUInt(), CPAP_ClearAirway);
    QCOMPARE(retype.value(QStringLiteral("newChannel")).toUInt(), CPAP_Obstructive);
}

void ScoringMenusTests::testUndoOnlyForEdited()
{
    for (Origin o : { Origin::Added, Origin::Removed, Origin::Retyped }) {
        QScopedPointer<QMenu> m(ScoringMenus::forEvent(scoredEvent(o, CPAP_Obstructive, CPAP_ClearAirway, 42), nullptr));
        // an event added by hand is deleted; a device event changed by hand gets its own back (doctor 2026-10-23)
        QAction *undo = find(m.data(), o == Origin::Added ? QStringLiteral("Delete episode") : QStringLiteral("Undo this change"));
        QVERIFY(undo);
        QCOMPARE(undo->data().toMap().value(QStringLiteral("action")).toString(), QStringLiteral("undo"));
        QCOMPARE(undo->data().toMap().value(QStringLiteral("editId")).toLongLong(), qint64(42));
    }
    QScopedPointer<QMenu> device(ScoringMenus::forEvent(scoredEvent(Origin::Device, CPAP_Obstructive, CPAP_Obstructive, 0), nullptr));
    QVERIFY(!find(device.data(), QStringLiteral("Undo this change")));
    // a retyped event is changed again from its device type
    QScopedPointer<QMenu> retyped(ScoringMenus::forEvent(scoredEvent(Origin::Retyped, CPAP_Obstructive, CPAP_ClearAirway, 42), nullptr));
    QCOMPARE(find(retyped.data(), QStringLiteral("Delete episode (do not count)"))->data().toMap().value(QStringLiteral("channel")).toUInt(),
             CPAP_ClearAirway);
}

void ScoringMenusTests::testExcludedMenu()
{
    QScopedPointer<QMenu> m(ScoringMenus::forExcluded(7, nullptr));
    QCOMPARE(texts(m.data()), QStringList({ QStringLiteral("Cancel exclusion") }));
    QCOMPARE(m->actions().first()->data().toMap().value(QStringLiteral("editId")).toLongLong(), qint64(7));
    QCOMPARE(m->actions().first()->data().toMap().value(QStringLiteral("action")).toString(), QStringLiteral("undo"));
}

void ScoringMenusTests::testTreeNode()
{
    const QList<ScoringMenus::EditRow> rows = { { 7, 1000000, QStringLiteral("removed: Obstructive apnea") },
                                                { 9, 2000000, QStringLiteral("excluded 1 min") } };
    QScopedPointer<QTreeWidgetItem> node(ScoringMenus::treeNode(rows));
    QCOMPARE(node->text(0), QStringLiteral("Edits (2)"));
    QCOMPARE(node->type(), ScoringMenus::kTreeNodeType);
    QCOMPARE(node->childCount(), 2);
    QVERIFY(node->child(1)->text(0).endsWith(QStringLiteral("excluded 1 min")));
    QCOMPARE(node->child(1)->data(0, Qt::UserRole).toLongLong(), qint64(2000000));
    QCOMPARE(node->child(1)->data(0, ScoringMenus::kEditIdRole).toLongLong(), qint64(9));
    QVERIFY(!ScoringMenus::treeNode({}));   // nothing to list: no node
}

// one letter picks an item, on the Latin and on the Russian layout (the same key)
void ScoringMenusTests::testLetterKeys()
{
    QScopedPointer<QMenu> range(ScoringMenus::forRange(15000, nullptr));
    QCOMPARE(find(range.data(), QStringLiteral("Obstructive hypopnea"))->text(), QStringLiteral("Obstructive hypopnea\tH"));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("h")), find(range.data(), QStringLiteral("Obstructive hypopnea")));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("р")), find(range.data(), QStringLiteral("Obstructive hypopnea")));   // Russian layout
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("y")), find(range.data(), QStringLiteral("Central hypopnea")));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("н")), find(range.data(), QStringLiteral("Central hypopnea")));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("m")), find(range.data(), QStringLiteral("Mixed apnea")));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("ь")), find(range.data(), QStringLiteral("Mixed apnea")));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("O")), find(range.data(), QStringLiteral("Obstructive apnea")));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("x")), find(range.data(), QStringLiteral("Artifact")));
    // plain hypopnea (often all the graph tells): G, on the Russian layout П
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("g")), find(range.data(), QStringLiteral("Hypopnea")));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("п")), find(range.data(), QStringLiteral("Hypopnea")));
    QVERIFY(!ScoringMenus::actionForKey(range.data(), QStringLiteral("z")));

    QScopedPointer<QMenu> ev(ScoringMenus::forEvent(scoredEvent(Origin::Retyped, CPAP_Obstructive, CPAP_ClearAirway, 42), nullptr));
    QCOMPARE(ScoringMenus::actionForKey(ev.data(), QStringLiteral("r")), find(ev.data(), QStringLiteral("Delete episode (do not count)")));
    QAction *type = ScoringMenus::actionForKey(ev.data(), QStringLiteral("е"));   // T on the Russian layout
    QVERIFY(type && type->menu());
    QCOMPARE(ScoringMenus::actionForKey(type->menu(), QStringLiteral("c")), find(type->menu(), QStringLiteral("Central apnea")));
    QCOMPARE(ScoringMenus::actionForKey(ev.data(), QStringLiteral("u")), find(ev.data(), QStringLiteral("Undo this change")));

    // pressed in the open menu, the letter chooses the item
    QScopedPointer<QMenu> open(ScoringMenus::forRange(15000, nullptr));
    QSignalSpy chosen(open.data(), &QMenu::triggered);
    open->popup(QPoint(10, 10));
    QKeyEvent press(QEvent::KeyPress, Qt::Key_H, Qt::NoModifier, QStringLiteral("h"));
    QCoreApplication::sendEvent(open.data(), &press);
    QCOMPARE(chosen.count(), 1);
    QCOMPARE(chosen.first().first().value<QAction *>(), find(open.data(), QStringLiteral("Obstructive hypopnea")));

    // with a modifier it is a shortcut, not a letter: Cmd+C does not pick "Central apnea"
    QScopedPointer<QMenu> again(ScoringMenus::forRange(15000, nullptr));
    QSignalSpy none(again.data(), &QMenu::triggered);
    again->popup(QPoint(10, 10));
    QKeyEvent copy(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier, QStringLiteral("c"));
    QCoreApplication::sendEvent(again.data(), &copy);
    QCOMPARE(none.count(), 0);
}

void ScoringMenusTests::testBulkItems()
{
    QScopedPointer<QMenu> m(ScoringMenus::forEvent(scoredEvent(Origin::Device, CPAP_Obstructive, CPAP_Obstructive, 0), nullptr, 77));
    QAction *all = find(m.data(), QStringLiteral("Change type of all episodes: Obstructive apnea (77)"));
    QVERIFY(all && all->menu());
    const QVariantMap toH = find(all->menu(), QStringLiteral("Obstructive hypopnea"))->data().toMap();
    QCOMPARE(toH.value(QStringLiteral("action")).toString(), QStringLiteral("retypeAll"));
    QCOMPARE(toH.value(QStringLiteral("channel")).toUInt(), CPAP_Obstructive);
    QCOMPARE(toH.value(QStringLiteral("newChannel")).toUInt(), CPAP_ObstructiveHypopnea);
    const QVariantMap removeAll = find(m.data(), QStringLiteral("Delete all episodes: Obstructive apnea (77)"))->data().toMap();
    QCOMPARE(removeAll.value(QStringLiteral("action")).toString(), QStringLiteral("removeAll"));
    // a single event of its type: nothing to do in bulk
    QScopedPointer<QMenu> one(ScoringMenus::forEvent(scoredEvent(Origin::Device, CPAP_Obstructive, CPAP_Obstructive, 0), nullptr, 1));
    QVERIFY(!find(one.data(), QStringLiteral("Delete all episodes: Obstructive apnea (1)")));
}

// Excluded time reads in seconds under two minutes: 17 s is not "0 min".
void ScoringMenusTests::testExcludedText()
{
    QCOMPARE(ScoringMenus::excludedText(17000), QStringLiteral("excluded 17 s"));
    QCOMPARE(ScoringMenus::excludedText(119000), QStringLiteral("excluded 119 s"));
    QCOMPARE(ScoringMenus::excludedText(14 * 60000 + 20000), QStringLiteral("excluded 14 min"));
}

// an event given new bounds is still named by its own end when removed or retyped
void ScoringMenusTests::testResizedEventNamedByOwnEnd()
{
    EffectiveEvent e = scoredEvent(Origin::Device, CPAP_Obstructive, CPAP_Obstructive, 0);
    e.endMs = 306000;   // dragged 6 s later
    e.durationSec = 17;
    e.resizeEditId = 5;
    QScopedPointer<QMenu> m(ScoringMenus::forEvent(e, nullptr));
    QCOMPARE(find(m.data(), QStringLiteral("Delete episode (do not count)"))->data().toMap().value(QStringLiteral("timeMs")).toLongLong(),
             qint64(300000));
    QAction *toH = find(m.data(), ScoringMenus::typeName(CPAP_ObstructiveHypopnea));
    QVERIFY(toH);
    QCOMPARE(toH->data().toMap().value(QStringLiteral("timeMs")).toLongLong(), qint64(300000));
}

// The click that closes a scoring menu must not reach the graph (on Windows Qt replays it: the
// graph zoomed in); a left click beside the menu only closes it.
void ScoringMenusTests::testMenusDoNotReplayClick()
{
    QScopedPointer<QMenu> range(ScoringMenus::forRange(20000, nullptr));
    QScopedPointer<QMenu> event(ScoringMenus::forEvent(scoredEvent(Origin::Device, CPAP_Obstructive, CPAP_Obstructive, 0), nullptr));
    QScopedPointer<QMenu> stretch(ScoringMenus::forExcluded(3, nullptr));
    for (QMenu *m : { range.data(), event.data(), stretch.data() }) QVERIFY(m->testAttribute(Qt::WA_NoMouseReplay));
}

// Mixed apneas count in the AHI and, as AASM has it, on the obstructive side.
void ScoringMenusTests::testMixedApneaCounts()
{
    QVERIFY(CPAP_MixedApnea != 0);
    QVERIFY(ahiChannelGroup(AllAhiChannels)->contains(CPAP_MixedApnea));
    QVERIFY(ahiChannelGroup(AllOahiChannels)->contains(CPAP_MixedApnea));
    QVERIFY(!ahiChannelGroup(AllCahiChannels)->contains(CPAP_MixedApnea));
    QCOMPARE(schema::channel[CPAP_MixedApnea].label(), QStringLiteral("MA"));
    QVERIFY(ManualScoring::scoredChannels().contains(CPAP_MixedApnea));
    QVERIFY(ManualScoring::scoredChannels().contains(CPAP_Hypopnea));    // a device's H stays editable ...
    QVERIFY(ManualScoring::menuChannels().contains(CPAP_Hypopnea));      // ... and the menus offer it next to OH and CH (doctor 2026-10-16)
}

// After a type is chosen for a selection, the next selections take that type at once.
void ScoringMenusTests::testRepeatType()
{
    QScopedPointer<QMenu> m(ScoringMenus::forRange(15000, nullptr));
    const QVariantMap oh = find(m.data(), QStringLiteral("Obstructive hypopnea"))->data().toMap();
    QCOMPARE(ScoringMenus::repeatableType(oh), CPAP_ObstructiveHypopnea);
    QCOMPARE(ScoringMenus::repeatableType(find(m.data(), QStringLiteral("Artifact"))->data().toMap()), ChannelID(0));   // not repeated
    const QVariantMap again = ScoringMenus::repeatChoice(CPAP_ObstructiveHypopnea);
    QCOMPARE(again, oh);   // the same as choosing it in the menu
    QCOMPARE(ScoringMenus::repeatText(CPAP_ObstructiveHypopnea), QStringLiteral("Repeat: Obstructive hypopnea"));
}

// Flow limitation is marked from the selection menu, after the event types and before Artifact.
void ScoringMenusTests::testFlowLimitationItem()
{
    QScopedPointer<QMenu> m(ScoringMenus::forRange(90000, nullptr));
    QAction *fl = find(m.data(), QStringLiteral("Flow limitation"));
    QVERIFY(fl);
    QCOMPARE(fl->text(), QStringLiteral("Flow limitation\tF"));
    QCOMPARE(fl->data().toMap().value(QStringLiteral("action")).toString(), QStringLiteral("mark"));
    QCOMPARE(fl->data().toMap().value(QStringLiteral("channel")).toUInt(), CPAP_ManualFlowLimit);
    QCOMPARE(ScoringMenus::actionForKey(m.data(), QStringLiteral("f")), fl);
    QCOMPARE(ScoringMenus::actionForKey(m.data(), QStringLiteral("а")), fl);   // F on the Russian layout
    QScopedPointer<QMenu> shortSel(ScoringMenus::forRange(5000, nullptr));
    QVERIFY(find(shortSel.data(), QStringLiteral("Flow limitation")));   // no short-event warning for a stretch
}

// Chosen once, flow limitation is repeated for the next selections like an event type.
void ScoringMenusTests::testRepeatMark()
{
    QScopedPointer<QMenu> m(ScoringMenus::forRange(90000, nullptr));
    const QVariantMap fl = find(m.data(), QStringLiteral("Flow limitation"))->data().toMap();
    QCOMPARE(ScoringMenus::repeatableType(fl), CPAP_ManualFlowLimit);
    QCOMPARE(ScoringMenus::repeatChoice(CPAP_ManualFlowLimit), fl);
}

void ScoringMenusTests::testMarkMenu()
{
    QScopedPointer<QMenu> m(ScoringMenus::forMark(42, nullptr, 3));
    QAction *one = find(m.data(), QStringLiteral("Delete episode"));
    QVERIFY(one);
    QCOMPARE(one->text(), QStringLiteral("Delete episode\tU"));
    QCOMPARE(one->data().toMap().value(QStringLiteral("action")).toString(), QStringLiteral("undo"));
    QCOMPARE(one->data().toMap().value(QStringLiteral("editId")).toLongLong(), qint64(42));
    QAction *all = find(m.data(), QStringLiteral("Delete all episodes (3)"));
    QVERIFY(all);
    QCOMPARE(all->data().toMap().value(QStringLiteral("action")).toString(), QStringLiteral("removeAllMarks"));

    // the only one: nothing more to delete
    QScopedPointer<QMenu> single(ScoringMenus::forMark(42, nullptr, 1));
    QVERIFY(!find(single.data(), QStringLiteral("Delete all episodes (1)")));
}

void ScoringMenusTests::testNoRepeat()
{
    const ChannelID chosen = ScoringMenus::repeatableType(ScoringMenus::repeatChoice(CPAP_Hypopnea));
    QCOMPARE(chosen, CPAP_Hypopnea);
    QCOMPARE(ScoringMenus::repeatAfterChoice(ScoringMenus::repeatChoice(CPAP_Hypopnea), false), CPAP_Hypopnea);
    QCOMPARE(ScoringMenus::repeatAfterChoice(ScoringMenus::repeatChoice(CPAP_Hypopnea), true), ChannelID(0));
}

void ScoringMenusTests::testMarkEditRow()
{
    QCOMPARE(ScoringMenus::markText(130000), QStringLiteral("flow limitation 2:10"));
}

// The repeat banner names the mark in words, not by its short channel label.
void ScoringMenusTests::testMarkTypeName()
{
    QCOMPARE(ScoringMenus::typeName(CPAP_ManualFlowLimit), QStringLiteral("Flow limitation"));
    QCOMPARE(ScoringMenus::repeatText(CPAP_ManualFlowLimit), QStringLiteral("Repeat: Flow limitation"));
}

// An event added by hand changes its own type (doctor 2026-10-22: only "all of a type" was offered).
void ScoringMenusTests::testAddedEventChangeType()
{
    QScopedPointer<QMenu> m(ScoringMenus::forEvent(scoredEvent(Origin::Added, CPAP_Obstructive, CPAP_Obstructive, 42), nullptr, 3));
    QAction *change = find(m.data(), QStringLiteral("Change type"));
    QVERIFY(change && change->menu());
    QVERIFY(!find(m.data(), QStringLiteral("Delete episode (do not count)")));   // undo takes it away
    const QStringList types = texts(change->menu());
    QVERIFY(!types.contains(QStringLiteral("Obstructive apnea")));
    QVERIFY(types.contains(QStringLiteral("Hypopnea")));
    const QVariantMap d = find(change->menu(), QStringLiteral("Hypopnea"))->data().toMap();
    QCOMPARE(d.value(QStringLiteral("action")).toString(), QStringLiteral("retypeAdded"));
    QCOMPARE(d.value(QStringLiteral("editId")).toLongLong(), qint64(42));
    QCOMPARE(d.value(QStringLiteral("newChannel")).toUInt(), CPAP_Hypopnea);
    QVERIFY(find(m.data(), QStringLiteral("Delete episode")));
}

// On SpO2 (doctor 2026-10-23): a stretch becomes a desaturation, an artefact or "not an artefact";
// a desaturation of the analysis is deleted, one scored by hand undone.
void ScoringMenusTests::testSpo2Menus()
{
    // on a screener's nasal flow there is no flow limitation to mark (review 2026-10-24)
    QScopedPointer<QMenu> nasal(ScoringMenus::forRange(20000, nullptr, false));
    QVERIFY(!find(nasal.data(), QStringLiteral("Flow limitation")));
    QVERIFY(find(nasal.data(), QStringLiteral("Hypopnea")));
    QScopedPointer<QMenu> range(ScoringMenus::forSpo2Range(40000, nullptr));
    QCOMPARE(texts(range.data()), QStringList({ QStringLiteral("Desaturation"), QStringLiteral("Artifact"), QStringLiteral("Not an artifact") }));
    QAction *desat = find(range.data(), QStringLiteral("Desaturation"));
    QCOMPARE(desat->data().toMap().value(QStringLiteral("action")).toString(), QStringLiteral("desat"));
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("d")), desat);
    QCOMPARE(ScoringMenus::actionForKey(range.data(), QStringLiteral("в")), desat);   // D on the Russian layout
    QCOMPARE(ScoringMenus::repeatableType(desat->data().toMap()), ChannelID(0));     // never repeated

    QScopedPointer<QMenu> found(ScoringMenus::forDesat(1234567, 0, nullptr));
    QAction *del = find(found.data(), QStringLiteral("Delete desaturation"));
    QVERIFY(del);
    QCOMPARE(del->data().toMap().value(QStringLiteral("action")).toString(), QStringLiteral("removedesat"));
    QCOMPARE(del->data().toMap().value(QStringLiteral("timeMs")).toLongLong(), qint64(1234567));
    QScopedPointer<QMenu> manual(ScoringMenus::forDesat(1234567, 77, nullptr));
    QAction *undo = find(manual.data(), QStringLiteral("Delete desaturation"));
    QVERIFY(undo);
    QCOMPARE(undo->data().toMap().value(QStringLiteral("action")).toString(), QStringLiteral("undo"));
    QCOMPARE(undo->data().toMap().value(QStringLiteral("editId")).toLongLong(), qint64(77));
}
