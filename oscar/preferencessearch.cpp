/* Preferences Search
 *
 * Finds a setting in the Preferences dialog by what it is called or what its tooltip says,
 * and the search field with its list of results shown above the dialog's tabs.
 * Based on merge request !110.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "preferencessearch.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QGroupBox>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QTabWidget>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

#include "uikit/theme.h"

namespace PreferencesSearch {

namespace {

// A text as the user sees it: no HTML, accelerator ampersands gone ("&&" is a real one).
QString shown(const QString &text)
{
    QString plain = Qt::mightBeRichText(text) ? QTextDocumentFragment::fromHtml(text).toPlainText() : text;
    plain.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
    plain.remove(QLatin1Char('&'));
    plain.replace(QStringLiteral("\x01"), QStringLiteral("&"));
    return plain.simplified();
}

bool hasLetter(const QString &text)
{
    return std::any_of(text.cbegin(), text.cend(), [](QChar c) { return c.isLetter(); });
}

// The rows of an item view's model, all levels, by their first column.
void addRows(QList<Entry> &entries, const Entry &base, const QAbstractItemModel *model, const QModelIndex &parent)
{
    for (int row = 0; row < model->rowCount(parent); ++row) {
        const QModelIndex index = model->index(row, 0, parent);
        Entry e = base;
        e.text = shown(index.data().toString());
        e.tooltip = shown(index.data(Qt::ToolTipRole).toString());
        e.row = index;
        if (hasLetter(e.text)) entries << e;
        addRows(entries, base, model, index);
    }
}

} // namespace

QList<Entry> index(QTabWidget *tabs)
{
    QList<Entry> entries;
    if (!tabs) return entries;
    for (int tab = 0; tab < tabs->count(); ++tab) {
        QWidget *page = tabs->widget(tab);
        Entry base;
        base.tab = tab;
        base.tabTitle = shown(tabs->tabText(tab));
        base.page = page;
        for (QWidget *w : page->findChildren<QWidget *>()) {
            if (w->window() != tabs->window()) continue;   // a combo box's popup list and the like
            if (qobject_cast<QHeaderView *>(w)) continue;  // a view's header shares its model
            Entry e = base;
            e.widget = w;
            e.tooltip = shown(w->toolTip());
            if (auto *view = qobject_cast<QAbstractItemView *>(w)) {
                if (view->model()) {
                    e.viewRow = true;
                    addRows(entries, e, view->model(), QModelIndex());
                }
                continue;
            }
            if (auto *button = qobject_cast<QAbstractButton *>(w)) e.text = shown(button->text());
            else if (auto *label = qobject_cast<QLabel *>(w)) e.text = shown(label->text());
            else if (auto *group = qobject_cast<QGroupBox *>(w)) e.text = shown(group->title());
            if (!hasLetter(e.text)) continue;
            entries << e;
        }
    }
    return entries;
}

QString normalized(const QString &text)
{
    QString out = shown(text).toLower();
    out.replace(QChar(0x0451), QChar(0x0435));   // ё → е
    return out;
}

QList<Entry> find(const QList<Entry> &entries, const QString &query, int limit)
{
    const QString q = normalized(query);
    if (q.size() < 2) return {};
    const QStringList words = q.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    auto matches = [&words](const QString &text) {
        return std::all_of(words.cbegin(), words.cend(), [&text](const QString &w) { return text.contains(w); });
    };

    QList<Entry> byName, byTooltip;
    for (const Entry &e : entries) {
        if (!e.widget || (e.page && !e.widget->isVisibleTo(e.page))) continue;
        const QString name = normalized(e.text);
        if (matches(name)) byName << e;
        else if (matches(name + QLatin1Char(' ') + normalized(e.tooltip))) byTooltip << e;
    }
    QList<Entry> found = byName + byTooltip;
    if (found.size() > limit) found = found.mid(0, limit);
    return found;
}

QWidget *cursorTarget(const Entry &entry)
{
    QWidget *w = entry.widget;
    if (!w || !w->isEnabled()) return nullptr;
    auto takesCursor = [](QWidget *x) {
        return (x->focusPolicy() & Qt::TabFocus) && x->isEnabled() && x->isVisibleTo(x->window());
    };
    if (takesCursor(w)) return w;
    if (auto *label = qobject_cast<QLabel *>(w); label && label->buddy()) {
        return takesCursor(label->buddy()) ? label->buddy() : nullptr;
    }
    // a label without a buddy, or a group: the next field in the tab order, on the same page
    for (QWidget *next = w->nextInFocusChain(); next && next != w; next = next->nextInFocusChain()) {
        if (entry.page && !entry.page->isAncestorOf(next)) break;
        if (takesCursor(next)) return next;
    }
    return nullptr;
}

QString label(const Entry &entry)
{
    return entry.tabTitle + QStringLiteral(" › ") + entry.text;
}

QColor highlightColor()
{
    return Theme::color(Theme::Role::WarnSoft);
}

namespace {

const char *const kUnderlay = "prefSearchUnderlay";   // on a highlighted setting: its Underlay

/*! \brief The highlight behind a setting: a sibling widget stacked just under it, on its
    geometry, filled with highlightColor(). The setting itself is not touched. A style sheet on
    it would be, and the Windows 11 style then draws a ticked box as an empty square, so a
    ticked setting looked unticked while highlighted. The fields inside a highlighted group
    keep their own background, since they are drawn over the group. */
