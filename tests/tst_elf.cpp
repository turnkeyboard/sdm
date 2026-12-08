// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Loads the test ELF files in tests/data (built by build_test_elfs.sh from tests/data/src)
// and checks the decoded variables against their initial values in the ELF image.
// Any other *.elf / *.axf / *.out dropped into tests/data/user/ gets a load smoke test.

#include "ElfImage.h"
#include "core/SymbolLoader.h"
#include "core/ValueCodec.h"

#include <QDir>
#include <QTest>

using namespace core;

namespace {

const QString dataDir = QStringLiteral(SDM_TEST_DATA_DIR);

struct Loaded
{
  SymbolDb       db;
  test::ElfImage image;
  QString        error;
  bool           ok = false;
};

Loaded load(const QString& name)
{
  Loaded l;
  const QString path = QDir(dataDir).filePath(name);
  l.ok = SymbolLoader::load(path, l.db, &l.error) && l.image.load(path, &l.error);
  return l;
}

QString value(const Loaded& l, const QString& path, DisplayFormat fmt = DisplayFormat::Auto)
{
  const Location loc = l.db.resolve(path);
  if (!loc.ok) {
    return QStringLiteral("<%1>").arg(loc.error);
  }
  const QByteArray mem = l.image.read(loc.address, loc.size);
  if (mem.isEmpty()) {
    return QStringLiteral("<no image at 0x%1>").arg(loc.address, 0, 16);
  }
  return ValueCodec::format(ValueSpec::fromLocation(l.db, loc), mem, fmt);
}

} // namespace


class TstElf : public QObject
{
  Q_OBJECT

private slots:
  void cVariables_data()
  {
    QTest::addColumn<QString>("file");
    QTest::addColumn<bool>("linked");   // linked executables contain testvars2.c too
    QTest::addColumn<bool>("bigEndian");
    QTest::newRow("gcc dwarf5")   << "gcc_x64_dwarf5.elf" << true << false;
    QTest::newRow("gcc dwarf4")   << "gcc_x64_dwarf4.elf" << true << false;
    QTest::newRow("gcc dwarf2")   << "gcc_x64_dwarf2.elf" << true << false;
    QTest::newRow("clang dwarf5") << "clang_x64_dwarf5.elf" << true << false;
    QTest::newRow("thumb le")     << "clang_thumb_le.o" << false << false;
    QTest::newRow("thumb be")     << "clang_thumb_be.o" << false << true;
  }

  void cVariables()
  {
    QFETCH(QString, file);
    QFETCH(bool, linked);
    QFETCH(bool, bigEndian);
    const Loaded l = load(file);
    QVERIFY2(l.ok, qPrintable(l.error));
    QCOMPARE(l.db.endian, bigEndian ? util::Endian::Big : util::Endian::Little);

    QCOMPARE(value(l, "g_motor.cfg.mode"), QString("1"));
    QCOMPARE(value(l, "g_motor.cfg.limit"), QString("1000"));
    QCOMPARE(value(l, "g_motor.speed"), QString("12.5"));
    QCOMPARE(value(l, "g_motor.state"), QString("STATE_RUN"));
    QCOMPARE(value(l, "g_motor.position"), QString("-1234"));
    QCOMPARE(value(l, "g_motor.flags_a"), QString("5"));
    QCOMPARE(value(l, "g_motor.flags_b"), QString("17"));
    QCOMPARE(value(l, "g_motor.raw"), QString("2748"));
    QCOMPARE(value(l, "g_motor.raw", DisplayFormat::Hex), QString("0xABC"));
    QCOMPARE(value(l, "g_motor.delta"), QString("-3"));
    QCOMPARE(value(l, "g_motor.u32"), QString("287454020"));
    QCOMPARE(value(l, "g_motor.name"), QString("\"M1\""));
    QCOMPARE(value(l, "g_motor.values[2]"), QString("3"));
    QCOMPARE(value(l, "g_counter"), QString("42"));
    QCOMPARE(value(l, "g_matrix[1][2]"), QString("-6"));
    QCOMPARE(value(l, "g_matrix[0][1]"), QString("2"));
    QCOMPARE(value(l, "g_enabled"), QString("true"));
    QCOMPARE(value(l, "g_i64"), QString("-5"));
    QCOMPARE(value(l, "g_u64", DisplayFormat::Hex), QString("0x1122334455667788"));
    QCOMPARE(value(l, "g_double"), QString("3.25"));
    QCOMPARE(value(l, "g_state"), QString("STATE_NEG"));
    QCOMPARE(value(l, "counter_func::s_calls"), QString("3"));
    QCOMPARE(value(l, "g_big_array[0]"), QString("1"));
    QCOMPARE(value(l, "g_big_array[1]"), QString("0"));

    const Location matrix = l.db.resolve("g_matrix");
    QCOMPARE(l.db.typeName(matrix.type), QString("int16_t[2][3]"));
    QCOMPARE(matrix.size, std::uint64_t(12));
    QCOMPARE(l.db.resolve("g_big_array").size, std::uint64_t(250));
    QCOMPARE(l.db.typeName(l.db.resolve("g_motor").type), QString("motor_t"));

    if (linked) {
      QCOMPARE(value(l, "s_local@testvars.c"), QString("7"));
      QCOMPARE(value(l, "s_local@testvars2.c"), QString("9"));
    }
    else {
      QCOMPARE(value(l, "s_local"), QString("7"));
    }

    // every leaf of every variable resolves by its path
    for (int i = 0; i < static_cast<int>(l.db.variables.size()); ++i) {
      for (const Location& leaf : l.db.leaves(l.db.variableLocation(i), 300)) {
        const Location r = l.db.resolve(leaf.path);
        QVERIFY2(r.ok && r.address == leaf.address && r.size == leaf.size, qPrintable(leaf.path));
      }
    }
  }

