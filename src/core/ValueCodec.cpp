// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "ValueCodec.h"

#include <QRegularExpression>

#include <cmath>
#include <cstring>
#include <limits>
#include <span>

namespace core {

namespace {

  std::span<const std::uint8_t> bytesOf(const QByteArray& a)
  {
    return { reinterpret_cast<const std::uint8_t*>(a.constData()), static_cast<std::size_t>(a.size()) };
  }

  QString hexValue(std::uint64_t v, unsigned bits)
  {
    const int digits = static_cast<int>((bits + 3U) / 4U);
    return QStringLiteral("0x") + QString::number(v, 16).toUpper().rightJustified(digits, QChar('0'));
  }

  QString binValue(std::uint64_t v, unsigned bits)
  {
    return QStringLiteral("0b") + QString::number(v, 2).rightJustified(static_cast<int>(bits), QChar('0'));
  }

  QString charText(std::uint64_t v)
  {
    const unsigned c = static_cast<unsigned>(v & 0xFFU);
    switch (c) {
      case 0    : return QStringLiteral("'\\0'");
      case '\n' : return QStringLiteral("'\\n'");
      case '\r' : return QStringLiteral("'\\r'");
      case '\t' : return QStringLiteral("'\\t'");
      case '\'' : return QStringLiteral("'\\''");
      case '\\' : return QStringLiteral("'\\\\'");
      default   : break;
    }
    if (c >= 0x20U && c < 0x7FU) {
      return QStringLiteral("'%1'").arg(QChar(c));
    }
    return QStringLiteral("'\\x%1'").arg(c, 2, 16, QChar('0'));
  }

  QString stringText(const QByteArray& mem)
  {
    QString s = QStringLiteral("\"");
    for (char ch : mem) {
      const unsigned c = static_cast<unsigned char>(ch);
      if (c == 0U) {
        break;
      }
      if (c == '"' || c == '\\') {
        s += QChar('\\');
        s += QChar(c);
      }
      else if (c == '\n') {
        s += QStringLiteral("\\n");
      }
      else if (c == '\r') {
        s += QStringLiteral("\\r");
      }
      else if (c == '\t') {
        s += QStringLiteral("\\t");
      }
      else if (c >= 0x20U && c < 0x7FU) {
        s += QChar(c);
      }
      else {
        s += QStringLiteral("\\x%1").arg(c, 2, 16, QChar('0'));
      }
    }
    s += QChar('"');
    return s;
  }

  QString bytesText(const QByteArray& mem, DisplayFormat fmt)
  {
    QStringList parts;
    parts.reserve(mem.size());
    for (char ch : mem) {
      const unsigned c = static_cast<unsigned char>(ch);
      parts << (fmt == DisplayFormat::Dec ? QString::number(c)
                                          : QStringLiteral("%1").arg(c, 2, 16, QChar('0')).toUpper());
    }
    return parts.join(QChar(' '));
  }

  // Parses an integer with optional sign and prefix. Returns magnitude and sign.
  bool parseInteger(QString t, DisplayFormat fmt, std::uint64_t& mag, bool& negative)
  {
    t = t.trimmed();
    t.remove(QChar('_'));
    negative = false;
    if (t.startsWith(QChar('-'))) {
      negative = true;
      t = t.mid(1).trimmed();
    }
    else if (t.startsWith(QChar('+'))) {
      t = t.mid(1).trimmed();
    }
    if (t.isEmpty()) {
      return false;
    }
    // character literal 'c' or '\n'
    if (t.size() >= 3 && t.startsWith(QChar('\'')) && t.endsWith(QChar('\''))) {
      const QString inner = t.mid(1, t.size() - 2);
      if (inner.size() == 1) {
        mag = inner.at(0).unicode();
        return mag < 256U;
      }
      if (inner == "\\0") { mag = 0;    return true; }
      if (inner == "\\n") { mag = '\n'; return true; }
      if (inner == "\\r") { mag = '\r'; return true; }
      if (inner == "\\t") { mag = '\t'; return true; }
      if (inner == "\\'") { mag = '\''; return true; }
      if (inner == "\\\\") { mag = '\\'; return true; }
      if (inner.startsWith("\\x")) {
        bool ok = false;
        mag = inner.mid(2).toULongLong(&ok, 16);
        return ok && mag < 256U;
      }
      return false;
    }
    bool ok = false;
    if (t.startsWith("0x", Qt::CaseInsensitive)) {
      mag = t.mid(2).toULongLong(&ok, 16);
    }
    else if (t.startsWith("0b", Qt::CaseInsensitive)) {
      mag = t.mid(2).toULongLong(&ok, 2);
    }
    else if (fmt == DisplayFormat::Hex) {
      mag = t.toULongLong(&ok, 16);
    }
    else if (fmt == DisplayFormat::Bin) {
      mag = t.toULongLong(&ok, 2);
    }
    else {
      mag = t.toULongLong(&ok, 10);
    }
    return ok;
  }

