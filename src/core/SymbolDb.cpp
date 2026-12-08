// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SymbolDb.h"

#include <QFileInfo>

namespace core {

namespace {
  const Type voidType { TypeKind::Void, QStringLiteral("void"), 0, Encoding::None, -1, 0, false, {}, {} };
  constexpr int maxStripDepth = 64;

  // Splits "a.b[3].c" positions: returns the positions of '.' and '[' outside of <...> and (...)
  std::vector<int> pathCutPositions(const QString& path)
  {
    std::vector<int> cuts;
    int depth = 0;
    for (int i = 0; i < path.size(); ++i) {
      const QChar c = path.at(i);
      if (c == '<' || c == '(') {
        ++depth;
      }
      else if ((c == '>' || c == ')') && depth > 0) {
        --depth;
      }
      else if (depth == 0 && (c == '.' || c == '[')) {
        cuts.push_back(i);
      }
    }
    return cuts;
  }

  bool parseIndex(const QString& s, std::uint64_t& v)
  {
    bool ok = false;
    const QString t = s.trimmed();
    if (t.startsWith("0x", Qt::CaseInsensitive)) {
      v = t.mid(2).toULongLong(&ok, 16);
    }
    else {
      v = t.toULongLong(&ok, 10);
    }
    return ok;
  }
}


int SymbolDb::addType(const Type& t)
{
  types.push_back(t);
  return static_cast<int>(types.size()) - 1;
}


const Type& SymbolDb::type(int id) const
{
  if (id < 0 || id >= static_cast<int>(types.size())) {
    return voidType;
  }
  return types[static_cast<std::size_t>(id)];
}


int SymbolDb::strip(int id) const
{
  for (int depth = 0; id >= 0 && depth < maxStripDepth; ++depth) {
    const Type& t = type(id);
    switch (t.kind) {
      case TypeKind::Typedef :
      case TypeKind::Const :
      case TypeKind::Volatile :
      case TypeKind::Qualifier :
        id = t.target;
        break;
      case TypeKind::Struct :
      case TypeKind::Class :
      case TypeKind::Union :
      case TypeKind::Enum :
        if (t.declaration && t.target >= 0) {
          id = t.target;
          break;
        }
        return id;
      default :
        return id;
    }
  }
  return id;
}


QString SymbolDb::typeName(int id) const
{
  if (id < 0) {
    return QStringLiteral("void");
  }
  const Type& t = type(id);
  const QString anon = QStringLiteral("{anonymous}");
  switch (t.kind) {
    case TypeKind::Void :
      return t.name.isEmpty() ? QStringLiteral("void") : t.name;
    case TypeKind::Base :
    case TypeKind::Typedef :
      return t.name;
    case TypeKind::Enum :
      return QStringLiteral("enum ") + (t.name.isEmpty() ? anon : t.name);
    case TypeKind::Struct :
      return QStringLiteral("struct ") + (t.name.isEmpty() ? anon : t.name);
    case TypeKind::Class :
      return QStringLiteral("class ") + (t.name.isEmpty() ? anon : t.name);
    case TypeKind::Union :
      return QStringLiteral("union ") + (t.name.isEmpty() ? anon : t.name);
    case TypeKind::Pointer : {
      if (type(strip(t.target)).kind == TypeKind::Function) {
        return QStringLiteral("function*");
      }
      return typeName(t.target) + (t.name.isEmpty() ? QStringLiteral("*") : t.name);
    }
    case TypeKind::Const :
    case TypeKind::Volatile : {
      const QString q = t.kind == TypeKind::Const ? QStringLiteral("const") : QStringLiteral("volatile");
      const Type& target = type(t.target);
      if (target.kind == TypeKind::Pointer) {
        return typeName(t.target) + QChar(' ') + q;   // char* const
      }
      if (target.kind == TypeKind::Array) {
        // a qualified array has qualified elements: name it once ("const uint8_t[4]")
        int elem = t.target;
        for (int depth = 0; depth < maxStripDepth && type(elem).kind == TypeKind::Array; ++depth) {
          elem = type(elem).target;
        }
        for (int depth = 0; depth < maxStripDepth && elem >= 0; ++depth) {
          const Type& e = type(elem);
          if (e.kind == t.kind) {
            return typeName(t.target);
          }
          if (e.kind != TypeKind::Const && e.kind != TypeKind::Volatile && e.kind != TypeKind::Qualifier) {
            break;
          }
          elem = e.target;
        }
      }
      return q + QChar(' ') + typeName(t.target);
    }
    case TypeKind::Qualifier :
      return t.name + QChar(' ') + typeName(t.target);
    case TypeKind::Array : {
      QString dims;
      int cur = id;
      for (int depth = 0; depth < maxStripDepth && type(cur).kind == TypeKind::Array; ++depth) {
        const Type& a = type(cur);
        dims += QChar('[') + (a.count ? QString::number(a.count) : QString()) + QChar(']');
        cur = a.target;
      }
      return typeName(cur) + dims;
    }
    case TypeKind::Function :
      return QStringLiteral("function");
    case TypeKind::Unknown :
      break;
  }
  return t.name.isEmpty() ? QStringLiteral("?") : t.name;
}


std::uint64_t SymbolDb::sizeOf(int id) const
{
  const int s = strip(id);
  const Type& t = type(s);
  if (t.kind == TypeKind::Pointer && t.size == 0) {
    return static_cast<std::uint64_t>(addressSize);
  }
  if (t.kind == TypeKind::Array && t.size == 0 && t.count) {
    return t.count * sizeOf(t.target);
  }
  return t.size;
}


bool SymbolDb::isScalar(int id) const
{
  const Type& t = type(strip(id));
  switch (t.kind) {
    case TypeKind::Base :
    case TypeKind::Enum :
    case TypeKind::Pointer :
      return true;
    default :
      return false;
  }
}


bool SymbolDb::isCharArray(int id) const
{
  const Type& t = type(strip(id));
  if (t.kind != TypeKind::Array || t.count == 0) {
    return false;
  }
  return isPlainChar(t.target);
}


bool SymbolDb::isPlainChar(int id) const
{
  // "char" / "char8_t" only: int8_t and uint8_t (signed / unsigned char) are numbers
  const Type& e = type(strip(id));
  return e.kind == TypeKind::Base && e.size == 1 &&
         (e.enc == Encoding::SignedChar || e.enc == Encoding::UnsignedChar) &&
         (e.name == QLatin1String("char") || e.name == QLatin1String("char8_t"));
}


bool SymbolDb::hasChildren(int id) const
{
  const Type& t = type(strip(id));
  switch (t.kind) {
    case TypeKind::Struct :
    case TypeKind::Class :
    case TypeKind::Union :
      return !t.members.empty();
    case TypeKind::Array :
      return t.count > 0;
    default :
      return false;
  }
}


int SymbolDb::findVariable(const QString& name) const
{
  return varIndex_.value(name, -1);
}


bool SymbolDb::findMember(int typeId, const QString& name, std::uint64_t& offset, Member& found) const
{
  const Type& t = type(strip(typeId));
  for (const Member& m : t.members) {
    if (!m.name.isEmpty() && m.name == name) {
      offset = m.offset;
      found  = m;
      return true;
    }
  }
  // anonymous struct/union members and base classes
  for (const Member& m : t.members) {
    if (m.name.isEmpty() || m.isBase) {
      std::uint64_t sub = 0;
      if (findMember(m.type, name, sub, found)) {
        offset = m.offset + sub;
        return true;
      }
    }
  }
  return false;
}


Location SymbolDb::variableLocation(int index) const
{
  Location loc;
  if (index < 0 || index >= static_cast<int>(variables.size())) {
    loc.error = QStringLiteral("unknown variable");
    return loc;
  }
  const Variable& v = variables[static_cast<std::size_t>(index)];
  loc.ok      = true;
  loc.path    = v.name;
  loc.address = v.address;
  loc.type    = v.type;
  loc.size    = sizeOf(v.type);
  return loc;
}


Location SymbolDb::resolve(const QString& symbolPath) const
{
  const QString spath = symbolPath.trimmed();
  Location loc;
  loc.path = spath;

  // longest variable name prefix (variable names may contain '.' e.g. "x@file.c")
  const std::vector<int> cuts = pathCutPositions(spath);
  int var    = findVariable(spath);
  int restAt = static_cast<int>(spath.size());
  for (auto it = cuts.rbegin(); var < 0 && it != cuts.rend(); ++it) {
    var = findVariable(spath.left(*it));
    if (var >= 0) {
      restAt = *it;
    }
  }
  if (var < 0) {
    loc.error = QStringLiteral("unknown symbol");
    return loc;
  }

  Location cur = variableLocation(var);
  cur.path = spath;
  int i = restAt;
  while (i < spath.size()) {
    if (cur.bitSize) {
      loc.error = QStringLiteral("bitfield has no members");
      return loc;
    }
    const QChar c = spath.at(i);
    if (c == '.') {
      // member name until the next '.' or '[' outside of <...>
      int j = i + 1;
      int depth = 0;
      for (; j < spath.size(); ++j) {
        const QChar d = spath.at(j);
        if (d == '<' || d == '(') ++depth;
        else if ((d == '>' || d == ')') && depth > 0) --depth;
        else if (depth == 0 && (d == '.' || d == '[')) break;
      }
      const QString name = spath.mid(i + 1, j - i - 1);
      std::uint64_t off = 0;
      Member m;
      if (name.isEmpty() || !findMember(cur.type, name, off, m)) {
        loc.error = QStringLiteral("no member '%1'").arg(name);
        return loc;
      }
      cur.address  += off;
      cur.type      = m.type;
      cur.bitSize   = m.bitSize;
      cur.bitOffset = m.bitOffset;
      i = j;
    }
    else if (c == '[') {
      const int close = spath.indexOf(']', i);
      std::uint64_t idx = 0;
      if (close < 0 || !parseIndex(spath.mid(i + 1, close - i - 1), idx)) {
        loc.error = QStringLiteral("invalid index");
        return loc;
      }
      const Type& a = type(strip(cur.type));
      if (a.kind != TypeKind::Array) {
        loc.error = QStringLiteral("not an array");
        return loc;
      }
      if (a.count && idx >= a.count) {
        loc.error = QStringLiteral("index out of range");
        return loc;
      }
      cur.address += idx * sizeOf(a.target);
      cur.type     = a.target;
      i = close + 1;
    }
    else {
      loc.error = QStringLiteral("invalid path");
      return loc;
    }
  }

  cur.ok   = true;
  cur.size = cur.bitSize ? (cur.bitOffset + cur.bitSize + 7U) / 8U : sizeOf(cur.type);
  return cur;
}


std::uint64_t SymbolDb::childCount(const Location& parent) const
{
  if (parent.bitSize) {
    return 0;
  }
  const Type& t = type(strip(parent.type));
  switch (t.kind) {
    case TypeKind::Struct :
    case TypeKind::Class :
    case TypeKind::Union :
      return t.members.size();
    case TypeKind::Array :
      return t.count;
    default :
      return 0;
  }
}


std::vector<ChildLocation> SymbolDb::children(const Location& parent, std::uint64_t first, std::uint64_t count) const
{
  std::vector<ChildLocation> out;
  if (parent.bitSize) {
    return out;
  }
  const Type& t = type(strip(parent.type));
  switch (t.kind) {
    case TypeKind::Struct :
    case TypeKind::Class :
    case TypeKind::Union : {
      for (const Member& m : t.members) {
        ChildLocation c;
        c.label = m.isBase ? m.name : (m.name.isEmpty() ? QStringLiteral("(anonymous)") : m.name);
        c.loc.ok        = true;
        c.loc.path      = m.name.isEmpty() ? parent.path : parent.path + QChar('.') + m.name;
        c.loc.address   = parent.address + m.offset;
        c.loc.type      = m.type;
        c.loc.bitSize   = m.bitSize;
        c.loc.bitOffset = m.bitOffset;
        c.loc.size      = m.bitSize ? (m.bitOffset + m.bitSize + 7U) / 8U : sizeOf(m.type);
        out.push_back(std::move(c));
      }
      break;
    }
    case TypeKind::Array : {
      const std::uint64_t esize = sizeOf(t.target);
      const std::uint64_t end   = (count > t.count - std::min(first, t.count)) ? t.count : first + count;
      for (std::uint64_t i = first; i < end; ++i) {
        ChildLocation c;
        c.label = QStringLiteral("[%1]").arg(i);
        c.loc.ok      = true;
        c.loc.path    = parent.path + c.label;
        c.loc.address = parent.address + i * esize;
        c.loc.type    = t.target;
        c.loc.size    = esize;
        out.push_back(std::move(c));
      }
      break;
    }
    default :
      break;
  }
  return out;
}


std::vector<Location> SymbolDb::leaves(const Location& parent, std::size_t maxCount) const
{
  std::vector<Location> out;
  std::vector<Location> stack { parent };
  while (!stack.empty() && out.size() < maxCount) {
    Location cur = stack.back();
    stack.pop_back();
    if (cur.bitSize || isScalar(cur.type) || isCharArray(cur.type) || !hasChildren(cur.type)) {
      if (cur.size > 0) {
        out.push_back(cur);
      }
      continue;
    }
    std::vector<ChildLocation> ch = children(cur);
    for (auto it = ch.rbegin(); it != ch.rend(); ++it) {   // keep member order (stack)
      stack.push_back(it->loc);
    }
  }
  return out;
}


void SymbolDb::finalize()
{
  // link incomplete struct/class/union/enum declarations to a complete definition of the same name
  QHash<QString, int> complete;
  for (std::size_t i = 0; i < types.size(); ++i) {
    const Type& t = types[i];
    if ((t.kind == TypeKind::Struct || t.kind == TypeKind::Class || t.kind == TypeKind::Union ||
         t.kind == TypeKind::Enum) && !t.declaration && !t.name.isEmpty()) {
      const QString key = QString::number(static_cast<int>(t.kind)) + QChar(':') + t.name;
      if (!complete.contains(key)) {
        complete.insert(key, static_cast<int>(i));
      }
    }
  }
  for (Type& t : types) {
    if (t.declaration && !t.name.isEmpty() && t.target < 0) {
      const QString key = QString::number(static_cast<int>(t.kind)) + QChar(':') + t.name;
      t.target = complete.value(key, -1);
    }
  }

  // unique variable names: file statics get "@file", remaining duplicates "#n"
  QHash<QString, int> count;
  for (const Variable& v : variables) {
    count[v.name]++;
  }
  for (Variable& v : variables) {
    if (count.value(v.name) > 1 && !v.external && !v.file.isEmpty()) {
      v.name += QChar('@') + QFileInfo(v.file).fileName();
    }
  }
  count.clear();
  QHash<QString, int> seen;
  for (const Variable& v : variables) {
    count[v.name]++;
  }
  for (Variable& v : variables) {
    if (count.value(v.name) > 1) {
      const int n = ++seen[v.name];
      if (n > 1) {
        v.name += QStringLiteral("#%1").arg(n);
      }
    }
  }

  varIndex_.clear();
  varIndex_.reserve(static_cast<qsizetype>(variables.size()));
  for (std::size_t i = 0; i < variables.size(); ++i) {
    varIndex_.insert(variables[i].name, static_cast<int>(i));
  }
}


void SymbolDb::clear()
{
  *this = SymbolDb();
}

} // namespace core
