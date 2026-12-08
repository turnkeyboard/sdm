// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// SWDM over CAN: framing, port names, timing, and end to end tests of the CAN transport and the SWDM link against
// the original client (swdm::client) behind a second device on Qt's VirtualCAN bus.

#include "SimulatedCanClient.h"
#include "core/ReadPlanner.h"
#include "io/CanTransport.h"
#include "io/Poller.h"
#include "io/SwdmLink.h"

#include <QCanBus>
#include <QSignalSpy>
#include <QTest>

#include <cstring>

namespace {

constexpr quint32 requestId  = 0x601;
constexpr quint32 responseId = 0x581;

struct Target
{
  std::uint32_t u32 = 0x12345678U;
  std::uint16_t u16 = 0;
  std::uint8_t  block[16] {};
};

alignas(8) Target target;

swdm::request req(const volatile void* p, std::uint8_t len, swdm::access acc, bool write = false)
{
  swdm::request r;
  r.address = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(p));
  r.length  = len;
  r.acc     = acc;
  r.width   = swdm::min_addr_width(r.address, len);
  r.write   = write;
  return r;
}

} // namespace


class TstCan : public QObject
{
  Q_OBJECT

  // SDM side (CAN transport + link) and the target on the VirtualCAN bus
  struct Rig
  {
    test::SimulatedCanClient target;
    io::CanTransport         transport;
    io::SwdmLink             link;

    Rig()
      : target(requestId, responseId)
      , link(&transport)
    {
      link.setEcho(false);
      link.setBaudRate(0);          // CAN: no serial byte time
      // VirtualCAN runs over a local TCP connection: frames written in a row can be held back by TCP's send
      // coalescing (Nagle, delayed ACK) for up to ~200 ms on Windows, more than a real bus ever needs
      link.setTimeoutMargin(1000);
      link.setIdleGap(5);
      transport.setDevice(QStringLiteral("virtualcan"), QStringLiteral("can0"));
      transport.setBitrate(0);
      transport.setIds(requestId, responseId, false);
    }

    bool open()
    {
      QString err;
      if (!target.open(QStringLiteral("can0"), &err)) {
        qWarning() << "target:" << err;
        return false;
      }
      if (!QTest::qWaitFor([this]() { return target.isConnected(); }, 3000)) {
        return false;
      }
      if (!transport.open()) {
        return false;
      }
      // VirtualCAN registers its clients at the server asynchronously, and frames to a client that is not registered
      // yet are lost. A frame of the transport that reaches the target proves that both are registered. The frame
      // is padding only (ignored by the client); writes while the transport is still connecting are queued.
      return QTest::qWaitFor([this]() {
        if (target.framesReceived() == 0) {
          transport.write(QByteArray(1, '\0'));
        }
        return target.framesReceived() > 0;
      }, 3000);
    }

    std::pair<swdm::status, QByteArray> run(const swdm::request& r)
    {
      QSignalSpy finished(&link, &io::SwdmLink::finished);
      if (!link.transact(r)) {
        return { swdm::status::invalid_request, {} };
      }
      if (!finished.wait(3000)) {
        return { swdm::status::idle, {} };
      }
      if (!link.isReady()) {
        QSignalSpy ready(&link, &io::SwdmLink::ready);
        ready.wait(1000);
      }
      return { finished.at(0).at(0).value<swdm::status>(), finished.at(0).at(1).toByteArray() };
    }
  };

  bool virtualCan_ = false;

private slots:
  void initTestCase()
  {
    qRegisterMetaType<swdm::status>();
    virtualCan_ = QCanBus::instance()->plugins().contains(QStringLiteral("virtualcan"));
  }

  void init()
  {
    target = Target {};
    for (int i = 0; i < 16; ++i) {
      target.block[i] = static_cast<std::uint8_t>(0xA0 + i);
    }
  }

  // --- without a bus ---

  void split()
  {
    QVERIFY(io::CanTransport::split({}).isEmpty());
    const auto five = io::CanTransport::split(QByteArray("\x55\x01\x02\x03\x04", 5));
    QCOMPARE(five.size(), 1);
    QCOMPARE(five[0], QByteArray("\x55\x01\x02\x03\x04\x00\x00\x00", 8));   // padded with 0x00
    QCOMPARE(io::CanTransport::split(QByteArray(8, 'x')).size(), 1);
    const auto nine = io::CanTransport::split(QByteArray(9, 'x'));
    QCOMPARE(nine.size(), 2);
    QCOMPARE(nine[1], QByteArray("x\x00\x00\x00\x00\x00\x00\x00", 8));
    QCOMPARE(io::CanTransport::split(QByteArray(swdm::max_request_size, 'x')).size(), 4);   // 27 bytes
  }

