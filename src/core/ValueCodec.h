// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Conversion between target memory images and display / input text.

#ifndef SDM_CORE_VALUECODEC_H
#define SDM_CORE_VALUECODEC_H

#include "SymbolDb.h"
#include "util/ByteOrder.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <vector>

namespace core {

enum class DisplayFormat : std::uint8_t { Auto, Dec, Hex, Bin, Char };

QString displayFormatName(DisplayFormat f);                 // "auto", "dec", ...
DisplayFormat displayFormatFromName(const QString& name);   // unknown -> Auto
QStringList displayFormatNames();


enum class ValueKind : std::uint8_t {
  Signed,
  Unsigned,
  Float,
  Bool,
  Enum,
  Pointer,
  Char,     // single character (plain char, char8_t; signed/unsigned char are numbers)
  String,   // character array
  Bytes     // anything else: raw bytes (structs without members, unknown types, symtab objects)
};


struct ValueSpec
{
  ValueKind     kind      = ValueKind::Bytes;
  std::uint32_t size      = 0;   // bytes of the memory image
  std::uint32_t bitSize   = 0;   // bitfield width, 0 = no bitfield
  std::uint32_t bitOffset = 0;   // bitfield position (DWARF4 data_bit_offset semantics within the image)
  bool          isSigned  = false;   // enums and bitfields
  util::Endian  endian    = util::Endian::Little;
  std::vector<Enumerator> enumerators;

  // number of value bits
  unsigned bits() const { return bitSize ? bitSize : size * 8U; }
  // integer value is shown / parsed as signed
  bool signedInteger() const
  {
    return kind == ValueKind::Signed || ((kind == ValueKind::Enum || kind == ValueKind::Char) && isSigned);
  }
  bool writable() const;

  static ValueSpec fromLocation(const SymbolDb& db, const Location& loc);
};


class ValueCodec
{
public:
  // Display text of a memory image (mem.size() must be spec.size)
  static QString format(const ValueSpec& spec, const QByteArray& mem, DisplayFormat fmt);

  // Parse user input into a memory image of spec.size bytes. The format selects the
  // default radix; prefixes (0x, 0b, 'c', -) always work.
  static bool parse(const ValueSpec& spec, const QString& text, DisplayFormat fmt,
                    QByteArray* mem, QString* error);

  // Integer value of the image (bitfields extracted, not sign extended), up to 64 bits
  static std::uint64_t raw(const ValueSpec& spec, const QByteArray& mem);
};

} // namespace core

#endif // SDM_CORE_VALUECODEC_H
