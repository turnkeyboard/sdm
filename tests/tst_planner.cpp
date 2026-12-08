// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "TestDb.h"
#include "core/MonitorList.h"
#include "core/ReadPlanner.h"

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

} // namespace


class TstPlanner : public QObject
{
  Q_OBJECT

  test::TestDb t_ { util::Endian::Little };

  MonitorList list(std::initializer_list<const char*> paths)
  {
    MonitorList l;
    for (const char* p : paths) {
      l.add(QString::fromLatin1(p));
    }
    l.resolveAll(&t_.db);
    return l;
  }

private slots:
  void initTestCase()
  {
    t_.var("a32", 0x1000, t_.u32);
    t_.var("b32", 0x1004, t_.u32);
    t_.var("c16", 0x100A, t_.u16);
    t_.var("d8", 0x1016, t_.u8);
    t_.var("odd32", 0x1101, t_.u32);
    t_.var("buf", 0x2000, t_.array(t_.u8, 40));
    t_.var("far", 0x20000000, t_.u32);
    t_.var("huge", 0x100000000ULL, t_.u16);
    t_.var("bits", 0x3000, t_.record(TypeKind::Struct, "bits", 1,
                                     { test::TestDb::member("lo", t_.u8, 0, 3, 0),
                                       test::TestDb::member("hi", t_.u8, 0, 5, 3) }));
    t_.db.finalize();
  }

  void singleScalarUsesTypeAccess()
  {
    const auto blocks = ReadPlanner::plan(list({ "a32" }), ProtocolSettings {});
    QCOMPARE(blocks.size(), std::size_t(1));
    QCOMPARE(blocks[0].req.acc, swdm::access::type);
    QCOMPARE(blocks[0].req.length, std::uint8_t(4));
    QCOMPARE(blocks[0].req.width, swdm::addr_width::a16);
  }

  void unalignedUsesByteAccess()
  {
    const auto blocks = ReadPlanner::plan(list({ "odd32" }), ProtocolSettings {});
    QCOMPARE(blocks.size(), std::size_t(1));
    QCOMPARE(blocks[0].req.acc, swdm::access::byte);
  }

  void mergeNeighbours()
  {
    // a32, b32 adjacent; c16 after a 2 byte gap; d8 after a 10 byte gap (more than a request costs)
    const auto blocks = ReadPlanner::plan(list({ "d8", "c16", "b32", "a32" }), ProtocolSettings {});
    QCOMPARE(blocks.size(), std::size_t(2));
    QCOMPARE(blocks[0].req.address, std::uint64_t(0x1000));
    QCOMPARE(blocks[0].req.length, std::uint8_t(12));
    QCOMPARE(blocks[0].req.acc, swdm::access::byte);
    QCOMPARE(blocks[0].slices.size(), std::size_t(3));
    QCOMPARE(blocks[0].slices[2].row, 1);            // c16
    QCOMPARE(blocks[0].slices[2].blockOffset, 10U);
    QCOMPARE(blocks[1].req.address, std::uint64_t(0x1016));
    QCOMPARE(blocks[1].req.acc, swdm::access::type);

    ProtocolSettings noMerge;
    noMerge.mergeAdjacent = false;
    QCOMPARE(ReadPlanner::plan(list({ "d8", "c16", "b32", "a32" }), noMerge).size(), std::size_t(4));
  }

  void splitLargeRows()
  {
    const auto blocks = ReadPlanner::plan(list({ "buf" }), ProtocolSettings {});
    QCOMPARE(blocks.size(), std::size_t(3));
    QCOMPARE(blocks[0].req.length, std::uint8_t(16));
    QCOMPARE(blocks[2].req.length, std::uint8_t(8));
    QVERIFY(!blocks[0].slices[0].lastOfRow);
    QVERIFY(blocks[2].slices[0].lastOfRow);
    QCOMPARE(blocks[2].slices[0].rowOffset, 32U);
  }

  void addressWidths()
  {
    auto blocks = ReadPlanner::plan(list({ "far", "huge" }), ProtocolSettings {});
    QCOMPARE(blocks.size(), std::size_t(2));
    QCOMPARE(blocks[0].req.width, swdm::addr_width::a32);
    QCOMPARE(blocks[1].req.width, swdm::addr_width::a64);

    ProtocolSettings forced;
    forced.addressWidth = AddressWidthMode::A64;
    blocks = ReadPlanner::plan(list({ "a32" }), forced);
    QCOMPARE(blocks[0].req.width, swdm::addr_width::a64);
  }

  void bitfieldsShareBytes()
  {
    const auto blocks = ReadPlanner::plan(list({ "bits.lo", "bits.hi" }), ProtocolSettings {});
    QCOMPARE(blocks.size(), std::size_t(1));
    QCOMPARE(blocks[0].req.length, std::uint8_t(1));
    QCOMPARE(blocks[0].slices.size(), std::size_t(2));
  }

