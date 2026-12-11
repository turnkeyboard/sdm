// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "TestDb.h"
#include "core/ActionButton.h"
#include "core/ReadPlanner.h"

#include <QJsonObject>
#include <QTest>

using namespace core;

namespace {

QByteArray bytes(std::initializer_list<int> b)
{
  QByteArray a;
  for (int v : b) {
    a.append(static_cast<char>(v));
  }
  return a;
}

ActionButton button(const char* target, const char* value, const char* type = "")
{
  ActionButton a;
  a.target = QString::fromLatin1(target);
  a.value  = QString::fromLatin1(value);
  a.type   = QString::fromLatin1(type);
  return a;
}

} // namespace


class TstActions : public QObject
{
  Q_OBJECT

  test::TestDb t_ { util::Endian::Little };
  test::TestDb big_ { util::Endian::Big };

private slots:
  void initTestCase()
  {
    t_.var("g_start", 0x1000, t_.u8);
    t_.var("g_speed", 0x1002, t_.i16);
    t_.var("odd32", 0x1101, t_.u32);
    t_.var("g_gain", 0x1104, t_.f32);
    t_.var("g_mode", 0x1108, t_.enumType("mode_t", 1, { { "MODE_OFF", 0 }, { "MODE_RUN", 2 } }));
    t_.var("buf", 0x2000, t_.array(t_.u8, 8));
    t_.var("app::g_cmd", 0x3000, t_.record(TypeKind::Struct, "cmd_t", 4,
                                           { test::TestDb::member("reset", t_.u8, 0),
                                             test::TestDb::member("level", t_.u16, 2),
                                             test::TestDb::member("lo", t_.u8, 1, 3, 0) }));
    t_.db.finalize();
    big_.var("g_word", 0x10, big_.u16);
    big_.db.finalize();
  }

  void isAddress()
  {
    std::uint64_t a = 0;
    QVERIFY(button("0x1F00", "").isAddress(&a));
    QCOMPARE(a, std::uint64_t(0x1F00));
    QVERIFY(button("0X1f00", "").isAddress(&a));
    QCOMPARE(a, std::uint64_t(0x1F00));
    QVERIFY(button("4096", "").isAddress(&a));
    QCOMPARE(a, std::uint64_t(4096));
    QVERIFY(button(" 0x10 ", "").isAddress());
    QVERIFY(!button("g_x", "").isAddress());
    QVERIFY(!button("0x", "").isAddress());
    QVERIFY(!button("0xZZ", "").isAddress());
    QVERIFY(!button("12ab", "").isAddress());
    QVERIFY(!button("", "").isAddress());
  }

  void resolveSymbols()
  {
    ActionTarget t = button("g_start", "1").prepare(&t_.db);
    QVERIFY2(t.ok, qPrintable(t.error));
    QCOMPARE(t.loc.address, std::uint64_t(0x1000));
    QCOMPARE(t.typeName, QString("uint8_t"));
    QCOMPARE(t.mem, bytes({ 1 }));

    t = button("app::g_cmd.level", "0x1234").prepare(&t_.db);   // struct member
    QVERIFY2(t.ok, qPrintable(t.error));
    QCOMPARE(t.loc.address, std::uint64_t(0x3002));
    QCOMPARE(t.mem, bytes({ 0x34, 0x12 }));                      // little endian image

    t = button("buf[3]", "7").prepare(&t_.db);                   // array element
    QVERIFY2(t.ok, qPrintable(t.error));
    QCOMPARE(t.loc.address, std::uint64_t(0x2003));
  }

  void resolveAddresses()
  {
    struct Case { const char* type; std::uint32_t size; ValueKind kind; };
    const Case cases[] = {
      { "uint8", 1, ValueKind::Unsigned }, { "uint16", 2, ValueKind::Unsigned }, { "uint32", 4, ValueKind::Unsigned },
      { "uint64", 8, ValueKind::Unsigned }, { "int8", 1, ValueKind::Signed }, { "int16", 2, ValueKind::Signed },
      { "int32", 4, ValueKind::Signed }, { "int64", 8, ValueKind::Signed }, { "float", 4, ValueKind::Float },
      { "double", 8, ValueKind::Float },
    };
    QCOMPARE(ActionButton::typeNames().size(), qsizetype(std::size(cases)));
    for (const Case& c : cases) {
      const ActionTarget t = button("0x4000", "1", c.type).prepare(&t_.db);
      QVERIFY2(t.ok, qPrintable(QStringLiteral("%1: %2").arg(c.type, t.error)));
      QCOMPARE(t.loc.address, std::uint64_t(0x4000));
      QCOMPARE(t.spec.size, c.size);
      QCOMPARE(t.spec.kind, c.kind);
      QCOMPARE(t.typeName, QString::fromLatin1(c.type));
    }

    // byte order of the ELF, little endian without an ELF
    QCOMPARE(button("0x10", "0x1234", "uint16").prepare(&big_.db).mem, bytes({ 0x12, 0x34 }));
    QCOMPARE(button("0x10", "0x1234", "uint16").prepare(nullptr).mem, bytes({ 0x34, 0x12 }));
    QVERIFY(button("16", "1", "uint8").prepare(nullptr).ok);   // decimal address
  }

