// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Symbol database: target variables and their type graph, built from ELF/DWARF.
// Resolves symbol paths like "ns::g_motor.cfg.speed", "buf[3]" or "matrix[1][2].x"
// to (address, type, bitfield).

#ifndef SDM_CORE_SYMBOLDB_H
#define SDM_CORE_SYMBOLDB_H

#include "util/ByteOrder.h"

#include <QHash>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <vector>

namespace core {

enum class TypeKind : std::uint8_t {
  Void,
  Base,       // int, float, bool, char ...
  Enum,
  Pointer,    // pointer, reference, pointer to member
  Struct,
  Class,
  Union,
  Array,      // one dimension, multi-dim arrays are nested
  Typedef,
  Const,
  Volatile,
  Qualifier,  // restrict, _Atomic ... (transparent, name holds the keyword)
  Function,
  Unknown
};

enum class Encoding : std::uint8_t {
  None,
  Signed,
  Unsigned,
  SignedChar,
  UnsignedChar,
  Bool,
  Float,
  Address     // pointer value
};


struct Member
{
  QString       name;            // empty for anonymous struct/union members
  int           type      = -1;
  std::uint64_t offset    = 0;   // byte offset in the parent (for bitfields: byte holding the first bit)
  std::uint32_t bitSize   = 0;   // 0 = no bitfield
  std::uint32_t bitOffset = 0;   // bitfield: bit position relative to offset, DWARF4 data_bit_offset semantics
  bool          isBase    = false;   // C++ base class sub-object
};


struct Enumerator
{
  QString       name;
  std::uint64_t value = 0;   // masked to the enum size
};


struct Type
{
  TypeKind      kind   = TypeKind::Unknown;
  QString       name;
  std::uint64_t size   = 0;
  Encoding      enc    = Encoding::None;
  int           target = -1;     // typedef/cv/pointer/array element/enum underlying; struct decl -> definition
  std::uint64_t count  = 0;      // array element count (0 = unknown / flexible)
  bool          declaration = false;   // incomplete struct/class/union/enum
  std::vector<Member>     members;
  std::vector<Enumerator> enumerators;
};


struct Variable
{
  QString       name;            // qualified, unique: "ns::var", "func::s_count", "s_buf@file.c"
  std::uint64_t address = 0;
  int           type    = -1;
  QString       file;            // compilation unit
  bool          external   = true;
  bool          symtabOnly = false;   // no debug info, raw bytes of the ELF symbol size
};


// A resolved symbol path
struct Location
{
  bool          ok        = false;
  QString       error;
  QString       path;
  std::uint64_t address   = 0;
  int           type      = -1;
  std::uint64_t size      = 0;
  std::uint32_t bitSize   = 0;   // bitfield
  std::uint32_t bitOffset = 0;
};


// A child element of a location (struct member, array element, base class)
struct ChildLocation
{
  QString  label;     // display name: "speed", "[3]", "BaseClass", "(anonymous)"
  Location loc;
};


class SymbolDb
{
public:
  // target information
  util::Endian  endian      = util::Endian::Little;
  int           addressSize = 4;
  int           elfClass    = 32;
  int           machine     = 0;
  QString       machineName;
  QString       path;
  QStringList   warnings;

  std::vector<Type>     types;
  std::vector<Variable> variables;

  int addType(const Type& t);
  const Type& type(int id) const;

  // Skips typedefs, cv qualifiers and resolves struct declarations to their definition
  int strip(int id) const;

  QString typeName(int id) const;
  std::uint64_t sizeOf(int id) const;

  // Scalar = value type that can be shown as one value (base, enum, pointer)
  bool isScalar(int id) const;
  // Character array (shown as a string): array of plain char
  bool isCharArray(int id) const;
  // Plain char (shown as a character), not signed/unsigned char as used by int8_t/uint8_t
  bool isPlainChar(int id) const;
  // Can be expanded in the tree (struct/class/union with members, array with elements)
  bool hasChildren(int id) const;

  // Variable by its unique name, -1 if not found
  int findVariable(const QString& name) const;

  // Resolve a symbol path to address/type
  Location resolve(const QString& path) const;

  // Location of a variable
  Location variableLocation(int index) const;

  // Children of a location: members (struct/class/union) or elements (array, first..first+count-1)
  std::vector<ChildLocation> children(const Location& parent, std::uint64_t first = 0,
                                      std::uint64_t count = ~0ULL) const;
  // Number of children (array elements or members)
  std::uint64_t childCount(const Location& parent) const;

  // Leaf locations below parent (scalars, char arrays, bitfields), depth first, at most maxCount
  std::vector<Location> leaves(const Location& parent, std::size_t maxCount) const;

  // Builds lookup tables, makes variable names unique, links struct declarations; call after filling
  void finalize();

  void clear();

private:
  // member path element lookup (searches anonymous members recursively)
  bool findMember(int typeId, const QString& name, std::uint64_t& offset, Member& found) const;

  QHash<QString, int> varIndex_;
};

} // namespace core

#endif // SDM_CORE_SYMBOLDB_H