  void setError(QString* error, const QString& msg)
  {
    if (error) {
      *error = msg;
    }
  }

  // Writes an integer value into a memory image
  QByteArray storeInt(const ValueSpec& spec, std::uint64_t v)
  {
    QByteArray mem(static_cast<qsizetype>(spec.size), '\0');
    util::storeUInt(v, std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(mem.data()),
                                                static_cast<std::size_t>(mem.size())), spec.endian);
    return mem;
  }
}


QString displayFormatName(DisplayFormat f)
{
  switch (f) {
    case DisplayFormat::Auto : return QStringLiteral("auto");
    case DisplayFormat::Dec  : return QStringLiteral("dec");
    case DisplayFormat::Hex  : return QStringLiteral("hex");
    case DisplayFormat::Bin  : return QStringLiteral("bin");
    case DisplayFormat::Char : return QStringLiteral("char");
  }
  return QStringLiteral("auto");
}


DisplayFormat displayFormatFromName(const QString& name)
{
  const QString n = name.trimmed().toLower();
  if (n == "dec")  return DisplayFormat::Dec;
  if (n == "hex")  return DisplayFormat::Hex;
  if (n == "bin")  return DisplayFormat::Bin;
  if (n == "char") return DisplayFormat::Char;
  return DisplayFormat::Auto;
}


QStringList displayFormatNames()
{
  return { "auto", "dec", "hex", "bin", "char" };
}


bool ValueSpec::writable() const
{
  if (bitSize != 0U || size == 0U) {
    return false;   // bitfields need read-modify-write, not supported
  }
  if (kind == ValueKind::Float) {
    return size == 4U || size == 8U;
  }
  return true;
}


ValueSpec ValueSpec::fromLocation(const SymbolDb& db, const Location& loc)
{
  ValueSpec s;
  s.endian    = db.endian;
  s.size      = static_cast<std::uint32_t>(loc.size);
  s.bitSize   = loc.bitSize;
  s.bitOffset = loc.bitOffset;

  const Type& t = db.type(db.strip(loc.type));
  if (db.isCharArray(loc.type)) {
    s.kind = ValueKind::String;
    return s;
  }
  switch (t.kind) {
    case TypeKind::Base :
      switch (t.enc) {
        case Encoding::Signed       : s.kind = ValueKind::Signed; s.isSigned = true; break;
        case Encoding::Unsigned     : s.kind = ValueKind::Unsigned; break;
        case Encoding::SignedChar   : s.kind = db.isPlainChar(loc.type) ? ValueKind::Char : ValueKind::Signed; s.isSigned = true; break;
        case Encoding::UnsignedChar : s.kind = db.isPlainChar(loc.type) ? ValueKind::Char : ValueKind::Unsigned; break;
        case Encoding::Bool         : s.kind = ValueKind::Bool; break;
        case Encoding::Float        : s.kind = ValueKind::Float; break;
        case Encoding::Address      : s.kind = ValueKind::Pointer; break;
        case Encoding::None         : s.kind = ValueKind::Unsigned; break;
      }
      break;
    case TypeKind::Enum :
      s.kind        = ValueKind::Enum;
      s.isSigned    = t.enc == Encoding::Signed || t.enc == Encoding::SignedChar;
      s.enumerators = t.enumerators;
      break;
    case TypeKind::Pointer :
      s.kind = ValueKind::Pointer;
      break;
    default :
      s.kind = ValueKind::Bytes;
      break;
  }
  // integers wider than 64 bit are shown as bytes, also bitfields spanning more than 8 bytes (packed structs)
  if ((s.kind == ValueKind::Signed || s.kind == ValueKind::Unsigned || s.kind == ValueKind::Pointer ||
       s.kind == ValueKind::Enum || s.kind == ValueKind::Bool) && s.size > 8U) {
    s.kind = ValueKind::Bytes;
  }
  if (s.kind == ValueKind::Float && s.size != 4U && s.size != 8U) {
    s.kind = ValueKind::Bytes;
  }
  return s;
}