  void parsePort()
  {
    QString plugin;
    QString device;
    QVERIFY(!io::CanTransport::parsePort(QStringLiteral("COM5")));
    QVERIFY(!io::CanTransport::parsePort(QStringLiteral("nosuchplugin:can0")));
    // a plugin of this platform's Qt (the set differs between Windows, Linux and macOS)
    const QStringList plugins = QCanBus::instance()->plugins();
    if (!plugins.isEmpty()) {
      const QString p = plugins.first();
      QVERIFY(!io::CanTransport::parsePort(p + QLatin1Char(':')));
      QVERIFY(io::CanTransport::parsePort(QLatin1Char(' ') + p + QStringLiteral(":usb0 "), &plugin, &device));
      QCOMPARE(plugin, p);
      QCOMPARE(device, QString("usb0"));
    }

    core::ConnectionSettings c;
    c.serial.port = QStringLiteral("COM5");
    c.can.plugin  = QStringLiteral("peakcan");
    c.can.device  = QStringLiteral("usb0");
    QCOMPARE(c.portName(), QString("COM5"));
    c.transport = core::Transport::Can;
    QCOMPARE(c.portName(), QString("peakcan:usb0"));
  }

  void timing()
  {
    using core::ReadPlanner;
    QCOMPARE(ReadPlanner::canFrames(0), std::uint64_t(0));
    QCOMPARE(ReadPlanner::canFrames(7), std::uint64_t(1));
    QCOMPARE(ReadPlanner::canFrames(8), std::uint64_t(1));
    QCOMPARE(ReadPlanner::canFrames(18), std::uint64_t(3));
    // worst case transaction: 27 + 18 bytes = 4 + 3 frames of 135 bits (160 with 29 bit ids)
    QCOMPARE(ReadPlanner::canWireTimeMs(27, 18, 500000, false), std::uint64_t(2));    // 945 bits
    QCOMPARE(ReadPlanner::canWireTimeMs(27, 18, 125000, false), std::uint64_t(8));
    QCOMPARE(ReadPlanner::canWireTimeMs(27, 18, 0, false), std::uint64_t(8));         // interface default: 125k
    QCOMPARE(ReadPlanner::canWireTimeMs(27, 18, 500000, true), std::uint64_t(3));     // 1120 bits

    // one 4 byte read at a 32 bit address: 7 + 6 bytes, one frame each
    core::ReadBlock b;
    b.req = req(nullptr, 4, swdm::access::type);
    b.req.width = swdm::addr_width::a32;
    const std::vector<core::ReadBlock> blocks { b };
    core::ConnectionSettings c;
    c.serial.baud = 250;
    QCOMPARE(ReadPlanner::cycleTimeMs(blocks, c), ReadPlanner::cycleTimeMs(blocks, 250U));   // serial: 520 ms
    c.transport   = core::Transport::Can;
    c.can.bitrate = 125000;
    QCOMPARE(ReadPlanner::cycleTimeMs(blocks, c), std::uint64_t(3));   // 270 bits
  }

  // --- over VirtualCAN ---

  void readTypeAccess()
  {
    if (!virtualCan_) {
      QSKIP("the virtualcan plugin of Qt SerialBus is not installed");
    }
    Rig rig;
    QVERIFY(rig.open());
    const auto [st, data] = rig.run(req(&target.u32, 4, swdm::access::type));
    QCOMPARE(st, swdm::status::ok);
    QCOMPARE(data, QByteArray("\x12\x34\x56\x78", 4));   // MSB first

    // the request was one frame: padded with 0x00 to 8 bytes
    const QList<QByteArray> frames = rig.target.lastRequestFrames();
    const std::size_t n = swdm::request_size(req(&target.u32, 4, swdm::access::type));
    QCOMPARE(frames.size(), static_cast<qsizetype>(io::CanTransport::split(QByteArray(static_cast<qsizetype>(n), 'x')).size()));
    QCOMPARE(frames.last().size(), 8);
    const qsizetype used = static_cast<qsizetype>(n) % 8;
    if (used != 0) {
      QCOMPARE(frames.last().mid(used), QByteArray(8 - used, '\0'));
    }
  }

  void readBlock()
  {
    if (!virtualCan_) {
      QSKIP("the virtualcan plugin of Qt SerialBus is not installed");
    }
    Rig rig;
    QVERIFY(rig.open());
    // 16 data bytes: the response (sync + 16 + crc) takes 3 frames
    const auto [st, data] = rig.run(req(target.block, 16, swdm::access::byte));
    QCOMPARE(st, swdm::status::ok);
    QCOMPARE(data, QByteArray(reinterpret_cast<const char*>(target.block), 16));
  }

