// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "ActionButton.h"

#include <array>

namespace core {

namespace {

  struct AddressType
  {
    const char*   name;
    ValueKind     kind;
    std::uint32_t size;
  };

  constexpr std::array<AddressType, 10> addressTypes { {
    { "uint8",  ValueKind::Unsigned, 1 },
    { "uint16", ValueKind::Unsigned, 2 },
    { "uint32", ValueKind::Unsigned, 4 },
    { "uint64", ValueKind::Unsigned, 8 },
    { "int8",   ValueKind::Signed,   1 },
    { "int16",  ValueKind::Signed,   2 },
    { "int32",  ValueKind::Signed,   4 },
    { "int64",  ValueKind::Signed,   8 },
    { "float",  ValueKind::Float,    4 },
    { "double", ValueKind::Float,    8 },
  } };

  const AddressType* findAddressType(const QString& name)
  {
    for (const AddressType& t : addressTypes) {
      if (name == QLatin1String(t.name)) {
        return &t;
      }
    }
    return nullptr;
  }

  bool isHexDigit(QChar c)
  {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
  }

  bool isDecDigit(QChar c)
  {
    return c >= '0' && c <= '9';
  }

  bool allOf(const QString& s, bool (*pred)(QChar))
  {
    for (const QChar c : s) {
      if (!pred(c)) {
        return false;
      }
    }
    return !s.isEmpty();
  }
}


bool ActionButton::isAddress(std::uint64_t* address) const
{
  const QString t = target.trimmed();
  bool ok = false;
  std::uint64_t a = 0;
  if (t.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
    const QString digits = t.mid(2);
    if (allOf(digits, isHexDigit)) {
      a = digits.toULongLong(&ok, 16);
    }
  }
  else if (allOf(t, isDecDigit)) {
    a = t.toULongLong(&ok, 10);
  }
  if (ok && address) {
    *address = a;
  }
  return ok;
}


QStringList ActionButton::typeNames()
{
  QStringList names;
  for (const AddressType& t : addressTypes) {
    names << QString::fromLatin1(t.name);
  }
  return names;
}


ActionTarget ActionButton::prepare(const SymbolDb* db) const
{
  ActionTarget r;
  const QString t = target.trimmed();
  if (t.isEmpty()) {
    r.error = QStringLiteral("no target");
    return r;
  }

  std::uint64_t address = 0;
  if (isAddress(&address)) {
    const AddressType* at = findAddressType(type);
    if (!at) {
      r.error = type.isEmpty() ? QStringLiteral("an address needs a type")
                               : QStringLiteral("unknown type '%1'").arg(type);
      return r;
    }
    r.loc.ok      = true;
    r.loc.path    = t;
    r.loc.address = address;
    r.loc.size    = at->size;
    r.spec.kind     = at->kind;
    r.spec.size     = at->size;
    r.spec.isSigned = at->kind == ValueKind::Signed;
    r.spec.endian   = db ? db->endian : util::Endian::Little;
    r.typeName      = type;
  }
  else if (isDecDigit(t.front())) {
    r.error = QStringLiteral("invalid address");
    return r;
  }
  else {
    if (!db) {
      r.error = QStringLiteral("no ELF loaded");
      return r;
    }
    r.loc = db->resolve(t);
    if (!r.loc.ok) {
      r.error = r.loc.error;
      return r;
    }
    r.spec     = ValueSpec::fromLocation(*db, r.loc);
    r.typeName = db->typeName(r.loc.type);
    if (r.loc.bitSize) {
      r.typeName += QStringLiteral(" : %1").arg(r.loc.bitSize);
    }
    if (!r.spec.writable()) {
      r.error = r.loc.bitSize ? QStringLiteral("bitfields cannot be written") : QStringLiteral("not writable");
      return r;
    }
  }
  r.resolved = true;

  if (value.trimmed().isEmpty()) {
    r.error = QStringLiteral("no value");
    return r;
  }
  QString error;
  if (!ValueCodec::parse(r.spec, value, DisplayFormat::Auto, &r.mem, &error)) {
    r.error = QStringLiteral("value: %1").arg(error);
    r.mem.clear();
    return r;
  }
  r.ok = true;
  return r;
}


QString ActionButton::text() const
{
  const QString l = label.trimmed();
  return l.isEmpty() ? target.trimmed() : l;
}


QJsonObject ActionButton::toJson() const
{
  QJsonObject obj {
    { "label",  label },
    { "target", target },
    { "value",  value },
    { "color",  color },
    { "icon",   icon }
  };
  if (isAddress()) {
    obj.insert("type", type);   // a symbol brings its type from the ELF
  }
  for (auto it = extra.begin(); it != extra.end(); ++it) {
    if (!obj.contains(it.key())) {
      obj.insert(it.key(), it.value());
    }
  }
  return obj;
}


ActionButton ActionButton::fromJson(const QJsonObject& obj)
{
  ActionButton a;
  a.label  = obj.value("label").toString();
  a.target = obj.value("target").toString().trimmed();
  a.type   = obj.value("type").toString().trimmed();
  a.value  = obj.value("value").toString();
  a.color  = obj.value("color").toString(QString::fromLatin1(defaultColor));
  a.icon   = obj.value("icon").toString();
  if (!a.isAddress()) {
    a.type.clear();
  }
  a.extra = obj;
  for (const char* k : { "label", "target", "type", "value", "color", "icon" }) {
    a.extra.remove(QLatin1String(k));
  }
  return a;
}

} // namespace core