class Underlay : public QWidget
{
  public:
    explicit Underlay(QWidget *target)
        : QWidget(qobject_cast<QGroupBox *>(target) ? target : target->parentWidget()), m_target(target)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, &QObject::deleteLater);
        target->setProperty(kUnderlay, QVariant::fromValue<QObject *>(this));
        target->installEventFilter(this);
        updateGeometryForTarget();
        if (parentWidget() == target) lower();
        else stackUnder(target);
        show();
    }
    ~Underlay() override
    {
        if (m_target) m_target->setProperty(kUnderlay, QVariant());
    }

    //! Shows the highlight for \a ms from now.
    void restart(int ms) { m_timer.start(ms); }

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_target && (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
            updateGeometryForTarget();
        }
        return false;
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(highlightColor());
        painter.drawRoundedRect(rect(), 4, 4);
    }

  private:
    void updateGeometryForTarget()
    {
        // Native group boxes paint their own background. Inside the frame, a child
        // below the input controls stays visible without covering the title or controls.
        setGeometry(parentWidget() == m_target ? m_target->contentsRect() : m_target->geometry());
    }

    QPointer<QWidget> m_target;
    QTimer m_timer;
};

// Highlights \a w for \a flashMs; showing it again while highlighted starts the time again.
void highlight(QWidget *w, int flashMs)
{
    if (!w->parentWidget()) return;
    auto *underlay = dynamic_cast<Underlay *>(w->property(kUnderlay).value<QObject *>());
    if (!underlay) underlay = new Underlay(w);
    underlay->restart(flashMs);
}

} // namespace

void reveal(QTabWidget *tabs, const Entry &entry, int flashMs)
{
    if (!tabs || !entry.widget) return;
    tabs->setCurrentIndex(entry.tab);
    QWidget *w = entry.widget;

    // inside a scroll area: bring it into view
    for (QWidget *p = w->parentWidget(); p; p = p->parentWidget()) {
        if (auto *scroll = qobject_cast<QScrollArea *>(p)) {
            scroll->ensureWidgetVisible(w);
            break;
        }
    }

    if (entry.viewRow) {
        auto *view = qobject_cast<QAbstractItemView *>(w);
        if (!view || !view->model()) return;
        // the row itself; if the list has been rebuilt since the search, a row of that name
        QModelIndex row = entry.row.model() == view->model() ? QModelIndex(entry.row) : QModelIndex();
        if (!row.isValid()) {
            const QModelIndexList hits = view->model()->match(view->model()->index(0, 0), Qt::DisplayRole, entry.text,
                                                              1, Qt::MatchFixedString | Qt::MatchRecursive);
            if (hits.isEmpty()) return;
            row = hits.first();
        }
        view->setCurrentIndex(row);
        view->scrollTo(row);
        return;
    }

    highlight(w, flashMs);
}

} // namespace PreferencesSearch

