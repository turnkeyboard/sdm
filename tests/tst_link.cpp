// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// End to end tests of the io layer against the original SWDM client (swdm::uart of src/lib/swdm/swdm.h),
// simulated at bit level in 1-wire (echo) and 2-wire mode. The slave accesses host
// memory, so the "target variables" are the globals below (64 bit addresses).

#include "SimulatedSlave.h"
#include "TestDb.h"
#include "core/MonitorList.h"
#include "core/ReadPlanner.h"
#include "io/Poller.h"
#include "io/SwdmLink.h"

#include <QSignalSpy>
#include <QTest>

#include <bit>
#include <cstring>

namespace {

struct Target
{
  std::uint32_t u32   = 0x11223344U;
  std::int16_t  i16   = -1234;
  std::uint8_t  pad[2] {};
  float         f32   = 12.5F;
  std::uint8_t  bytes[20] {};
  std::uint64_t u64   = 0x0102030405060708ULL;
};

alignas(8) Target target;

std::uint64_t addressOf(const volatile void* p)
{
  return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(p));
}

swdm::request req(const volatile void* p, std::uint8_t len, swdm::access acc)
{
  swdm::request r;
  r.address = addressOf(p);
  r.length  = len;
  r.acc     = acc;
  r.width   = swdm::min_addr_width(r.address, len);
  return r;
}

util::Endian hostEndian()
{
  return std::endian::native == std::endian::little ? util::Endian::Little : util::Endian::Big;
}

} // namespace


class TstLink : public QObject
{
  Q_OBJECT

  struct Rig
  {
    test::SimulatedSlave slave;
    io::SwdmLink         link;

    explicit Rig(bool oneWire)
      : slave(oneWire)
      , link(&slave)
    {
      link.setEcho(oneWire);
      link.setBaudRate(1000000);   // the simulation is instant, keep the calculated timeouts short
      link.setTimeoutMargin(200);
      link.setIdleGap(5);
      slave.open();
    }

    // Runs one transaction, returns status and data
    std::pair<swdm::status, QByteArray> run(const swdm::request& r)
    {
      QSignalSpy finished(&link, &io::SwdmLink::finished);
      if (!link.transact(r)) {
        return { swdm::status::invalid_request, {} };
      }
      if (!finished.wait(2000)) {
        return { swdm::status::idle, {} };
      }
      // wait for the link to accept the next request (idle gap after errors)
      if (!link.isReady()) {
        QSignalSpy ready(&link, &io::SwdmLink::ready);
        ready.wait(1000);
      }
      return { finished.at(0).at(0).value<swdm::status>(), finished.at(0).at(1).toByteArray() };
    }
  };

  static void addWires()
  {
    QTest::addColumn<bool>("oneWire");
    QTest::newRow("1-wire") << true;
    QTest::newRow("2-wire") << false;
  }

private slots:
  void initTestCase()
  {
    qRegisterMetaType<swdm::status>();
  }

  void init()
  {
    target = Target {};
    for (int i = 0; i < 20; ++i) {
      target.bytes[i] = static_cast<std::uint8_t>(i + 1);
    }
  }

  void readTypeAccess_data() { addWires(); }
  void readTypeAccess()
  {
    QFETCH(bool, oneWire);
    Rig rig(oneWire);
    auto [st, data] = rig.run(req(&target.u32, 4, swdm::access::type));
    QCOMPARE(st, swdm::status::ok);
    QCOMPARE(data, QByteArray("\x11\x22\x33\x44", 4));   // MSB first

    std::tie(st, data) = rig.run(req(&target.u64, 8, swdm::access::type));
    QCOMPARE(st, swdm::status::ok);
    QCOMPARE(data, QByteArray("\x01\x02\x03\x04\x05\x06\x07\x08", 8));
    QCOMPARE(rig.link.stats().ok, quint64(2));
  }

  void readByteAccess_data() { addWires(); }
  void readByteAccess()
  {
    QFETCH(bool, oneWire);
    Rig rig(oneWire);
    auto [st, data] = rig.run(req(target.bytes, 16, swdm::access::byte));
    QCOMPARE(st, swdm::status::ok);
    QCOMPARE(data.size(), 16);
    QCOMPARE(data.at(0), '\x01');
    QCOMPARE(data.at(15), '\x10');
  }

  void writes_data() { addWires(); }
  void writes()
  {
    QFETCH(bool, oneWire);
    Rig rig(oneWire);
    swdm::request w = req(&target.u32, 4, swdm::access::type);
    w.write = true;
    swdm::to_big_endian(0xCAFEBABEU, std::span<std::uint8_t>(w.data.data(), 4));
    QCOMPARE(rig.run(w).first, swdm::status::ok);
    QCOMPARE(target.u32, 0xCAFEBABEU);

    w = req(target.bytes + 2, 3, swdm::access::byte);
    w.write   = true;
    w.data[0] = 0xA0;
    w.data[1] = 0xA1;
    w.data[2] = 0xA2;
    QCOMPARE(rig.run(w).first, swdm::status::ok);
    QCOMPARE(target.bytes[1], std::uint8_t(2));
    QCOMPARE(target.bytes[2], std::uint8_t(0xA0));
    QCOMPARE(target.bytes[4], std::uint8_t(0xA2));
    QCOMPARE(target.bytes[5], std::uint8_t(6));
  }

