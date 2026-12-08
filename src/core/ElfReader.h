// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// ELF layer (libelf): file class, byte order, machine and the data objects of the symbol table.

#ifndef SDM_CORE_ELFREADER_H
#define SDM_CORE_ELFREADER_H

#include "util/ByteOrder.h"

#include <QString>

#include <cstdint>
#include <vector>

namespace core {

struct ElfSymbol
{
  QString       name;
  std::uint64_t address = 0;
  std::uint64_t size    = 0;
  bool          global  = false;
};


class ElfReader
{
public:
  bool load(const QString& path, QString* error = nullptr);

  int            elfClass() const { return class_; }     // 32 or 64
  util::Endian   endian() const   { return endian_; }
  int            machine() const  { return machine_; }
  QString        machineName() const;
  bool           hasDebugInfo() const { return hasDebugInfo_; }
  bool           hasCompressedDebug() const { return compressedDebug_; }

  // STT_OBJECT symbols with a size > 0 (data objects)
  const std::vector<ElfSymbol>& objects() const { return objects_; }

  static QString machineName(int machine);

private:
  int          class_   = 32;
  util::Endian endian_  = util::Endian::Little;
  int          machine_ = 0;
  bool         hasDebugInfo_    = false;
  bool         compressedDebug_ = false;
  std::vector<ElfSymbol> objects_;
};

} // namespace core

#endif // SDM_CORE_ELFREADER_H