namespace {
const int kMaxRows = 8;   // rows of results shown before the list scrolls
const int kRowRoom = 4;   // pixels added to a line of text for each row of results
}

PreferencesSearchBox::PreferencesSearchBox(QTabWidget *tabs, QWidget *parent)
    : QWidget(parent), m_tabs(tabs)
{
    m_field = new QLineEdit(this);
    m_field->setPlaceholderText(tr("Search settings..."));
    m_field->setClearButtonEnabled(true);
    m_field->setAccessibleName(tr("Search settings"));
    m_results = new QListWidget(this);
    m_results->setAccessibleName(tr("Settings found"));
    m_results->setVisible(false);
    // only as tall as the field and the rows found: the tabs below take the rest of the dialog
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_field);
    layout->addWidget(m_results);

    connect(m_field, &QLineEdit::textChanged, this, &PreferencesSearchBox::search);
    connect(m_results, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *item) { choose(m_results->row(item)); });
    connect(m_results, &QListWidget::currentRowChanged, this, &PreferencesSearchBox::choose);
    m_field->installEventFilter(this);
    m_results->installEventFilter(this);
}

void PreferencesSearchBox::search(const QString &text)
{
    // the tabs change (channel lists rebuilt, settings shown or hidden), so look afresh each time
    m_found = PreferencesSearch::find(PreferencesSearch::index(m_tabs), text);
    m_results->clear();
    for (const PreferencesSearch::Entry &e : std::as_const(m_found)) {
        m_results->addItem(PreferencesSearch::label(e));
    }
    const bool searching = PreferencesSearch::normalized(text).size() >= 2;
    if (searching && m_found.isEmpty()) {
        auto *none = new QListWidgetItem(tr("Nothing found"), m_results);
        none->setFlags(Qt::NoItemFlags);
    }
    // A line of text with a little room per row. Without this the Windows 11 style adds 12 pixels
    // to every list row (its margin inside the rounded selection), nearly twice a line's height.
    const QFontMetrics fm = m_results->fontMetrics();
    for (int i = 0; i < m_results->count(); ++i) {
        QListWidgetItem *item = m_results->item(i);
        item->setSizeHint(QSize(fm.horizontalAdvance(item->text()) + 2 * fm.averageCharWidth(), fm.height() + kRowRoom));
    }
    if (searching) {   // as tall as its rows, up to kMaxRows; it scrolls beyond that
        const int rows = qBound(1, m_results->count(), kMaxRows);
        m_results->setFixedHeight(rows * m_results->sizeHintForRow(0) + 2 * m_results->frameWidth());
    }
    m_results->setVisible(searching);
}

void PreferencesSearchBox::choose(int row)
{
    if (row < 0 || row >= m_found.size()) return;
    PreferencesSearch::reveal(m_tabs, m_found[row]);
}

void PreferencesSearchBox::go(int row)
{
    if (row < 0 || row >= m_found.size()) return;
    choose(row);
    if (QWidget *target = PreferencesSearch::cursorTarget(m_found[row])) target->setFocus(Qt::OtherFocusReason);
}

bool PreferencesSearchBox::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_field || watched == m_results) && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
        if (watched == m_field && enter) {
            // nothing typed: the dialog's own Enter. Otherwise go to the chosen or first match;
            // Enter never changes a setting or closes the dialog part way through a search.
            if (m_field->text().trimmed().isEmpty()) return false;
            go(m_results->currentRow() >= 0 ? m_results->currentRow() : 0);
            return true;
        }
        if (watched == m_field && key == Qt::Key_Down && m_results->isVisible() && m_results->count() > 0) {
            m_results->setFocus();
            m_results->setCurrentRow(0);
            return true;
        }
        if (watched == m_results && enter) {
            go(m_results->currentRow());
            return true;
        }
        if (key == Qt::Key_Escape && !m_field->text().isEmpty()) {
            m_field->clear();
            m_field->setFocus();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