std::uint64_t ValueCodec::raw(const ValueSpec& spec, const QByteArray& mem)
{
  const auto bytes = bytesOf(mem);
  if (!spec.bitSize) {
    return util::loadUInt(bytes, spec.endian);   // uses the first 8 bytes at most
  }
  // bitfield: the image starts at the byte holding the first bit
  const std::size_t n = std::min<std::size_t>(bytes.size(), 8U);
  const std::uint64_t v = util::loadUInt(bytes.first(n), spec.endian);
  std::uint64_t r = 0;
  if (spec.endian == util::Endian::Little) {
    r = v >> spec.bitOffset;
  }
  else {
    const unsigned shift = static_cast<unsigned>(n * 8U) - spec.bitOffset - spec.bitSize;
    r = v >> shift;
  }
  return r & util::lowMask(spec.bitSize);
}


QString ValueCodec::format(const ValueSpec& spec, const QByteArray& mem, DisplayFormat fmt)
{
  if (mem.size() < static_cast<qsizetype>(spec.size) || spec.size == 0U) {
    return {};
  }
  const unsigned bits = spec.bits();

  switch (spec.kind) {
    case ValueKind::String :
      if (fmt == DisplayFormat::Hex || fmt == DisplayFormat::Dec) {
        return bytesText(mem, fmt);
      }
      return stringText(mem);

    case ValueKind::Bytes :
      return bytesText(mem, fmt);

    case ValueKind::Float : {
      const std::uint64_t r = raw(spec, mem);
      if (fmt == DisplayFormat::Hex) return hexValue(r, bits);
      if (fmt == DisplayFormat::Bin) return binValue(r, bits);
      if (spec.size == 4U) {
        float f = 0;
        const std::uint32_t u = static_cast<std::uint32_t>(r);
        std::memcpy(&f, &u, sizeof f);
        return QString::number(static_cast<double>(f), 'g', 9);
      }
      double d = 0;
      std::memcpy(&d, &r, sizeof d);
      return QString::number(d, 'g', 17);
    }

    default :
      break;
  }

  // integer kinds
  const std::uint64_t r = raw(spec, mem);
  const bool isSigned = spec.signedInteger();
  const QString decText = isSigned ? QString::number(util::signExtend(r, bits)) : QString::number(r);

  switch (fmt) {
    case DisplayFormat::Hex  : return hexValue(r, bits);
    case DisplayFormat::Bin  : return binValue(r, bits);
    case DisplayFormat::Dec  : return decText;
    case DisplayFormat::Char : return charText(r);
    case DisplayFormat::Auto : break;
  }

  switch (spec.kind) {
    case ValueKind::Bool :
      return r == 0 ? QStringLiteral("false") : (r == 1 ? QStringLiteral("true") : QStringLiteral("true (%1)").arg(r));
    case ValueKind::Enum :
      for (const Enumerator& e : spec.enumerators) {
        if ((e.value & util::lowMask(bits)) == r) {
          return e.name;
        }
      }
      return decText;
    case ValueKind::Pointer :
      return hexValue(r, bits);
    case ValueKind::Char :
      return charText(r) + QStringLiteral(" (") + decText + QChar(')');
    default :
      return decText;
  }
}


