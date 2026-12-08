// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "TestDb.h"
#include "core/ValueCodec.h"

#include <QTest>

using namespace core;

class TstSymbolDb : public QObject
{
  Q_OBJECT

  // struct point { int16_t x; int16_t y; };
  // struct obj { uint32_t id; point pts[3]; union { uint32_t u; float f; }; uint8_t a:3, b:5; char name[4]; };
  test::TestDb make()
  {
    test::TestDb t;
    const int point = t.record(TypeKind::Struct, "point", 4,
                               { test::TestDb::member("x", t.i16, 0), test::TestDb::member("y", t.i16, 2) });
    const int pointT = t.typedefOf("point_t", point);
    const int anon   = t.record(TypeKind::Union, "", 4,
                                { test::TestDb::member("u", t.u32, 0), test::TestDb::member("f", t.f32, 0) });
    const int obj = t.record(TypeKind::Struct, "obj", 28,
                             { test::TestDb::member("id", t.u32, 0),
                               test::TestDb::member("pts", t.array(pointT, 3), 4),
                               test::TestDb::member("", anon, 16),
                               test::TestDb::member("a", t.u8, 20, 3, 0),
                               test::TestDb::member("b", t.u8, 20, 5, 3),
                               test::TestDb::member("name", t.array(t.ch, 4), 21) });
    t.var("g_obj", 0x1000, obj);
    t.var("ns::g_val", 0x2000, t.u32);
    t.var("s_x", 0x3000, t.u16, "a.c", false);
    t.var("s_x", 0x3004, t.u16, "b.c", false);
    t.var("dup", 0x4000, t.u8);
    t.var("dup", 0x4001, t.u8);
    t.var("g_matrix", 0x5000, t.array(t.array(t.i16, 3), 2));
    t.db.finalize();
    return t;
  }

private slots:
  void resolveMembers()
  {
    const auto t = make();
    const SymbolDb& db = t.db;

    Location l = db.resolve("g_obj.id");
    QVERIFY(l.ok);
    QCOMPARE(l.address, std::uint64_t(0x1000));
    QCOMPARE(l.size, std::uint64_t(4));

    l = db.resolve("g_obj.pts[2].y");
    QVERIFY(l.ok);
    QCOMPARE(l.address, std::uint64_t(0x1000 + 4 + 2 * 4 + 2));
    QCOMPARE(db.typeName(l.type), QString("int16_t"));

    l = db.resolve("g_obj.f");   // through the anonymous union
    QVERIFY(l.ok);
    QCOMPARE(l.address, std::uint64_t(0x1010));
    QCOMPARE(ValueSpec::fromLocation(db, l).kind, ValueKind::Float);

    l = db.resolve("g_obj.b");
    QVERIFY(l.ok);
    QCOMPARE(l.bitSize, 5U);
    QCOMPARE(l.bitOffset, 3U);
    QCOMPARE(l.size, std::uint64_t(1));

    l = db.resolve("g_obj.name");
    QVERIFY(l.ok);
    QVERIFY(db.isCharArray(l.type));
    QCOMPARE(ValueSpec::fromLocation(db, l).kind, ValueKind::String);

    l = db.resolve("g_matrix[1][2]");
    QVERIFY(l.ok);
    QCOMPARE(l.address, std::uint64_t(0x5000 + 6 + 4));
    QCOMPARE(db.typeName(db.resolve("g_matrix").type), QString("int16_t[2][3]"));

    QVERIFY(db.resolve("ns::g_val").ok);
  }

  // GCC emits const(array(const elem)) for "const T x[n]": the qualifier is named once
  void qualifiedTypeNames()
  {
    test::TestDb t(util::Endian::Little, 4);
    using K = core::TypeKind;
    const int cu8 = t.wrap(K::Const, t.u8);
    QCOMPARE(t.db.typeName(t.wrap(K::Const, t.array(cu8, 21))), QString("const uint8_t[21]"));
    QCOMPARE(t.db.typeName(t.wrap(K::Const, t.array(t.u8, 4))), QString("const uint8_t[4]"));
    const int vu32 = t.wrap(K::Volatile, t.u32);
    QCOMPARE(t.db.typeName(t.wrap(K::Volatile, t.array(vu32, 1))), QString("volatile uint32_t[1]"));
    // const char* const names[10]
    const int cpcc = t.wrap(K::Const, t.wrap(K::Pointer, t.wrap(K::Const, t.ch)));
    QCOMPARE(t.db.typeName(t.wrap(K::Const, t.array(cpcc, 10))), QString("const char* const[10]"));
    QCOMPARE(t.db.typeName(t.wrap(K::Const, t.wrap(K::Volatile, t.u32))), QString("const volatile uint32_t"));
  }

  void resolveErrors()
  {
    const auto t = make();
    QVERIFY(!t.db.resolve("nope").ok);
    QVERIFY(!t.db.resolve("g_obj.nope").ok);
    QVERIFY(!t.db.resolve("g_obj.pts[3]").ok);
    QVERIFY(!t.db.resolve("g_obj.id[0]").ok);
    QVERIFY(!t.db.resolve("g_obj.a.x").ok);
    QVERIFY(!t.db.resolve("g_obj.pts[x]").ok);
  }

  void uniqueNames()
  {
    const auto t = make();
    const SymbolDb& db = t.db;
    QVERIFY(db.findVariable("s_x@a.c") >= 0);
    QVERIFY(db.findVariable("s_x@b.c") >= 0);
    QCOMPARE(db.resolve("s_x@b.c").address, std::uint64_t(0x3004));
    QVERIFY(db.findVariable("dup") >= 0);
    QVERIFY(db.findVariable("dup#2") >= 0);
    QCOMPARE(db.resolve("dup#2").address, std::uint64_t(0x4001));
  }

  void childrenAndLeaves()
  {
    const auto t = make();
    const SymbolDb& db = t.db;
    const Location obj = db.resolve("g_obj");
    QVERIFY(db.hasChildren(obj.type));
    QCOMPARE(db.childCount(obj), std::uint64_t(6));
    const auto kids = db.children(obj);
    QCOMPARE(kids.size(), std::size_t(6));
    QCOMPARE(kids[0].label, QString("id"));
    QCOMPARE(kids[1].label, QString("pts"));

    const auto pts = db.children(db.resolve("g_obj.pts"), 1, 2);
    QCOMPARE(pts.size(), std::size_t(2));
    QCOMPARE(pts[0].label, QString("[1]"));
    QCOMPARE(pts[0].loc.path, QString("g_obj.pts[1]"));

    const auto leaves = db.leaves(obj, 100);
    QStringList paths;
    for (const Location& l : leaves) {
      paths << l.path;
      QVERIFY(db.resolve(l.path).ok);
    }
    QCOMPARE(paths, QStringList({ "g_obj.id", "g_obj.pts[0].x", "g_obj.pts[0].y", "g_obj.pts[1].x",
                                  "g_obj.pts[1].y", "g_obj.pts[2].x", "g_obj.pts[2].y", "g_obj.u", "g_obj.f",
                                  "g_obj.a", "g_obj.b", "g_obj.name" }));
    QCOMPARE(db.leaves(obj, 3).size(), std::size_t(3));
  }
};

QTEST_APPLESS_MAIN(TstSymbolDb)
#include "tst_symboldb.moc"