  void crcError_data() { addWires(); }
  void crcError()
  {
    QFETCH(bool, oneWire);
    Rig rig(oneWire);
    rig.slave.corruptNextResponseByte(2);
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::crc_error);
    QCOMPARE(rig.link.stats().crcErrors, quint64(1));
    // the link recovers
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::ok);
  }

  void syncError_data() { addWires(); }
  void syncError()
  {
    QFETCH(bool, oneWire);
    Rig rig(oneWire);
    rig.slave.corruptNextResponseByte(0);
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::sync_error);
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::ok);
  }

  void echoError()
  {
    Rig rig(true);
    rig.slave.corruptNextEcho();
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::echo_error);
    QCOMPARE(rig.link.stats().echoErrors, quint64(1));
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::ok);
  }

  void timeout_data() { addWires(); }
  void timeout()
  {
    QFETCH(bool, oneWire);
    Rig rig(oneWire);
    rig.slave.setSlaveEnabled(false);
    // 1-wire still receives the echo, but no response
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::timeout);
    QCOMPARE(rig.link.stats().timeouts, quint64(1));
    rig.slave.setSlaveEnabled(true);
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::ok);
  }

  // Monitor list -> read plan -> poller -> rows, plus a queued write
  void pollerEndToEnd_data() { addWires(); }
  void pollerEndToEnd()
  {
    QFETCH(bool, oneWire);
    Rig rig(oneWire);
    io::Poller poller(&rig.link);

    test::TestDb t(hostEndian(), 8);
    const int tgt = t.record(core::TypeKind::Struct, "Target", sizeof(Target),
                             { test::TestDb::member("u32", t.u32, offsetof(Target, u32)),
                               test::TestDb::member("i16", t.i16, offsetof(Target, i16)),
                               test::TestDb::member("f32", t.f32, offsetof(Target, f32)),
                               test::TestDb::member("bytes", t.array(t.u8, 20), offsetof(Target, bytes)),
                               test::TestDb::member("u64", t.u64, offsetof(Target, u64)) });
    t.var("target", addressOf(&target), tgt);
    t.db.finalize();

    core::MonitorList list;
    for (const char* p : { "target.u32", "target.i16", "target.f32", "target.bytes", "target.u64" }) {
      list.add(QString::fromLatin1(p));
    }
    list.resolveAll(&t.db);
    const core::ProtocolSettings settings;
    const auto blocks = core::ReadPlanner::plan(list, settings);
    std::vector<swdm::request> plan;
    for (const auto& b : blocks) {
      plan.push_back(b.req);
    }

    connect(&poller, &io::Poller::blockDone, this,
            [&](int, int index, swdm::status st, const QByteArray& data) {
              core::ReadPlanner::apply(list, blocks[static_cast<std::size_t>(index)], st, data, t.db.endian, 1);
            });

    QSignalSpy cycle(&poller, &io::Poller::cycleCompleted);
    poller.setPlan(plan);
    poller.readOnce();
    QVERIFY(cycle.wait(5000));
    QCOMPARE(list.rows[0].valueText(), QString("287454020"));
    QCOMPARE(list.rows[1].valueText(), QString("-1234"));
    QCOMPARE(list.rows[2].valueText(), QString("12.5"));
    QCOMPARE(list.rows[3].valueText(), QString("01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F 10 11 12 13 14"));
    QCOMPARE(list.rows[4].valueText(), QString("72623859790382856"));

    // write through the planner's write requests, then read again
    QByteArray mem;
    QString err;
    QVERIFY(core::ValueCodec::parse(list.rows[1].spec, "321", core::DisplayFormat::Auto, &mem, &err));
    QSignalSpy written(&poller, &io::Poller::writeDone);
    for (const auto& w : core::ReadPlanner::writeRequests(list.rows[1], mem, settings)) {
      poller.queueWrite(w, 7);
    }
    poller.readOnce();
    QVERIFY(cycle.wait(5000));
    QCOMPARE(written.size(), 1);
    QCOMPARE(written.at(0).at(0).toInt(), 7);
    QCOMPARE(written.at(0).at(1).value<swdm::status>(), swdm::status::ok);
    QCOMPARE(target.i16, std::int16_t(321));
    QCOMPARE(list.rows[1].valueText(), QString("321"));
  }
};

QTEST_GUILESS_MAIN(TstLink)
#include "tst_link.moc"