  void applyResults()
  {
    MonitorList l = list({ "a32", "b32", "c16", "buf", "missing" });
    QCOMPARE(l.rows[4].status, RowStatus::Unresolved);
    const auto blocks = ReadPlanner::plan(l, ProtocolSettings {});
    QCOMPARE(blocks.size(), std::size_t(4));   // a32+b32+c16, buf x3

    QByteArray data = bytes({ 0x01, 0, 0, 0, 0x02, 0, 0, 0, 0xEE, 0xEE, 0x34, 0x12 });
    auto touched = ReadPlanner::apply(l, blocks[0], swdm::status::ok, data, util::Endian::Little, 1000);
    QCOMPARE(touched.size(), std::size_t(3));
    QCOMPARE(l.rows[0].valueText(), QString("1"));
    QCOMPARE(l.rows[1].valueText(), QString("2"));
    QCOMPARE(l.rows[2].valueText(), QString("4660"));
    QCOMPARE(l.rows[2].status, RowStatus::Ok);
    QCOMPARE(l.rows[2].changedMs, qint64(0));   // first value is no change

    data[0] = 0x05;
    ReadPlanner::apply(l, blocks[0], swdm::status::ok, data, util::Endian::Little, 2000);
    QCOMPARE(l.rows[0].changedMs, qint64(2000));
    QCOMPARE(l.rows[1].changedMs, qint64(0));

    // multi block row: complete only after the last block
    QByteArray chunk(16, '\x11');
    ReadPlanner::apply(l, blocks[1], swdm::status::ok, chunk, util::Endian::Little, 3000);
    QCOMPARE(l.rows[3].status, RowStatus::NotRead);
    ReadPlanner::apply(l, blocks[2], swdm::status::ok, chunk, util::Endian::Little, 3000);
    touched = ReadPlanner::apply(l, blocks[3], swdm::status::ok, QByteArray(8, '\x22'), util::Endian::Little, 3000);
    QCOMPARE(touched, std::vector<int>({ 3 }));
    QCOMPARE(l.rows[3].status, RowStatus::Ok);
    QCOMPARE(l.rows[3].value.size(), 40);
    QCOMPARE(l.rows[3].value.at(39), '\x22');

    // errors
    ReadPlanner::apply(l, blocks[0], swdm::status::timeout, {}, util::Endian::Little, 4000);
    QCOMPARE(l.rows[0].status, RowStatus::Timeout);
    QCOMPARE(l.rows[0].valueText(), QString("5"));   // last value is kept
  }

  void cycleTime()
  {
    // far: 4 byte read at a 32 bit address = 7 request + 6 response bytes = 520 ms at 250 Bd
    auto blocks = ReadPlanner::plan(list({ "far" }), ProtocolSettings {});
    QCOMPARE(ReadPlanner::cycleTimeMs(blocks, 250), std::uint64_t(520));
    QCOMPARE(ReadPlanner::cycleTimeMs(blocks, 0), std::uint64_t(0));
    // buf: 3 blocks at a 16 bit address (16 + 16 + 8 data bytes, 5 + 2 overhead each) = 61 bytes
    blocks = ReadPlanner::plan(list({ "buf" }), ProtocolSettings {});
    QCOMPARE(ReadPlanner::cycleTimeMs(blocks, 250), std::uint64_t(2440));
    QCOMPARE(ReadPlanner::cycleTimeMs({}, 250), std::uint64_t(0));
  }

  void typeAccessToMemoryOrder()
  {
    swdm::request r;
    r.acc    = swdm::access::type;
    r.length = 4;
    const QByteArray wire = bytes({ 0x11, 0x22, 0x33, 0x44 });
    QCOMPARE(ReadPlanner::toMemoryOrder(r, wire, util::Endian::Little), bytes({ 0x44, 0x33, 0x22, 0x11 }));
    QCOMPARE(ReadPlanner::toMemoryOrder(r, wire, util::Endian::Big), wire);
    r.acc = swdm::access::byte;
    QCOMPARE(ReadPlanner::toMemoryOrder(r, wire, util::Endian::Little), wire);
  }

  void writes()
  {
    MonitorList l = list({ "a32", "odd32", "buf", "bits.lo" });
    auto w = ReadPlanner::writeRequests(l.rows[0], bytes({ 0x44, 0x33, 0x22, 0x11 }), ProtocolSettings {});
    QCOMPARE(w.size(), std::size_t(1));
    QVERIFY(w[0].write);
    QCOMPARE(w[0].acc, swdm::access::type);
    QCOMPARE(w[0].data[0], std::uint8_t(0x11));   // MSB first
    QCOMPARE(w[0].data[3], std::uint8_t(0x44));

    w = ReadPlanner::writeRequests(l.rows[1], bytes({ 1, 2, 3, 4 }), ProtocolSettings {});
    QCOMPARE(w.size(), std::size_t(1));
    QCOMPARE(w[0].acc, swdm::access::byte);
    QCOMPARE(w[0].data[0], std::uint8_t(1));

    w = ReadPlanner::writeRequests(l.rows[2], QByteArray(40, 'x'), ProtocolSettings {});
    QCOMPARE(w.size(), std::size_t(3));
    QCOMPARE(w[2].address, std::uint64_t(0x2020));
    QCOMPARE(w[2].length, std::uint8_t(8));

    QVERIFY(ReadPlanner::writeRequests(l.rows[3], bytes({ 1 }), ProtocolSettings {}).empty());   // bitfield
    QVERIFY(ReadPlanner::writeRequests(l.rows[0], bytes({ 1 }), ProtocolSettings {}).empty());   // wrong size
  }
};

QTEST_APPLESS_MAIN(TstPlanner)
#include "tst_planner.moc"
