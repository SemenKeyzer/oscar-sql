/* Report tree name Unit Tests
 *
 * Covers the names in the report tree of the CSV Export wizard: system reports and the two
 * root nodes are stored in English and shown in the user's language; a report in the User
 * branch is shown as stored; a system report copied to the User branch is stored the way
 * the user saw it.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "reporttreenametests.h"

#include <QCoreApplication>
#include <QTranslator>

#include "database/report_tree_model.h"

namespace {

/*! A catalogue that puts "T:" before every text of the SystemReports context and knows
    nothing else, so a test can tell a translated text from a stored one. */
class MarkingTranslator : public QTranslator
{
public:
    QString translate(const char *context, const char *sourceText,
                      const char *, int) const override
    {
        if (qstrcmp(context, "SystemReports") != 0) return QString();
        return QStringLiteral("T:") + QString::fromUtf8(sourceText);
    }
    bool isEmpty() const override { return false; }
};

ReportTreeNode node(const QString &type, const QString &source, const QString &name,
                    const QString &description = QString())
{
    ReportTreeNode n;
    n.id = 7;
    n.parentId = 1;
    n.nodeType = type;
    n.source = source;
    n.name = name;
    n.description = description;
    n.query = QStringLiteral("SELECT 1");
    n.displayOrder = 3;
    return n;
}

} // namespace

void ReportTreeNameTests::initTestCase()
{
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char appName[] = "test";
        static char *argv[] = { appName, nullptr };
        m_app = new QCoreApplication(argc, argv);
    }
    m_translator = new MarkingTranslator;
    QCoreApplication::installTranslator(m_translator);
}

void ReportTreeNameTests::cleanupTestCase()
{
    QCoreApplication::removeTranslator(m_translator);
    delete m_translator;
    m_translator = nullptr;
    delete m_app;
    m_app = nullptr;
}

void ReportTreeNameTests::testSystemNodeIsTranslated()
{
    const ReportTreeNode n = node("report", "system", "by Week", "Weekly aggregation of daily data");
    QCOMPARE(ReportTreeModel::displayName(n), QString("T:by Week"));
    QCOMPARE(ReportTreeModel::displayDescription(n), QString("T:Weekly aggregation of daily data"));

    QCOMPARE(ReportTreeModel::displayName(node("root", "system", "System")), QString("T:System"));
    QCOMPARE(ReportTreeModel::displayName(node("folder", "system", "Other")), QString("T:Other"));
}

void ReportTreeNameTests::testUserRootIsTranslated()
{
    // The User root belongs to the user branch, but OSCAR names it, not the user.
    QCOMPARE(ReportTreeModel::displayName(node("root", "user", "User")), QString("T:User"));
}

void ReportTreeNameTests::testUserReportIsShownAsStored()
{
    const ReportTreeNode report = node("report", "user", "by Week", "Weekly aggregation of daily data");
    QCOMPARE(ReportTreeModel::displayName(report), QString("by Week"));
    QCOMPARE(ReportTreeModel::displayDescription(report), QString("Weekly aggregation of daily data"));

    QCOMPARE(ReportTreeModel::displayName(node("folder", "user", "Other")), QString("Other"));
}

void ReportTreeNameTests::testEmptyDescriptionStaysEmpty()
{
    QVERIFY(ReportTreeModel::displayDescription(node("folder", "system", "Other")).isEmpty());
    QVERIFY(ReportTreeModel::displayDescription(node("root", "user", "User")).isEmpty());
}

void ReportTreeNameTests::testCopyToUserTakesTheShownText()
{
    const ReportTreeNode source = node("report", "system", "by Week", "Weekly aggregation of daily data");
    const ReportTreeNode copy = ReportTreeModel::nodeForCopy(source, 2, "user");

    QCOMPARE(copy.name, QString("T:by Week"));
    QCOMPARE(copy.description, QString("T:Weekly aggregation of daily data"));
    QCOMPARE(copy.source, QString("user"));
    QCOMPARE(copy.parentId, qint64(2));
    QCOMPARE(copy.id, qint64(0));
    QCOMPARE(copy.nodeType, source.nodeType);
    QCOMPARE(copy.query, source.query);
    QCOMPARE(copy.displayOrder, source.displayOrder);

    // The copy is the user's now: it reads the same when shown.
    QCOMPARE(ReportTreeModel::displayName(copy), QString("T:by Week"));
    QCOMPARE(ReportTreeModel::displayDescription(copy), QString("T:Weekly aggregation of daily data"));
}

void ReportTreeNameTests::testCopyOfSystemFolderTakesTheShownName()
{
    const ReportTreeNode copy = ReportTreeModel::nodeForCopy(node("folder", "system", "Statistics"), 2, "user");
    QCOMPARE(copy.name, QString("T:Statistics"));
    QVERIFY(copy.description.isEmpty());
}

void ReportTreeNameTests::testCopyWithinUserKeepsItsText()
{
    const ReportTreeNode source = node("report", "user", "My weeks", "What I look at");
    const ReportTreeNode copy = ReportTreeModel::nodeForCopy(source, 9, "user");
    QCOMPARE(copy.name, QString("My weeks"));
    QCOMPARE(copy.description, QString("What I look at"));
    QCOMPARE(copy.parentId, qint64(9));
    QCOMPARE(copy.id, qint64(0));
}
