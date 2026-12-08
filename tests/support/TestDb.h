// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Builder for synthetic symbol databases in the tests.

#ifndef SDM_TEST_TESTDB_H
#define SDM_TEST_TESTDB_H

#include "core/SymbolDb.h"

#include <initializer_list>

namespace test {

struct TestDb
{
  core::SymbolDb db;

  int u8, i8, ch, u16, i16, u32, i32, u64, i64, f32, f64, boolean;

  explicit TestDb(util::Endian endian = util::Endian::Little, int addressSize = 4)
  {
    db.endian      = endian;
    db.addressSize = addressSize;
    db.elfClass    = addressSize == 8 ? 64 : 32;
    u8      = base("uint8_t", 1, core::Encoding::UnsignedChar);
    i8      = base("int8_t", 1, core::Encoding::SignedChar);
    ch      = base("char", 1, core::Encoding::SignedChar);
    u16     = base("uint16_t", 2, core::Encoding::Unsigned);
    i16     = base("int16_t", 2, core::Encoding::Signed);
    u32     = base("uint32_t", 4, core::Encoding::Unsigned);
    i32     = base("int32_t", 4, core::Encoding::Signed);
    u64     = base("uint64_t", 8, core::Encoding::Unsigned);
    i64     = base("int64_t", 8, core::Encoding::Signed);
    f32     = base("float", 4, core::Encoding::Float);
    f64     = base("double", 8, core::Encoding::Float);
    boolean = base("bool", 1, core::Encoding::Bool);
  }

  int base(const char* name, std::uint64_t size, core::Encoding enc)
  {
    core::Type t;
    t.kind = core::TypeKind::Base;
    t.name = QString::fromLatin1(name);
    t.size = size;
    t.enc  = enc;
    return db.addType(t);
  }

  int array(int elem, std::uint64_t count)
  {
    core::Type t;
    t.kind   = core::TypeKind::Array;
    t.target = elem;
    t.count  = count;
    return db.addType(t);
  }

  // const / volatile / pointer wrapper
  int wrap(core::TypeKind kind, int target)
  {
    core::Type t;
    t.kind   = kind;
    t.target = target;
    if (kind == core::TypeKind::Pointer) {
      t.size = static_cast<std::uint64_t>(db.addressSize);
      t.enc  = core::Encoding::Address;
    }
    return db.addType(t);
  }

  int typedefOf(const char* name, int target)
  {
    core::Type t;
    t.kind   = core::TypeKind::Typedef;
    t.name   = QString::fromLatin1(name);
    t.target = target;
    return db.addType(t);
  }

  int enumType(const char* name, int size, std::initializer_list<core::Enumerator> values, bool isSigned = false)
  {
    core::Type t;
    t.kind = core::TypeKind::Enum;
    t.name = QString::fromLatin1(name);
    t.size = static_cast<std::uint64_t>(size);
    t.enc  = isSigned ? core::Encoding::Signed : core::Encoding::Unsigned;
    t.enumerators.assign(values.begin(), values.end());
    return db.addType(t);
  }

  int record(core::TypeKind kind, const char* name, std::uint64_t size, std::initializer_list<core::Member> members)
  {
    core::Type t;
    t.kind = kind;
    t.name = QString::fromLatin1(name);
    t.size = size;
    t.members.assign(members.begin(), members.end());
    return db.addType(t);
  }

  static core::Member member(const char* name, int type, std::uint64_t offset,
                             std::uint32_t bitSize = 0, std::uint32_t bitOffset = 0)
  {
    core::Member m;
    m.name      = QString::fromLatin1(name);
    m.type      = type;
    m.offset    = offset;
    m.bitSize   = bitSize;
    m.bitOffset = bitOffset;
    return m;
  }

  int var(const QString& name, std::uint64_t address, int type, const QString& file = {}, bool external = true)
  {
    core::Variable v;
    v.name     = name;
    v.address  = address;
    v.type     = type;
    v.file     = file;
    v.external = external;
    db.variables.push_back(v);
    return static_cast<int>(db.variables.size()) - 1;
  }
};

} // namespace test

#endif
