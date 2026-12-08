// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "core/ValueCodec.h"

#include <QTest>

using namespace core;

namespace {

ValueSpec spec(ValueKind kind, std::uint32_t size, util::Endian e = util::Endian::Little, bool isSigned = false)
{
  ValueSpec s;
  s.kind     = kind;
  s.size     = size;
  s.endian   = e;
  s.isSigned = isSigned || kind == ValueKind::Signed;
  return s;
}

QByteArray bytes(std::initializer_list<int> b)
{
  QByteArray a;
  for (int v : b) {
    a.append(static_cast<char>(v));
  }
  return a;
}

QByteArray parsed(const ValueSpec& s, const QString& text, DisplayFormat fmt = DisplayFormat::Auto)
{
  QByteArray mem;
  QString err;
  if (!ValueCodec::parse(s, text, fmt, &mem, &err)) {
    return QByteArray("ERR");
  }
  return mem;
}

} // namespace


class TstCodec : public QObject
{
  Q_OBJECT

private slots:
  void formatNames()
  {
    for (const QString& n : displayFormatNames()) {
      QCOMPARE(displayFormatName(displayFormatFromName(n)), n);
    }
    QCOMPARE(displayFormatFromName("HEX"), DisplayFormat::Hex);
    QCOMPARE(displayFormatFromName("bogus"), DisplayFormat::Auto);
  }

  void integers()
  {
    const ValueSpec u16le = spec(ValueKind::Unsigned, 2);
    const ValueSpec u16be = spec(ValueKind::Unsigned, 2, util::Endian::Big);
    QCOMPARE(ValueCodec::format(u16le, bytes({ 0x34, 0x12 }), DisplayFormat::Auto), QString("4660"));
    QCOMPARE(ValueCodec::format(u16be, bytes({ 0x12, 0x34 }), DisplayFormat::Auto), QString("4660"));
    QCOMPARE(ValueCodec::format(u16le, bytes({ 0xAB, 0x00 }), DisplayFormat::Hex), QString("0x00AB"));
    QCOMPARE(ValueCodec::format(u16le, bytes({ 0x05, 0x00 }), DisplayFormat::Bin), QString("0b0000000000000101"));

    const ValueSpec i32 = spec(ValueKind::Signed, 4);
    QCOMPARE(ValueCodec::format(i32, bytes({ 0x2E, 0xFB, 0xFF, 0xFF }), DisplayFormat::Auto), QString("-1234"));
    QCOMPARE(ValueCodec::format(i32, bytes({ 0x2E, 0xFB, 0xFF, 0xFF }), DisplayFormat::Hex), QString("0xFFFFFB2E"));

    const ValueSpec i64be = spec(ValueKind::Signed, 8, util::Endian::Big);
    QCOMPARE(ValueCodec::format(i64be, bytes({ 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFB }), DisplayFormat::Auto),
             QString("-5"));
    const ValueSpec u64 = spec(ValueKind::Unsigned, 8);
    QCOMPARE(ValueCodec::format(u64, bytes({ 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }), DisplayFormat::Auto),
             QString("18446744073709551615"));
  }

  void floats()
  {
    const ValueSpec f = spec(ValueKind::Float, 4);
    QCOMPARE(ValueCodec::format(f, bytes({ 0x00, 0x00, 0x48, 0x41 }), DisplayFormat::Auto), QString("12.5"));
    QCOMPARE(ValueCodec::format(f, bytes({ 0x00, 0x00, 0x48, 0x41 }), DisplayFormat::Hex), QString("0x41480000"));
    const ValueSpec dbe = spec(ValueKind::Float, 8, util::Endian::Big);
    QCOMPARE(ValueCodec::format(dbe, bytes({ 0x40, 0x0A, 0, 0, 0, 0, 0, 0 }), DisplayFormat::Auto), QString("3.25"));

    QCOMPARE(parsed(f, "12.5"), bytes({ 0x00, 0x00, 0x48, 0x41 }));
    QCOMPARE(parsed(dbe, "3.25"), bytes({ 0x40, 0x0A, 0, 0, 0, 0, 0, 0 }));
    QCOMPARE(parsed(f, "abc"), QByteArray("ERR"));
  }

