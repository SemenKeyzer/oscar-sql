/* Preferences Search Unit Tests
 *
 * Builds small tab widgets the way the Preferences dialog is laid out (settings, labels, group
 * boxes, a scroll area, channel trees) and searches them, shows what was found, and types into
 * the search field. Based on the tests of merge request !110.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "preferencessearchtests.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStyle>
#include <QStyleOption>
#include <QTabWidget>
#include <QTreeView>
#include <QVBoxLayout>

#include "preferencessearch.h"
#include "uikit/theme.h"
#include "ui_preferencesdialog.h"

using namespace PreferencesSearch;

namespace {

const int FlashMs = 50;   //!< highlight time used by the tests, instead of HighlightMs

// Two tabs: a leak setting with a tooltip, a label and a hidden setting; then, inside a
// scroll area, a group with a pulse setting known by its tooltip, and a channel list.
struct Dialog {
    QTabWidget tabs;
    QCheckBox *redline = nullptr;
    QCheckBox *hidden = nullptr;
    QCheckBox *pulse = nullptr;
    QTreeView *channels = nullptr;

    Dialog()
    {
        auto *cpap = new QWidget;
        auto *cpapLayout = new QVBoxLayout(cpap);
        redline = new QCheckBox(QStringLiteral("Показывать красную &линию утечки"));
        redline->setToolTip(QStringLiteral("<p>Линия на графике <b>утечки</b></p>"));
        cpapLayout->addWidget(redline);
        cpapLayout->addWidget(new QLabel(QStringLiteral("Порог")));
        hidden = new QCheckBox(QStringLiteral("Скрытая настройка утечки"));
        cpapLayout->addWidget(hidden);
        hidden->setVisible(false);
        tabs.addTab(cpap, QStringLiteral("CPAP"));

        auto *scroll = new QScrollArea;
        auto *page = new QWidget;
        auto *pageLayout = new QVBoxLayout(page);
        auto *group = new QGroupBox(QStringLiteral("Оксиметрия"));
        auto *groupLayout = new QVBoxLayout(group);
        pulse = new QCheckBox(QStringLiteral("Отмечать пульс"));
        pulse->setToolTip(QStringLiteral("Отмечается при скачке пульса больше порога"));
        groupLayout->addWidget(pulse);
        pageLayout->addWidget(group);
        channels = new QTreeView;
        auto *model = new QStandardItemModel(channels);
        model->appendRow(new QStandardItem(QStringLiteral("Утечка")));
        model->appendRow(new QStandardItem(QStringLiteral("Давление")));
        channels->setModel(model);
        pageLayout->addWidget(channels);
        scroll->setWidget(page);
        scroll->setWidgetResizable(true);
        tabs.addTab(scroll, QStringLiteral("Оксиметрия и каналы"));
    }
};

// One tab holding a group box with \a sheet as its own style sheet, a line edit inside the
// group, and room left over in the group's lower right corner.
struct GroupPage {
    QTabWidget tabs;
    QGroupBox *group = nullptr;
    QLineEdit *edit = nullptr;

    explicit GroupPage(const QString &sheet = QString())
    {
        auto *page = new QWidget;
        auto *pageLayout = new QVBoxLayout(page);
        group = new QGroupBox(QStringLiteral("Steady breathing"));
        group->setStyleSheet(sheet);
        group->setMinimumSize(300, 160);
        auto *groupLayout = new QVBoxLayout(group);
        edit = new QLineEdit;
        edit->setMaximumWidth(150);
        groupLayout->addWidget(edit, 0, Qt::AlignLeft | Qt::AlignTop);
        pageLayout->addWidget(group);
        tabs.addTab(page, QStringLiteral("CPAP"));
        tabs.resize(400, 300);
    }

    bool show()
    {
        tabs.show();
        return QTest::qWaitForWindowExposed(&tabs);
    }

    Entry groupEntry()
    {
        const QList<Entry> found = find(index(&tabs), QStringLiteral("steady"));
        return found.isEmpty() ? Entry() : found.first();
    }
};

QStringList texts(const QList<Entry> &entries)
{
    QStringList out;
    for (const Entry &e : entries) out << e.text;
    return out;
}

// The colour shown at \a at (in \a w's coordinates), as its window draws it: with whatever is
// drawn behind \a w, such as the highlight.
QColor pixel(QWidget *w, const QPoint &at)
{
    QWidget *window = w->window();
    const QPoint p = w->mapTo(window, at);
    const QImage image = window->grab().toImage();
    const qreal ratio = image.devicePixelRatio();
    return image.pixelColor(qRound(p.x() * ratio), qRound(p.y() * ratio));
}

bool near(const QColor &a, const QColor &b)
{
    return qAbs(a.red() - b.red()) <= 2 && qAbs(a.green() - b.green()) <= 2 && qAbs(a.blue() - b.blue()) <= 2;
}

// The empty lower right corner of the group, inside its frame.
QPoint groupCorner(QGroupBox *group)
{
    return QPoint(group->width() - 8, group->height() - 8);
}

// A dialog laid out as Preferences is: the search box above the tabs, OK as default button.
struct SearchDialog {
    QDialog dialog;
    QTabWidget *tabs = nullptr;
    PreferencesSearchBox *box = nullptr;
    QPushButton *ok = nullptr;
    QCheckBox *splash = nullptr;
    QCheckBox *leak = nullptr;
    QSpinBox *combine = nullptr;   //!< the field a label without a buddy names
    QSpinBox *pulse = nullptr;     //!< the first field inside a group

    SearchDialog()
    {
        tabs = new QTabWidget;
        auto *general = new QWidget;
        auto *generalLayout = new QVBoxLayout(general);
        splash = new QCheckBox(QStringLiteral("Show splash screen"));
        generalLayout->addWidget(splash);
        tabs->addTab(general, QStringLiteral("General"));
        auto *cpap = new QWidget;
        auto *cpapLayout = new QVBoxLayout(cpap);
        leak = new QCheckBox(QStringLiteral("Show leak redline"));
        leak->setChecked(true);
        cpapLayout->addWidget(leak);
        tabs->addTab(cpap, QStringLiteral("CPAP"));
        auto *import = new QWidget;
        auto *importLayout = new QVBoxLayout(import);
        importLayout->addWidget(new QLabel(QStringLiteral("Combine close sessions")));
        combine = new QSpinBox;
        importLayout->addWidget(combine);
        auto *group = new QGroupBox(QStringLiteral("Oximetry settings"));
        auto *groupLayout = new QVBoxLayout(group);
        pulse = new QSpinBox;
        groupLayout->addWidget(pulse);
        importLayout->addWidget(group);
        tabs->addTab(import, QStringLiteral("Import"));

        box = new PreferencesSearchBox(tabs);
        ok = new QPushButton(QStringLiteral("OK"));
        ok->setDefault(true);
        QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);

        auto *layout = new QVBoxLayout(&dialog);
        layout->addWidget(box);
        layout->addWidget(tabs);
        layout->addWidget(ok);
    }

    bool show()
    {
        dialog.show();
        return QTest::qWaitForWindowExposed(&dialog);
    }
};

} // namespace

void PreferencesSearchTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);
}

void PreferencesSearchTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void PreferencesSearchTests::testNormalized()
{
    QCOMPARE(normalized(QStringLiteral("Показывать &Линию")), QStringLiteral("показывать линию"));
    QCOMPARE(normalized(QStringLiteral("Ёмкость  ёлки")), QStringLiteral("емкость елки"));
    QCOMPARE(normalized(QStringLiteral("<p>Линия <b>утечки</b></p>")), QStringLiteral("линия утечки"));
    QCOMPARE(normalized(QStringLiteral("Save && quit")), QStringLiteral("save & quit"));
}

void PreferencesSearchTests::testFind()
{
    Dialog d;
    const QList<Entry> entries = index(&d.tabs);

    // by name: the setting and the channel row, not the hidden setting
    QList<Entry> found = find(entries, QStringLiteral("утечк"));
    QVERIFY(texts(found).contains(QStringLiteral("Показывать красную линию утечки")));
    QVERIFY(texts(found).contains(QStringLiteral("Утечка")));
    QVERIFY(!texts(found).contains(QStringLiteral("Скрытая настройка утечки")));
    for (const Entry &e : found) {
        if (e.text == QStringLiteral("Утечка")) {
            QVERIFY(e.viewRow);
            QCOMPARE(e.widget.data(), static_cast<QWidget *>(d.channels));
            QCOMPARE(e.tab, 1);
        }
    }

    // every word counts, in any order; "ё" and "е" alike
    QCOMPARE(texts(find(entries, QStringLiteral("утечки линию"))), QStringList { QStringLiteral("Показывать красную линию утечки") });
    QCOMPARE(texts(find(entries, QStringLiteral("давлёние"))), QStringList { QStringLiteral("Давление") });

    // by tooltip, after the name matches
    found = find(entries, QStringLiteral("пульс"));
    QCOMPARE(texts(found).first(), QStringLiteral("Отмечать пульс"));
    QCOMPARE(texts(find(entries, QStringLiteral("скачке"))), QStringList { QStringLiteral("Отмечать пульс") });

    // group titles are found too
    QVERIFY(texts(find(entries, QStringLiteral("оксиметр"))).contains(QStringLiteral("Оксиметрия")));

    // one letter is not a search; the limit holds
    QVERIFY(find(entries, QStringLiteral("у")).isEmpty());
    QCOMPARE(find(entries, QStringLiteral("ут"), 1).size(), 1);

    QCOMPARE(label(find(entries, QStringLiteral("скачке")).first()),
             QStringLiteral("Оксиметрия и каналы › Отмечать пульс"));
}

void PreferencesSearchTests::testReveal()
{
    Dialog d;
    d.tabs.resize(400, 300);
    const QList<Entry> entries = index(&d.tabs);

    reveal(&d.tabs, find(entries, QStringLiteral("скачке")).first(), FlashMs);
    QCOMPARE(d.tabs.currentIndex(), 1);

    reveal(&d.tabs, find(entries, QStringLiteral("давление")).first(), FlashMs);
    QCOMPARE(d.channels->currentIndex().data().toString(), QStringLiteral("Давление"));

    reveal(&d.tabs, find(entries, QStringLiteral("красную")).first(), FlashMs);
    QCOMPARE(d.tabs.currentIndex(), 0);
}

// Two channel groups can hold a row of the same name (Pulse under CPAP and under Oximetry):
// picking the second must select the second, not the first row of that name.
void PreferencesSearchTests::testRevealRowWithSameNameElsewhere()
{
    QTabWidget tabs;
    auto *view = new QTreeView;
    auto *model = new QStandardItemModel(view);
    auto *cpap = new QStandardItem(QStringLiteral("CPAP"));
    cpap->appendRow(new QStandardItem(QStringLiteral("Pulse")));
    auto *oxi = new QStandardItem(QStringLiteral("Oximetry"));
    oxi->appendRow(new QStandardItem(QStringLiteral("Pulse")));
    model->appendRow(cpap);
    model->appendRow(oxi);
    view->setModel(model);
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(view);
    tabs.addTab(page, QStringLiteral("Events"));

    const QList<Entry> found = find(index(&tabs), QStringLiteral("pulse"));
    QCOMPARE(found.size(), 2);
    reveal(&tabs, found.at(1), FlashMs);
    QCOMPARE(view->currentIndex(), model->indexFromItem(oxi->child(0)));
}

// The highlight follows the theme (light or dark), so text on it stays readable.
void PreferencesSearchTests::testHighlightUsesThemeColour()
{
    QCOMPARE(highlightColor(), Theme::color(Theme::Role::WarnSoft));

    GroupPage page;
    QVERIFY(page.show());
    reveal(&page.tabs, page.groupEntry(), FlashMs);
    QVERIFY2(near(pixel(page.group, groupCorner(page.group)), highlightColor()),
             qPrintable(pixel(page.group, groupCorner(page.group)).name()));
}

// After the moment, the setting looks as it did before.
void PreferencesSearchTests::testHighlightEndsWithOwnStyle()
{
    const QString own = QStringLiteral("QGroupBox { font-weight: bold; }");
    GroupPage page(own);
    QVERIFY(page.show());
    const QColor before = pixel(page.group, groupCorner(page.group));
    reveal(&page.tabs, page.groupEntry(), FlashMs);
    QVERIFY(near(pixel(page.group, groupCorner(page.group)), highlightColor()));
    QTRY_VERIFY(near(pixel(page.group, groupCorner(page.group)), before));
    QCOMPARE(page.group->styleSheet(), own);
}

// Showing the same setting again while it is still highlighted (moving through the results
// with the arrow keys and pressing Enter does this) must not leave the highlight on for good.
void PreferencesSearchTests::testRevealTwiceEndsWithOwnStyle()
{
    const QString own = QStringLiteral("QGroupBox { font-weight: bold; }");
    GroupPage page(own);
    QVERIFY(page.show());
    const Entry entry = page.groupEntry();
    reveal(&page.tabs, entry, FlashMs);
    QTest::qWait(FlashMs / 2);
    reveal(&page.tabs, entry, FlashMs);
    QTest::qWait(FlashMs * 6);
    QCOMPARE(page.group->styleSheet(), own);
    QVERIFY(!near(pixel(page.group, groupCorner(page.group)), highlightColor()));
}

// Some settings have a style sheet of rules (the Steady Breathing box greys its title when
// disabled); the highlight must still show, and the rule must still hold.
void PreferencesSearchTests::testHighlightOnRuleStyleSheet()
{
    GroupPage page(QStringLiteral("QGroupBox[enabled=\"false\"] { color: gray; }"));
    QVERIFY(page.show());
    reveal(&page.tabs, page.groupEntry(), FlashMs);
    QVERIFY2(near(pixel(page.group, groupCorner(page.group)), highlightColor()),
             qPrintable(pixel(page.group, groupCorner(page.group)).name()));
    QVERIFY(page.group->styleSheet().contains(QStringLiteral("QGroupBox[enabled=\"false\"] { color: gray; }")));
}

// Highlighting a group colours the group, not the fields inside it.
void PreferencesSearchTests::testHighlightStaysOffChildren()
{
    GroupPage page;
    QVERIFY(page.show());
    const QPoint inField = page.edit->rect().center();
    const QColor fieldBefore = pixel(page.edit, inField);
    QVERIFY(!near(fieldBefore, highlightColor()));
    reveal(&page.tabs, page.groupEntry(), FlashMs);
    QVERIFY(near(pixel(page.group, groupCorner(page.group)), highlightColor()));
    // the Windows 11 style draws fields slightly translucent, so a faint tint may show through
    const QColor field = pixel(page.edit, inField);
    auto distance = [](const QColor &a, const QColor &b) {
        return qAbs(a.red() - b.red()) + qAbs(a.green() - b.green()) + qAbs(a.blue() - b.blue());
    };
    QVERIFY2(distance(field, fieldBefore) * 2 < distance(field, highlightColor()),
             qPrintable(fieldBefore.name() + QStringLiteral(" -> ") + field.name()));
}

// With nothing typed, Enter does what it does in the dialog without the search box.
void PreferencesSearchTests::testEnterOnEmptyFieldLeftToDialog()
{
    SearchDialog d;
    QVERIFY(d.show());
    QSignalSpy accepted(&d.dialog, &QDialog::accepted);
    QTest::keyClick(d.box->field(), Qt::Key_Return);
    QCOMPARE(accepted.count(), 1);
}

// With something typed, Enter shows the first match and puts the cursor on it; it changes
// no setting and leaves the dialog open. With nothing found, Enter does nothing.
void PreferencesSearchTests::testEnterWithTextGoesToSetting()
{
    SearchDialog d;
    QVERIFY(d.show());
    QSignalSpy accepted(&d.dialog, &QDialog::accepted);
    QTest::keyClicks(d.box->field(), QStringLiteral("leak"));
    QCOMPARE(d.box->results()->count(), 1);
    QTest::keyClick(d.box->field(), Qt::Key_Return);
    QCOMPARE(d.tabs->currentIndex(), 1);
    QCOMPARE(d.dialog.focusWidget(), static_cast<QWidget *>(d.leak));
    QVERIFY(d.leak->isChecked());
    QCOMPARE(accepted.count(), 0);
    QVERIFY(d.dialog.isVisible());

    d.box->field()->setFocus();
    d.box->field()->setText(QStringLiteral("zzz"));
    QTest::keyClick(d.box->field(), Qt::Key_Return);
    QCOMPARE(d.dialog.focusWidget(), static_cast<QWidget *>(d.box->field()));
    QCOMPARE(accepted.count(), 0);
}

// Down moves into the results and the arrow keys show each row; Enter there puts the cursor
// on that row's setting.
void PreferencesSearchTests::testEnterInResultsGoesToSetting()
{
    SearchDialog d;
    QVERIFY(d.show());
    QSignalSpy accepted(&d.dialog, &QDialog::accepted);
    QTest::keyClicks(d.box->field(), QStringLiteral("show"));
    QCOMPARE(d.box->results()->count(), 2);
    QTest::keyClick(d.box->field(), Qt::Key_Down);
    QCOMPARE(d.box->results()->currentRow(), 0);
    QTest::keyClick(d.box->results(), Qt::Key_Down);
    QCOMPARE(d.tabs->currentIndex(), 1);
    QCOMPARE(d.dialog.focusWidget(), static_cast<QWidget *>(d.box->results()));

    QTest::keyClick(d.box->results(), Qt::Key_Return);
    QCOMPARE(d.dialog.focusWidget(), static_cast<QWidget *>(d.leak));
    QVERIFY(d.leak->isChecked());
    QVERIFY(!d.splash->isChecked());
    QCOMPARE(accepted.count(), 0);
}

// A label or a group can't take the cursor: Enter puts it on the field the label names (the
// next one), or the first field in the group.
void PreferencesSearchTests::testEnterOnLabelOrGroupGoesToItsField()
{
    SearchDialog d;
    QVERIFY(d.show());
    QTest::keyClicks(d.box->field(), QStringLiteral("combine"));
    QTest::keyClick(d.box->field(), Qt::Key_Return);
    QCOMPARE(d.tabs->currentIndex(), 2);
    QCOMPARE(d.dialog.focusWidget(), static_cast<QWidget *>(d.combine));

    d.box->field()->setFocus();
    d.box->field()->setText(QStringLiteral("oximetry"));
    QTest::keyClick(d.box->field(), Qt::Key_Return);
    QCOMPARE(d.dialog.focusWidget(), static_cast<QWidget *>(d.pulse));
}

// In a tall dialog the search takes only the room it needs: the field stays at the top, the
// list is as tall as its rows, and the tabs follow straight after it.
void PreferencesSearchTests::testResultsTakeOnlyTheirRows()
{
    SearchDialog d;
    // The macOS style chooses spacing per pair of controls (layout spacing is -1).
    d.dialog.layout()->setSpacing(8);
    d.dialog.resize(500, 800);
    QVERIFY(d.show());
    const int fieldTop = d.box->field()->mapTo(&d.dialog, QPoint(0, 0)).y();

    QTest::keyClicks(d.box->field(), QStringLiteral("show"));
    QListWidget *list = d.box->results();
    QCOMPARE(list->count(), 2);
    QTRY_VERIFY(list->isVisible());
    QApplication::processEvents();

    QCOMPARE(d.box->field()->mapTo(&d.dialog, QPoint(0, 0)).y(), fieldTop);
    const int rows = 2 * list->sizeHintForRow(0) + 2 * list->frameWidth();
    QVERIFY2(list->height() <= rows + 2, qPrintable(QStringLiteral("list %1, rows %2").arg(list->height()).arg(rows)));
    const int gap = d.tabs->mapTo(&d.dialog, QPoint(0, 0)).y() - list->mapTo(&d.dialog, QPoint(0, list->height())).y();
    const int spacing = d.dialog.layout()->spacing();
    QVERIFY2(gap <= spacing + 2, qPrintable(QStringLiteral("gap %1, spacing %2").arg(gap).arg(spacing)));
}

// Result rows are close together: a line of text with a little room, not the extra margin
// the Windows 11 style gives list rows.
void PreferencesSearchTests::testResultRowsAreCompact()
{
    SearchDialog d;
    QVERIFY(d.show());
    QTest::keyClicks(d.box->field(), QStringLiteral("show"));
    QListWidget *list = d.box->results();
    QCOMPARE(list->count(), 2);
    const int line = list->fontMetrics().height();
    QVERIFY2(list->sizeHintForRow(0) <= line + 6,
             qPrintable(QStringLiteral("row %1, line %2 (%3 style)")
                            .arg(list->sizeHintForRow(0)).arg(line).arg(list->style()->name())));
    QVERIFY(list->sizeHintForRow(0) >= line);
}

// The real Preferences form (no profile, so no values loaded): showing any setting a search
// can find, and pressing Enter after typing its name, changes no setting on any tab.
void PreferencesSearchTests::testRevealChangesNoSettingOnRealForm()
{
    QDialog dialog;
    Ui::PreferencesDialog ui;
    ui.setupUi(&dialog);
    auto *box = new PreferencesSearchBox(ui.tabWidget, &dialog);
    ui.mainlayout->insertWidget(0, box);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    // every setting's value, by widget (findChildren's order can change as widgets are restyled)
    auto state = [&dialog]() {
        QMap<const QWidget *, QString> out;
        for (QWidget *w : dialog.findChildren<QWidget *>()) {
            QString v;
            if (auto *b = qobject_cast<QAbstractButton *>(w); b && b->isCheckable()) v = b->isChecked() ? "on" : "off";
            else if (auto *g = qobject_cast<QGroupBox *>(w); g && g->isCheckable()) v = g->isChecked() ? "on" : "off";
            else if (auto *s = qobject_cast<QAbstractSlider *>(w)) v = QString::number(s->value());
            else if (auto *s = qobject_cast<QSpinBox *>(w)) v = QString::number(s->value());
            else if (auto *s = qobject_cast<QDoubleSpinBox *>(w)) v = QString::number(s->value());
            else if (auto *s = qobject_cast<QDateTimeEdit *>(w)) v = s->dateTime().toString(Qt::ISODate);
            else if (auto *c = qobject_cast<QComboBox *>(w)) v = QString::number(c->currentIndex());
            else if (auto *e = qobject_cast<QLineEdit *>(w)) {
                QWidget *owner = e->parentWidget();   // not a spin box's or combo box's own field, nor the search
                if (qobject_cast<QAbstractSpinBox *>(owner) || qobject_cast<QComboBox *>(owner)
                    || qobject_cast<PreferencesSearchBox *>(owner)) continue;
                v = e->text();
            }
            else continue;
            out.insert(w, w->objectName() + QLatin1Char('=') + v);
        }
        return out;
    };

    const QMap<const QWidget *, QString> before = state();
    const QList<Entry> entries = index(ui.tabWidget);
    QVERIFY(entries.size() > 50);
    int shown = 0;
    for (const Entry &e : entries) {
        if (!e.widget || !e.widget->isVisibleTo(e.page)) continue;
        box->field()->setText(e.text);
        // the key goes down in the search field and comes up wherever Enter put the cursor
        QTest::keyPress(box->field(), Qt::Key_Return);
        QWidget *focused = dialog.focusWidget();
        QTest::keyRelease(focused ? focused : box->field(), Qt::Key_Return);
        reveal(ui.tabWidget, e, 1);
        ++shown;
        const QMap<const QWidget *, QString> now = state();
        if (now != before) {
            QStringList changed;
            for (auto it = before.cbegin(); it != before.cend(); ++it) {
                if (now.value(it.key()) != it.value()) changed << it.value() + QStringLiteral(" -> ") + now.value(it.key());
            }
            QFAIL(qPrintable(QStringLiteral("showing \"%1\" (tab %2) changed: %3").arg(e.text).arg(e.tab).arg(changed.join(", "))));
        }
    }
    QTest::qWait(20);
    QVERIFY(state() == before);
    QVERIFY(shown > 50);
}

// A ticked box must still look ticked while highlighted. (With a style sheet on the box, the
// Windows 11 style drew a ticked box as an empty square with a faint tick: it looked unticked.)
void PreferencesSearchTests::testHighlightKeepsTickBoxLook()
{
    QTabWidget tabs;
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    auto *box = new QCheckBox(QStringLiteral("Compress SD Card Backups"));
    box->setChecked(true);
    layout->addWidget(box);
    layout->addStretch();
    tabs.addTab(page, QStringLiteral("Import"));
    tabs.resize(400, 150);
    tabs.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tabs));

    QStyleOptionButton opt;
    opt.initFrom(box);
    const QRect indicator = box->style()->subElementRect(QStyle::SE_CheckBoxIndicator, &opt, box);
    const QColor before = pixel(page, box->mapTo(page, indicator.center()));

    reveal(&tabs, find(index(&tabs), QStringLiteral("compress")).first(), 60000);
    QVERIFY(near(pixel(page, box->mapTo(page, QPoint(box->width() - 4, box->height() / 2))), highlightColor()));
    const QColor during = pixel(page, box->mapTo(page, indicator.center()));
    QVERIFY2(near(during, before), qPrintable(before.name() + QStringLiteral(" -> ") + during.name()));
}

// The highlight lasts long enough to find the setting on a busy page.
void PreferencesSearchTests::testHighlightLastsFiveSeconds()
{
    QCOMPARE(PreferencesSearch::HighlightMs, 5000);
}

// Escape clears what was typed; once the field is empty, Escape closes the dialog as before.
void PreferencesSearchTests::testEscapeClearsThenLeftToDialog()
{
    SearchDialog d;
    QVERIFY(d.show());
    QSignalSpy rejected(&d.dialog, &QDialog::rejected);
    QTest::keyClicks(d.box->field(), QStringLiteral("leak"));
    QTest::keyClick(d.box->field(), Qt::Key_Escape);
    QVERIFY(d.box->field()->text().isEmpty());
    QVERIFY(!d.box->results()->isVisible());
    QCOMPARE(rejected.count(), 0);
    QTest::keyClick(d.box->field(), Qt::Key_Escape);
    QCOMPARE(rejected.count(), 1);
}
