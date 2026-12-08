// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// DWARF layer (libdwarf): reads all statically allocated variables (globals, file and function
// statics, C++ static members) with their types into a SymbolDb.

#ifndef SDM_CORE_DWARFREADER_H
#define SDM_CORE_DWARFREADER_H

#include "SymbolDb.h"

#include <QString>

namespace core {

class DwarfReader
{
public:
  // Adds variables and types to db (db.endian must be set). Returns false on a fatal error.
  bool read(const QString& path, SymbolDb& db, QString* error = nullptr);
};

} // namespace core

#endif // SDM_CORE_DWARFREADER_H