  void boolEnumChar()
  {
    const ValueSpec b = spec(ValueKind::Bool, 1);
    QCOMPARE(ValueCodec::format(b, bytes({ 0 }), DisplayFormat::Auto), QString("false"));
    QCOMPARE(ValueCodec::format(b, bytes({ 1 }), DisplayFormat::Auto), QString("true"));
    QCOMPARE(ValueCodec::format(b, bytes({ 3 }), DisplayFormat::Auto), QString("true (3)"));

    ValueSpec e = spec(ValueKind::Enum, 4, util::Endian::Little, true);
    e.enumerators = { { "IDLE", 0 }, { "RUN", 1 }, { "NEG", 0xFFFFFFFEULL } };
    QCOMPARE(ValueCodec::format(e, bytes({ 1, 0, 0, 0 }), DisplayFormat::Auto), QString("RUN"));
    QCOMPARE(ValueCodec::format(e, bytes({ 0xFE, 0xFF, 0xFF, 0xFF }), DisplayFormat::Auto), QString("NEG"));
    QCOMPARE(ValueCodec::format(e, bytes({ 0xFE, 0xFF, 0xFF, 0xFF }), DisplayFormat::Dec), QString("-2"));
    QCOMPARE(ValueCodec::format(e, bytes({ 7, 0, 0, 0 }), DisplayFormat::Auto), QString("7"));

    const ValueSpec c = spec(ValueKind::Char, 1, util::Endian::Little, true);
    QCOMPARE(ValueCodec::format(c, bytes({ 'A' }), DisplayFormat::Auto), QString("'A' (65)"));
    QCOMPARE(ValueCodec::format(c, bytes({ '\n' }), DisplayFormat::Char), QString("'\\n'"));
    QCOMPARE(parsed(c, "'B'"), bytes({ 'B' }));
    QCOMPARE(parsed(c, "-1"), bytes({ 0xFF }));
  }

  void strings()
  {
    const ValueSpec s = spec(ValueKind::String, 8);
    QCOMPARE(ValueCodec::format(s, QByteArray("M1\0\0\0\0\0\0", 8), DisplayFormat::Auto), QString("\"M1\""));
    QCOMPARE(ValueCodec::format(s, QByteArray("a\"\n\0\0\0\0\0", 8), DisplayFormat::Auto), QString("\"a\\\"\\n\""));
    QCOMPARE(ValueCodec::format(s, QByteArray("AB\0\0\0\0\0\0", 8), DisplayFormat::Hex),
             QString("41 42 00 00 00 00 00 00"));
    QCOMPARE(parsed(s, "\"hi\""), QByteArray("hi\0\0\0\0\0\0", 8));
    QCOMPARE(parsed(s, "\\x41"), QByteArray("A\0\0\0\0\0\0\0", 8));
    QCOMPARE(parsed(s, "123456789"), QByteArray("ERR"));
  }

  void bytesKind()
  {
    const ValueSpec r = spec(ValueKind::Bytes, 3);
    QCOMPARE(ValueCodec::format(r, bytes({ 0x01, 0xAB, 0xFF }), DisplayFormat::Auto), QString("01 AB FF"));
    QCOMPARE(ValueCodec::format(r, bytes({ 0x01, 0xAB, 0xFF }), DisplayFormat::Dec), QString("1 171 255"));
    QCOMPARE(parsed(r, "01 ab ff"), bytes({ 0x01, 0xAB, 0xFF }));
    QCOMPARE(parsed(r, "01 ab"), QByteArray("ERR"));
  }

