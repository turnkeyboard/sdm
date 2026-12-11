// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Action button: writes a fixed value to a target with one click (e.g. a flag that triggers something).
// The target is a symbol path, whose type comes from the ELF, or an address with an explicit type.

#ifndef SDM_CORE_ACTIONBUTTON_H
#define SDM_CORE_ACTIONBUTTON_H

#include "SymbolDb.h"
#include "ValueCodec.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cstdint>

namespace core {

// A button's target, resolved against the symbol database, with the memory image of its value
struct ActionTarget
{
  bool       resolved = false;   // the target resolved to a writable location
  bool       ok       = false;   // resolved and the value parsed: the button can write
  QString    error;
  Location   loc;
  ValueSpec  spec;
  QString    typeName;           // ELF type ("uint8_t") or the type of an address target ("uint16")
  QByteArray mem;                // memory image of the value, spec.size bytes
};


struct ActionButton
{
  static constexpr const char* defaultColor = "#3ddc84";

  QString     label;
  QString     target;                 // symbol path ("g_cmd.reset") or address ("0x0000F010")
  QString     type;                   // address targets only ("uint16" ...); a symbol brings its type from the ELF
  QString     value;                  // input text as in the Value column: 1, 0x10, -5, 2.5, enum names ...
  QString     color = QString::fromLatin1(defaultColor);   // "#rrggbb"
  QString     icon;                   // glyph id of the built-in set, empty = none
  QJsonObject extra;                  // unknown JSON keys, written back unchanged

  // The target is an address: "0x" followed by hex digits, or decimal digits
  bool isAddress(std::uint64_t* address = nullptr) const;

  // Types of address targets: "uint8" ... "uint64", "int8" ... "int64", "float", "double"
  static QStringList typeNames();

  // Resolves the target (db may be nullptr: no ELF loaded) and parses the value
  ActionTarget prepare(const SymbolDb* db) const;

  // Text shown on the button: the label, or the target when there is no label
  QString text() const;

  QJsonObject toJson() const;
  static ActionButton fromJson(const QJsonObject& obj);

  bool operator==(const ActionButton&) const = default;
};

} // namespace core

#endif // SDM_CORE_ACTIONBUTTON_H