  void cppVariables_data()
  {
    QTest::addColumn<QString>("file");
    QTest::newRow("gcc")     << "gcc_x64_cpp.elf";
    QTest::newRow("gcc lto") << "gcc_x64_cpp_lto.elf";
  }
  void cppVariables()
  {
    QFETCH(QString, file);
    const Loaded l = load(file);
    QVERIFY2(l.ok, qPrintable(l.error));
    for (const Variable& v : l.db.variables) {
      QVERIFY2(v.type >= 0, qPrintable(v.name));   // every variable has its type (LTO: via the origin chain)
      QVERIFY2(!v.file.contains(QStringLiteral("<artificial>")), qPrintable(v.name));
    }
    QCOMPARE(value(l, "app::g_sensor.id"), QString("7"));        // inherited from app::Base
    QCOMPARE(value(l, "app::g_sensor.Base.id"), QString("7"));   // through the base sub-object
    QCOMPARE(value(l, "app::g_sensor.value"), QString("1.5"));
    QCOMPARE(value(l, "app::g_sensor.raw"), QString("300"));
    QCOMPARE(value(l, "app::Sensor::instances"), QString("2"));
    QCOMPARE(value(l, "app::(anonymous namespace)::hidden"), QString("3"));
    QCOMPARE(value(l, "app::g_mode"), QString("Auto"));
    QCOMPARE(value(l, "app::tick::s_ticks"), QString("11"));
  }

  void missingFile()
  {
    SymbolDb db;
    QString err;
    QVERIFY(!SymbolLoader::load(QDir(dataDir).filePath("does-not-exist.elf"), db, &err));
    QVERIFY(!err.isEmpty());
    QVERIFY(!SymbolLoader::load(QDir(dataDir).filePath("src/testvars.c"), db, &err));
  }

  // Smoke test for real firmware ELFs: tests/data/user/*.elf|*.axf|*.out
  void userFiles()
  {
    const QDir dir(QDir(dataDir).filePath("user"));
    const QStringList files = dir.entryList({ "*.elf", "*.axf", "*.out" }, QDir::Files);
    if (files.isEmpty()) {
      QSKIP("no user ELF files in tests/data/user");
    }
    for (const QString& f : files) {
      SymbolDb db;
      QString err;
      QVERIFY2(SymbolLoader::load(dir.filePath(f), db, &err), qPrintable(f + ": " + err));
      qInfo("%s: %s, %d variables, %d types, %d warnings", qPrintable(f), qPrintable(db.machineName),
            static_cast<int>(db.variables.size()), static_cast<int>(db.types.size()),
            static_cast<int>(db.warnings.size()));
      std::size_t leaves = 0;
      for (int i = 0; i < static_cast<int>(db.variables.size()); ++i) {
        for (const Location& leaf : db.leaves(db.variableLocation(i), 1000)) {
          QVERIFY2(db.resolve(leaf.path).ok, qPrintable(f + ": " + leaf.path));
          ++leaves;
        }
      }
      QVERIFY(leaves > 0);
    }
  }
};

QTEST_GUILESS_MAIN(TstElf)
#include "tst_elf.moc"
