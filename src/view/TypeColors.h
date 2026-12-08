// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Text colors by data size and kind (8/16/32/64 bit, bitfield, struct, array) for the
// symbol tree and the monitor list. Separate shades for light and dark themes.

#ifndef SDM_VIEW_TYPECOLORS_H
#define SDM_VIEW_TYPECOLORS_H

#include "core/SymbolDb.h"

#include <QColor>
#include <QString>

namespace view {

enum class TypeCategory {
  Other,      // no special color (odd sizes, void, unknown)
  Size8,
  Size16,
  Size32,
  Size64,
  Bitfield,
  Struct,     // struct, class, union
  Array
};

TypeCategory typeCategory(const core::SymbolDb& db, const core::Location& loc);

// Invalid QColor for Other (use the default text color)
QColor typeColor(TypeCategory c);

// Bold names for structs
bool typeBold(TypeCategory c);

// Rich text legend of the colors (header tooltip)
QString typeColorLegend();

} // namespace view

#endif