bool ValueCodec::parse(const ValueSpec& spec, const QString& textIn, DisplayFormat fmt, QByteArray* mem, QString* error)
{
  const QString text = textIn.trimmed();
  if (!spec.writable()) {
    setError(error, QStringLiteral("value is not writable"));
    return false;
  }
  if (text.isEmpty()) {
    setError(error, QStringLiteral("empty input"));
    return false;
  }
  const unsigned bits = spec.bits();

  switch (spec.kind) {
    case ValueKind::String : {
      QString s = text;
      if (s.size() >= 2 && s.startsWith(QChar('"')) && s.endsWith(QChar('"'))) {
        s = s.mid(1, s.size() - 2);
      }
      QByteArray out;
      for (int i = 0; i < s.size(); ++i) {
        QChar c = s.at(i);
        if (c == '\\' && i + 1 < s.size()) {
          const QChar n = s.at(++i);
          if (n == 'n') out += '\n';
          else if (n == 'r') out += '\r';
          else if (n == 't') out += '\t';
          else if (n == '0') out += '\0';
          else if (n == 'x' && i + 2 < s.size()) {
            bool ok = false;
            const int v = s.mid(i + 1, 2).toInt(&ok, 16);
            if (!ok) {
              setError(error, QStringLiteral("invalid \\x escape"));
              return false;
            }
            out += static_cast<char>(v);
            i += 2;
          }
          else out += n.toLatin1();
        }
        else {
          if (c.unicode() > 0xFF) {
            setError(error, QStringLiteral("only 8-bit characters are supported"));
            return false;
          }
          out += static_cast<char>(c.unicode());
        }
      }
      if (out.size() > static_cast<qsizetype>(spec.size)) {
        setError(error, QStringLiteral("text longer than %1 bytes").arg(spec.size));
        return false;
      }
      out.append(static_cast<qsizetype>(spec.size) - out.size(), '\0');
      *mem = out;
      return true;
    }

    case ValueKind::Bytes : {
      const QStringList parts = text.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
      if (parts.size() != static_cast<qsizetype>(spec.size)) {
        setError(error, QStringLiteral("%1 bytes expected").arg(spec.size));
        return false;
      }
      QByteArray out;
      for (const QString& p : parts) {
        bool ok = false;
        const unsigned v = p.startsWith("0x", Qt::CaseInsensitive) ? p.mid(2).toUInt(&ok, 16)
                         : fmt == DisplayFormat::Dec ? p.toUInt(&ok, 10) : p.toUInt(&ok, 16);
        if (!ok || v > 0xFFU) {
          setError(error, QStringLiteral("invalid byte '%1'").arg(p));
          return false;
        }
        out += static_cast<char>(v);
      }
      *mem = out;
      return true;
    }

    case ValueKind::Float : {
      std::uint64_t r = 0;
      if (fmt == DisplayFormat::Hex || fmt == DisplayFormat::Bin || text.startsWith("0x", Qt::CaseInsensitive) ||
          text.startsWith("0b", Qt::CaseInsensitive)) {
        bool neg = false;
        if (!parseInteger(text, fmt, r, neg) || neg || (bits < 64U && r > util::lowMask(bits))) {
          setError(error, QStringLiteral("invalid raw value"));
          return false;
        }
      }
      else {
        bool ok = false;
        const double d = text.toDouble(&ok);
        if (!ok) {
          setError(error, QStringLiteral("invalid number"));
          return false;
        }
        if (spec.size == 4U) {
          if (std::isfinite(d) && std::fabs(d) > static_cast<double>(std::numeric_limits<float>::max())) {
            setError(error, QStringLiteral("out of float range"));
            return false;
          }
          const float f = static_cast<float>(d);
          std::uint32_t u = 0;
          std::memcpy(&u, &f, sizeof u);
          r = u;
        }
        else {
          std::memcpy(&r, &d, sizeof r);
        }
      }
      *mem = storeInt(spec, r);
      return true;
    }

    case ValueKind::Bool : {
      const QString l = text.toLower();
      if (l == "true" || l == "on") {
        *mem = storeInt(spec, 1);
        return true;
      }
      if (l == "false" || l == "off") {
        *mem = storeInt(spec, 0);
        return true;
      }
      break;   // numeric input below
    }

    case ValueKind::Enum :
      for (const Enumerator& e : spec.enumerators) {
        if (e.name == text) {
          *mem = storeInt(spec, e.value);
          return true;
        }
      }
      break;

    default :
      break;
  }

  // integer kinds
  std::uint64_t mag = 0;
  bool negative = false;
  if (!parseInteger(text, fmt, mag, negative)) {
    setError(error, QStringLiteral("invalid number"));
    return false;
  }
  const bool isSigned = spec.signedInteger();
  const std::uint64_t umax = util::lowMask(bits);
  std::uint64_t v = 0;
  if (negative) {
    if (!isSigned) {
      setError(error, QStringLiteral("negative value for an unsigned type"));
      return false;
    }
    const std::uint64_t minMag = 1ULL << (bits - 1U);   // |INT_MIN|
    if (mag > minMag) {
      setError(error, QStringLiteral("out of range"));
      return false;
    }
    v = (~mag + 1U) & umax;
  }
  else {
    // signed decimal input must fit the positive range, hex/bin may use the full width
    const bool rawInput = text.startsWith("0x", Qt::CaseInsensitive) || text.startsWith("0b", Qt::CaseInsensitive) ||
                          fmt == DisplayFormat::Hex || fmt == DisplayFormat::Bin || text.startsWith(QChar('\''));
    const std::uint64_t max = (isSigned && !rawInput) ? (umax >> 1U) : umax;
    if (mag > max) {
      setError(error, QStringLiteral("out of range"));
      return false;
    }
    v = mag;
  }
  *mem = storeInt(spec, v);
  return true;
}

} // namespace core
