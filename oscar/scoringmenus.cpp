/* Menus of the manual scoring mode
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "scoringmenus.h"

#include <QMenu>

#include "SleepLib/schema.h"

using ManualScoring::EffectiveEvent;
using ManualScoring::Origin;

namespace {

QVariantMap data(const char *action, ChannelID channel = 0, ChannelID newChannel = 0, qint64 timeMs = 0, qint64 editId = 0)
{
    return { { QStringLiteral("action"), QString::fromLatin1(action) }, { QStringLiteral("channel"), channel },
             { QStringLiteral("newChannel"), newChannel }, { QStringLiteral("timeMs"), timeMs }, { QStringLiteral("editId"), editId } };
}

} // namespace

QString ScoringMenus::typeName(ChannelID channel)
{
    if (channel == CPAP_Obstructive) return tr("Obstructive apnea");
    if (channel == CPAP_ClearAirway) return tr("Central apnea");
    if (channel == CPAP_MixedApnea) return tr("Mixed apnea");
    if (channel == CPAP_ObstructiveHypopnea) return tr("Obstructive hypopnea");
    if (channel == CPAP_CentralHypopnea) return tr("Central hypopnea");
    if (channel == CPAP_Apnea) return tr("Apnea (unclassified)");
    if (channel == CPAP_Hypopnea) return tr("Hypopnea");
    return schema::channel[channel].label();
}

QMenu *ScoringMenus::forRange(qint64 durationMs, QWidget *parent, bool allowFlowMark)
{
    auto *menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("scoringRangeMenu"));
    menu->setTitle(tr("Selected: %1 s").arg(QLocale().toString(durationMs / 1000.0, 'g', 3)));
    const bool shortEvent = durationMs < qint64(ManualScoring::kShortEventSec * 1000);
    for (ChannelID c : ManualScoring::menuChannels()) {
        const QString text = shortEvent ? tr("%1 — shorter than 10 s").arg(typeName(c)) : typeName(c);
        menu->addAction(text)->setData(data("add", c));
    }
    menu->addSeparator();
    if (allowFlowMark) menu->addAction(tr("Mark flow limitation"))->setData(data("mark-flow"));
    menu->addAction(tr("Exclude stretch (noise / awake)"))->setData(data("exclude"));
    return menu;
}

QMenu *ScoringMenus::forEvent(const EffectiveEvent &e, QWidget *parent, int countOfType)
{
    auto *menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("scoringEventMenu"));
    // a device event is named by its own type, whatever it was changed to
    const ChannelID own = e.originalChannel;
    if (e.origin != Origin::Added && e.origin != Origin::Removed) {
        menu->addAction(tr("Remove event (do not count)"))->setData(data("remove", own, 0, e.endMs));
    }
    if (e.origin != Origin::Removed) {
        QMenu *types = menu->addMenu(tr("Change type"));
        for (ChannelID c : ManualScoring::menuChannels()) {
            if (c == e.channel) continue;
            const char *action = e.origin == Origin::Added ? "retype-added" : "retype";
            types->addAction(typeName(c))->setData(data(action, own, c, e.endMs, e.editId));
        }
    }
    if (e.origin != Origin::Removed && countOfType > 1) {
        menu->addSeparator();
        menu->addAction(tr("Remove all %1 events of this type").arg(countOfType))->setData(data("remove-all", e.channel));
        auto *types = menu->addMenu(tr("Change all %1 events of this type").arg(countOfType));
        for (ChannelID channel : ManualScoring::menuChannels()) {
            if (channel != e.channel) types->addAction(typeName(channel))->setData(data("retype-all", e.channel, channel));
        }
    }
    if (e.origin != Origin::Device) {
        menu->addSeparator();
        menu->addAction(tr("Undo this change"))->setData(data("undo", own, 0, e.endMs, e.editId));
    }
    return menu;
}

QMenu *ScoringMenus::forExcluded(qint64 editId, QWidget *parent)
{
    auto *menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("scoringExcludedMenu"));
    menu->addAction(tr("Cancel exclusion"))->setData(data("undo", 0, 0, 0, editId));
    return menu;
}

QMenu *ScoringMenus::forOximetryRange(QWidget *parent)
{
    auto *menu = new QMenu(parent);
    menu->addAction(tr("Score a desaturation"))->setData(data("desat"));
    menu->addAction(tr("Mark as oximetry artefact"))->setData(data("oxi-exclude"));
    menu->addAction(tr("Mark as valid oximetry"))->setData(data("oxi-keep"));
    return menu;
}

QMenu *ScoringMenus::forDesaturation(qint64 end, qint64 editId, QWidget *parent)
{
    auto *menu = new QMenu(parent);
    if (editId > 0) menu->addAction(tr("Undo this desaturation"))->setData(data("undo", 0, 0, end, editId));
    else menu->addAction(tr("Remove this desaturation"))->setData(data("remove-desat", 0, 0, end));
    return menu;
}
