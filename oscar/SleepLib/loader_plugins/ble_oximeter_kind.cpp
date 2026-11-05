/* Which Bluetooth oximeter an advertised name belongs to
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "ble_oximeter_kind.h"

#include "contec_ble_protocol.h"
#include "o2ring_protocol.h"

BleOximeterKind bleOximeterKind(const QString &advertisedName)
{
    if (advertisedName.startsWith(QString::fromLatin1(O2Ring::NamePrefix))) return BleOximeterKind::O2Ring;
    if (ContecBle::modelForName(advertisedName).isValid()) return BleOximeterKind::Contec;
    return BleOximeterKind::None;
}
