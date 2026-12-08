// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Loads an ELF file into a SymbolDb: ELF header + symbol table (libelf) and DWARF (libdwarf).

#ifndef SDM_CORE_SYMBOLLOADER_H
#define SDM_CORE_SYMBOLLOADER_H

#include "SymbolDb.h"

#include <QString>

namespace core {

class SymbolLoader
{
public:
  // Returns false on a fatal error (file missing, not an ELF). Missing debug info is a warning:
  // the symbol table objects are listed as raw byte arrays then.
  static bool load(const QString& path, SymbolDb& db, QString* error = nullptr);
};

} // namespace core

#endif // SDM_CORE_SYMBOLLOADER_H
