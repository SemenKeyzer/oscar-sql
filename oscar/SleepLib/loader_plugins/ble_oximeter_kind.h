/* Which Bluetooth oximeter an advertised name belongs to
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef BLE_OXIMETER_KIND_H
#define BLE_OXIMETER_KIND_H

#include <QString>

enum class BleOximeterKind { None, Contec, O2Ring };

BleOximeterKind bleOximeterKind(const QString &advertisedName);

#endif // BLE_OXIMETER_KIND_H