  void bitfields()
  {
    // little endian: uint8_t a:3 (bit 0), b:5 (bit 3) in one byte
    ValueSpec a = spec(ValueKind::Unsigned, 1);
    a.bitSize = 3;
    ValueSpec b = a;
    b.bitSize   = 5;
    b.bitOffset = 3;
    const QByteArray le = bytes({ 5 | (17 << 3) });
    QCOMPARE(ValueCodec::format(a, le, DisplayFormat::Auto), QString("5"));
    QCOMPARE(ValueCodec::format(b, le, DisplayFormat::Auto), QString("17"));
    QVERIFY(!a.writable());

    // signed 4 bit field, value -3, little endian at bit 12 of a 16 bit unit
    ValueSpec d = spec(ValueKind::Signed, 2);
    d.bitSize   = 4;
    d.bitOffset = 12;
    QCOMPARE(ValueCodec::format(d, bytes({ 0x00, 0xD0 }), DisplayFormat::Auto), QString("-3"));

    // big endian: the first field starts at the MSB
    ValueSpec abe = spec(ValueKind::Unsigned, 1, util::Endian::Big);
    abe.bitSize = 3;
    ValueSpec bbe = abe;
    bbe.bitSize   = 5;
    bbe.bitOffset = 3;
    const QByteArray be = bytes({ (5 << 5) | 17 });
    QCOMPARE(ValueCodec::format(abe, be, DisplayFormat::Auto), QString("5"));
    QCOMPARE(ValueCodec::format(bbe, be, DisplayFormat::Auto), QString("17"));
  }

  void parseIntegers()
  {
    const ValueSpec u8 = spec(ValueKind::Unsigned, 1);
    QCOMPARE(parsed(u8, "255"), bytes({ 0xFF }));
    QCOMPARE(parsed(u8, "256"), QByteArray("ERR"));
    QCOMPARE(parsed(u8, "-1"), QByteArray("ERR"));
    QCOMPARE(parsed(u8, "0x7f"), bytes({ 0x7F }));
    QCOMPARE(parsed(u8, "7f", DisplayFormat::Hex), bytes({ 0x7F }));
    QCOMPARE(parsed(u8, "0b101"), bytes({ 5 }));
    QCOMPARE(parsed(u8, "x"), QByteArray("ERR"));

    const ValueSpec i16 = spec(ValueKind::Signed, 2);
    QCOMPARE(parsed(i16, "-32768"), bytes({ 0x00, 0x80 }));
    QCOMPARE(parsed(i16, "32767"), bytes({ 0xFF, 0x7F }));
    QCOMPARE(parsed(i16, "32768"), QByteArray("ERR"));
    QCOMPARE(parsed(i16, "-32769"), QByteArray("ERR"));
    QCOMPARE(parsed(i16, "0xFFFF"), bytes({ 0xFF, 0xFF }));   // hex may use the full width

    const ValueSpec u32be = spec(ValueKind::Unsigned, 4, util::Endian::Big);
    QCOMPARE(parsed(u32be, "0x11223344"), bytes({ 0x11, 0x22, 0x33, 0x44 }));

    ValueSpec e = spec(ValueKind::Enum, 1);
    e.enumerators = { { "OFF", 0 }, { "ON", 1 } };
    QCOMPARE(parsed(e, "ON"), bytes({ 1 }));
    QCOMPARE(parsed(e, "0"), bytes({ 0 }));

    const ValueSpec b = spec(ValueKind::Bool, 1);
    QCOMPARE(parsed(b, "true"), bytes({ 1 }));
    QCOMPARE(parsed(b, "false"), bytes({ 0 }));
  }

  void roundTrip()
  {
    const ValueSpec i32 = spec(ValueKind::Signed, 4, util::Endian::Big);
    for (const char* v : { "0", "-1", "2147483647", "-2147483648", "12345" }) {
      QCOMPARE(ValueCodec::format(i32, parsed(i32, v), DisplayFormat::Auto), QString(v));
    }
  }
};

QTEST_APPLESS_MAIN(TstCodec)
#include "tst_codec.moc"