  void symbolTypeComesFromElf()
  {
    ActionButton a = button("g_speed", "-2", "uint8");   // a type set anyway is ignored
    const ActionTarget t = a.prepare(&t_.db);
    QVERIFY2(t.ok, qPrintable(t.error));
    QCOMPARE(t.spec.size, std::uint32_t(2));
    QCOMPARE(t.typeName, QString("int16_t"));
    QCOMPARE(t.mem, bytes({ 0xFE, 0xFF }));
    QVERIFY(!a.toJson().contains("type"));
    QCOMPARE(button("0x10", "1", "uint16").toJson().value("type").toString(), QString("uint16"));
  }

  void errors()
  {
    const auto error = [this](const ActionButton& a, const SymbolDb* db) {
      const ActionTarget t = a.prepare(db);
      return t.ok ? QString() : t.error;
    };
    QCOMPARE(error(button("nope", "1"), &t_.db), QString("unknown symbol"));
    QCOMPARE(error(button("g_start", "1"), nullptr), QString("no ELF loaded"));
    QCOMPARE(error(button("app::g_cmd.lo", "1"), &t_.db), QString("bitfields cannot be written"));
    QCOMPARE(error(button("0x10", "1"), &t_.db), QString("an address needs a type"));
    QCOMPARE(error(button("0x10", "1", "word"), &t_.db), QString("unknown type 'word'"));
    QCOMPARE(error(button("12ab", "1"), &t_.db), QString("invalid address"));
    QCOMPARE(error(button("", "1"), &t_.db), QString("no target"));
    QCOMPARE(error(button("g_start", " "), &t_.db), QString("no value"));
    QVERIFY(error(button("g_start", "256"), &t_.db).startsWith("value: "));
    QVERIFY(error(button("g_start", "-1"), &t_.db).startsWith("value: "));

    // resolved, but the value does not parse
    const ActionTarget t = button("g_start", "x").prepare(&t_.db);
    QVERIFY(t.resolved);
    QVERIFY(!t.ok);
    QVERIFY(t.mem.isEmpty());
  }

  void writeRequests()
  {
    // aligned uint16 at an address: one type access, MSB first on the wire
    ActionTarget t = button("0x1002", "0x1234", "uint16").prepare(&t_.db);
    auto w = ReadPlanner::writeRequests(t.loc, t.spec, t.mem, ProtocolSettings {});
    QCOMPARE(w.size(), std::size_t(1));
    QVERIFY(w[0].write);
    QCOMPARE(w[0].acc, swdm::access::type);
    QCOMPARE(w[0].address, std::uint64_t(0x1002));
    QCOMPARE(w[0].length, std::uint8_t(2));
    QCOMPARE(w[0].data[0], std::uint8_t(0x12));
    QCOMPARE(w[0].data[1], std::uint8_t(0x34));

    // unaligned uint32: byte access in memory order
    t = button("odd32", "0x11223344").prepare(&t_.db);
    w = ReadPlanner::writeRequests(t.loc, t.spec, t.mem, ProtocolSettings {});
    QCOMPARE(w.size(), std::size_t(1));
    QCOMPARE(w[0].acc, swdm::access::byte);
    QCOMPARE(w[0].data[0], std::uint8_t(0x44));

    // float, enum name, negative int8
    t = button("g_gain", "1.5").prepare(&t_.db);
    QVERIFY2(t.ok, qPrintable(t.error));
    QCOMPARE(t.mem, bytes({ 0x00, 0x00, 0xC0, 0x3F }));
    t = button("g_mode", "MODE_RUN").prepare(&t_.db);
    QVERIFY2(t.ok, qPrintable(t.error));
    QCOMPARE(t.mem, bytes({ 2 }));
    t = button("0x20", "-1", "int8").prepare(&t_.db);
    QVERIFY2(t.ok, qPrintable(t.error));
    w = ReadPlanner::writeRequests(t.loc, t.spec, t.mem, ProtocolSettings {});
    QCOMPARE(w.size(), std::size_t(1));
    QCOMPARE(w[0].data[0], std::uint8_t(0xFF));
  }

  void json()
  {
    ActionButton a = button("0x0000F010", "1", "uint16");
    a.label = "Reset";
    a.color = "#e5484d";
    a.icon  = "power";
    a.extra.insert("shortcut", "F9");   // a key of a newer version
    const QJsonObject o = a.toJson();
    QCOMPARE(o.value("label").toString(), QString("Reset"));
    QCOMPARE(o.value("target").toString(), QString("0x0000F010"));
    QCOMPARE(o.value("value").toString(), QString("1"));
    QCOMPARE(o.value("color").toString(), QString("#e5484d"));
    QCOMPARE(o.value("icon").toString(), QString("power"));
    QCOMPARE(o.value("shortcut").toString(), QString("F9"));
    QVERIFY(ActionButton::fromJson(o) == a);

    // missing keys: defaults; a symbol drops a stored type
    const ActionButton m = ActionButton::fromJson(QJsonObject { { "target", "g_start" }, { "type", "uint8" } });
    QCOMPARE(m.color, QString::fromLatin1(ActionButton::defaultColor));
    QVERIFY(m.type.isEmpty());
    QVERIFY(m.extra.isEmpty());
    QCOMPARE(m.text(), QString("g_start"));   // no label: the target
  }
};

QTEST_APPLESS_MAIN(TstActions)
#include "tst_actions.moc"
