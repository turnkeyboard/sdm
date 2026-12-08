// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SymbolLoader.h"

#include "DwarfReader.h"
#include "ElfReader.h"
#include "util/Demangle.h"

#include <QHash>
#include <QSet>

namespace core {

namespace {
  constexpr int emAvr = 83;
  constexpr std::uint64_t avrDataOffset = 0x800000ULL;   // AVR data space in the ELF address map

  // AVR: the ELF maps SRAM to 0x800000, the target sees it at 0x0000
  std::uint64_t targetAddress(int machine, std::uint64_t elfAddress)
  {
    if (machine == emAvr && (elfAddress & 0xFF0000ULL) == avrDataOffset) {
      return elfAddress - avrDataOffset;
    }
    return elfAddress;
  }
}


bool SymbolLoader::load(const QString& path, SymbolDb& db, QString* error)
{
  db.clear();
  db.path = path;

  ElfReader elf;
  if (!elf.load(path, error)) {
    return false;
  }
  db.endian      = elf.endian();
  db.elfClass    = elf.elfClass();
  db.addressSize = elf.elfClass() / 8;
  db.machine     = elf.machine();
  db.machineName = elf.machineName();

  if (elf.hasCompressedDebug()) {
    db.warnings << QStringLiteral("compressed debug sections are not supported, link without --compress-debug-sections");
  }

  if (elf.hasDebugInfo() && !elf.hasCompressedDebug()) {
    QString dwarfError;
    if (!DwarfReader().read(path, db, &dwarfError)) {
      db.warnings << dwarfError;
    }
  }
  else if (!elf.hasDebugInfo()) {
    db.warnings << QStringLiteral("no debug information (compile with -g), only symbol table objects are available");
  }

  // symbol table objects
  QHash<QString, const ElfSymbol*> symByName;
  for (const ElfSymbol& s : elf.objects()) {
    if (!symByName.contains(s.name) || s.global) {
      symByName.insert(s.name, &s);
    }
  }

  // drop DWARF variables at address 0 without a matching symbol: removed by the linker (gc-sections)
  std::vector<Variable> vars;
  vars.reserve(db.variables.size());
  QSet<std::uint64_t> dwarfAddresses;
  for (Variable& v : db.variables) {
    if (v.address == 0) {
      const ElfSymbol* s = symByName.value(v.name, nullptr);
      if (!s || s->address != 0) {
        continue;
      }
    }
    dwarfAddresses.insert(v.address);
    vars.push_back(std::move(v));
  }
  db.variables = std::move(vars);

  // objects without debug info: raw byte arrays of the symbol size
  int byteType = -1;
  for (const ElfSymbol& s : elf.objects()) {
    if (dwarfAddresses.contains(s.address)) {
      continue;
    }
    if (byteType < 0) {
      Type b;
      b.kind = TypeKind::Base;
      b.name = QStringLiteral("uint8_t");
      b.size = 1;
      b.enc  = Encoding::Unsigned;
      byteType = db.addType(b);
    }
    Type arr;
    arr.kind   = TypeKind::Array;
    arr.target = byteType;
    arr.count  = s.size;
    arr.size   = s.size;
    Variable v;
    v.name       = util::demangled(s.name);   // C++ vtables, guard variables ... (no debug info)
    v.address    = s.address;
    v.type       = db.addType(arr);
    v.external   = s.global;
    v.symtabOnly = true;
    db.variables.push_back(std::move(v));
    dwarfAddresses.insert(s.address);
  }

  for (Variable& v : db.variables) {
    v.address = targetAddress(db.machine, v.address);
  }

  db.finalize();
  return true;
}

} // namespace core