  void writes()
  {
    if (!virtualCan_) {
      QSKIP("the virtualcan plugin of Qt SerialBus is not installed");
    }
    Rig rig;
    QVERIFY(rig.open());
    swdm::request w = req(&target.u16, 2, swdm::access::type, true);
    w.data[0] = 0xBE;
    w.data[1] = 0xEF;
    QCOMPARE(rig.run(w).first, swdm::status::ok);
    QCOMPARE(target.u16, std::uint16_t(0xBEEF));

    swdm::request b = req(&target.block[3], 2, swdm::access::byte, true);
    b.data[0] = 0x11;
    b.data[1] = 0x22;
    QCOMPARE(rig.run(b).first, swdm::status::ok);
    QCOMPARE(target.block[3], std::uint8_t(0x11));
    QCOMPARE(target.block[4], std::uint8_t(0x22));
  }

  void otherTrafficIgnored()
  {
    if (!virtualCan_) {
      QSKIP("the virtualcan plugin of Qt SerialBus is not installed");
    }
    Rig rig;
    QVERIFY(rig.open());
    // only the stray response passes the filter of the transport (and is dropped by the idle link)
    QSignalSpy arrived(&rig.transport, &io::ITransport::readyRead);
    QVERIFY(rig.target.sendFrame(0x123, QByteArray("\xAA\x01\x02", 3)));                 // another id
    QVERIFY(rig.target.sendFrame(responseId, QByteArray("\xAA\x99", 2), true));          // 29 bit, same number
    QVERIFY(rig.target.sendFrame(responseId, QByteArray("\xAA\x42\x42", 3)));            // stray response
    QVERIFY(arrived.wait(3000));
    QCOMPARE(arrived.count(), 1);
    const auto [st, data] = rig.run(req(&target.u32, 4, swdm::access::type));
    QCOMPARE(st, swdm::status::ok);
    QCOMPARE(data, QByteArray("\x12\x34\x56\x78", 4));
  }

  void crcErrorAndTimeout()
  {
    if (!virtualCan_) {
      QSKIP("the virtualcan plugin of Qt SerialBus is not installed");
    }
    Rig rig;
    QVERIFY(rig.open());
    rig.target.corruptNextResponseByte(1);
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::crc_error);
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::ok);

    rig.target.setEnabled(false);
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::timeout);
    rig.target.setEnabled(true);
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::ok);
    QCOMPARE(rig.link.stats().crcErrors, quint64(1));
    QCOMPARE(rig.link.stats().timeouts, quint64(1));
    QCOMPARE(rig.link.stats().ok, quint64(2));
  }

  void poller()
  {
    if (!virtualCan_) {
      QSKIP("the virtualcan plugin of Qt SerialBus is not installed");
    }
    Rig rig;
    QVERIFY(rig.open());
    io::Poller poller(&rig.link);
    QList<QByteArray> results;
    connect(&poller, &io::Poller::blockDone, this, [&](int, int, swdm::status st, const QByteArray& data) {
      QCOMPARE(st, swdm::status::ok);
      results.append(data);
    });
    QSignalSpy cycle(&poller, &io::Poller::cycleCompleted);
    poller.setPlan({ req(&target.u32, 4, swdm::access::type), req(target.block, 16, swdm::access::byte) });
    poller.readOnce();
    QVERIFY(cycle.wait(5000));
    QCOMPARE(results.size(), 2);
    QCOMPARE(results[0], QByteArray("\x12\x34\x56\x78", 4));
    QCOMPARE(results[1], QByteArray(reinterpret_cast<const char*>(target.block), 16));
  }

  void closeAndReopen()
  {
    if (!virtualCan_) {
      QSKIP("the virtualcan plugin of Qt SerialBus is not installed");
    }
    Rig rig;
    QVERIFY(rig.open());
    QVERIFY(rig.transport.isOpen());
    rig.link.abort();
    rig.transport.close();
    QVERIFY(!rig.transport.isOpen());
    QVERIFY(!rig.link.isReady());
    QVERIFY(rig.transport.open());
    QCOMPARE(rig.run(req(&target.u32, 4, swdm::access::type)).first, swdm::status::ok);
  }

  void openFails()
  {
    io::CanTransport t;
    t.setDevice(QStringLiteral("nosuchplugin"), QStringLiteral("can0"));
    QVERIFY(!t.open());
    QVERIFY(!t.isOpen());
    QVERIFY(!t.errorString().isEmpty());
    QCOMPARE(t.write(QByteArray("x")), qint64(-1));
  }
};

QTEST_GUILESS_MAIN(TstCan)
#include "tst_can.moc"
