// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include <swdm.h>

#include <QTest>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

using namespace swdm;

namespace {

// independent bitwise CRC-8/MAXIM reference
std::uint8_t refCrc(const std::vector<std::uint8_t>& data)
{
  std::uint8_t crc = 0;
  for (std::uint8_t b : data) {
    for (int i = 0; i < 8; ++i) {
      const bool mix = ((crc ^ b) & 1U) != 0U;
      crc = static_cast<std::uint8_t>(crc >> 1U);
      if (mix) {
        crc ^= 0x8CU;
      }
      b = static_cast<std::uint8_t>(b >> 1U);
    }
  }
  return crc;
}

std::vector<std::uint8_t> encoded(const request& r)
{
  std::array<std::uint8_t, max_request_size> buf {};
  const std::size_t n = encode(r, buf);
  return { buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(n) };
}

request readReq(std::uint64_t addr, std::uint8_t len, addr_width w, swdm::access acc = swdm::access::byte)
{
  request r;
  r.address = addr;
  r.length  = len;
  r.width   = w;
  r.acc     = acc;
  return r;
}

// response bytes for a read with the given data
std::vector<std::uint8_t> response(const std::vector<std::uint8_t>& data)
{
  std::vector<std::uint8_t> out { response_sync };
  out.insert(out.end(), data.begin(), data.end());
  out.push_back(refCrc(data));
  return out;
}

// request for a host object, at the shortest address width (64 bit on the host)
request hostReq(const void* object, std::uint8_t len, swdm::access acc, bool write = false)
{
  const auto addr = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(object));
  request r = readReq(addr, len, min_addr_width(addr, len), acc);
  r.write   = write;
  return r;
}

// one transaction without a line: the request bytes into the client, its response bytes back into the master.
// A client that stays silent (crc error) ends as a timeout.
status loopBack(master& m, client& c, const request& r)
{
  bool executed = false;
  for (std::uint8_t b : m.begin(r)) {
    executed = c.receive(b);
  }
  if (!executed) {
    return m.timeout();
  }
  std::uint8_t b = 0;
  while (c.transmit(b)) {
    m.feed(b);
  }
  return m.state();
}

} // namespace


class TstSwdm : public QObject
{
  Q_OBJECT

private slots:
  // a complete 1-wire read transaction: echo, sync, data, crc
  void fullTransaction()
  {
    master m(true);
    request r;
    r.address = 0x1234U;
    r.length  = 2U;
    r.acc     = swdm::access::type;
    r.width   = min_addr_width(r.address, r.length);
    const bytes tx = m.begin(r);
    QCOMPARE(tx.size(), std::size_t(5));
    const std::array<std::uint8_t, 2> value { 0xBEU, 0xEFU };
    QCOMPARE(m.feed(tx), status::pending);   // echo
    QCOMPARE(m.feed(response_sync), status::pending);
    QCOMPARE(m.feed(value), status::pending);
    QCOMPARE(m.feed(crc8(value)), status::ok);
    QCOMPARE(from_big_endian(m.data()), std::uint64_t(0xBEEFU));
  }

  void crcCheckValue()
  {
    const std::uint8_t check[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    QCOMPARE(crc8(check), std::uint8_t(0xA1));
    QCOMPARE(crc8({}), std::uint8_t(0));
    // incremental
    QCOMPARE(crc8(std::span(check).subspan(4), crc8(std::span(check).first(4))), std::uint8_t(0xA1));
  }

  void encodeRead()
  {
    // 4 byte type access read at a 32 bit address
    const auto bytes = encoded(readReq(0x20001234U, 4, addr_width::a32, swdm::access::type));
    const std::vector<std::uint8_t> body { 0x63, 0x20, 0x00, 0x12, 0x34 };
    std::vector<std::uint8_t> expected { 0x55 };
    expected.insert(expected.end(), body.begin(), body.end());
    expected.push_back(refCrc(body));
    QCOMPARE(bytes, expected);
    QCOMPARE(request_size(readReq(0x20001234U, 4, addr_width::a32)), std::size_t(7));
    QCOMPARE(response_size(readReq(0x20001234U, 4, addr_width::a32)), std::size_t(6));
  }

  void encodeWidths()
  {
    QCOMPARE(encoded(readReq(0x1234, 1, addr_width::a16)).size(), std::size_t(5));
    QCOMPARE(encoded(readReq(0x123456, 16, addr_width::a24)).size(), std::size_t(6));
    const auto b64 = encoded(readReq(0x0102030405060708ULL, 2, addr_width::a64));
    QCOMPARE(b64.size(), std::size_t(11));
    QCOMPARE(b64[1], std::uint8_t(0x31));   // len 2, a64
    QCOMPARE(b64[2], std::uint8_t(0x01));
    QCOMPARE(b64[9], std::uint8_t(0x08));
    const auto b16 = encoded(readReq(0xBEEF, 16, addr_width::a16));
    QCOMPARE(b16[1], std::uint8_t(0x0F));
    QCOMPARE(b16[2], std::uint8_t(0xBE));
    QCOMPARE(b16[3], std::uint8_t(0xEF));
  }

  void encodeWrite()
  {
    request r = readReq(0x1000, 2, addr_width::a16, swdm::access::type);
    r.write   = true;
    r.data[0] = 0xAB;
    r.data[1] = 0xCD;
    const auto bytes = encoded(r);
    const std::vector<std::uint8_t> body { 0xC1, 0x10, 0x00, 0xAB, 0xCD };
    std::vector<std::uint8_t> expected { 0x55 };
    expected.insert(expected.end(), body.begin(), body.end());
    expected.push_back(refCrc(body));
    QCOMPARE(bytes, expected);
    QCOMPARE(response_size(r), std::size_t(2));
  }

  void validity()
  {
    QVERIFY(is_valid(readReq(0xFFFF, 1, addr_width::a16)));
    QVERIFY(!is_valid(readReq(0x10000, 1, addr_width::a16)));     // address too wide
    QVERIFY(!is_valid(readReq(0x100, 0, addr_width::a16)));       // length 0
    QVERIFY(!is_valid(readReq(0x100, 17, addr_width::a16)));      // length > 16
    QVERIFY(!is_valid(readReq(0x100, 3, addr_width::a16, swdm::access::type)));   // type access 1/2/4/8 only
    QVERIFY(is_valid(readReq(0x100, 8, addr_width::a16, swdm::access::type)));
    QVERIFY(encoded(readReq(0x100, 17, addr_width::a16)).empty());
  }

  void minWidth()
  {
    QCOMPARE(min_addr_width(0, 1), addr_width::a16);
    QCOMPARE(min_addr_width(0xFFFF, 1), addr_width::a16);
    QCOMPARE(min_addr_width(0xFFFF, 2), addr_width::a24);
    QCOMPARE(min_addr_width(0xFFFFFF, 1), addr_width::a24);
    QCOMPARE(min_addr_width(0x1000000, 1), addr_width::a32);
    QCOMPARE(min_addr_width(0xFFFFFFFFULL, 1), addr_width::a32);
    QCOMPARE(min_addr_width(0x100000000ULL, 1), addr_width::a64);
  }

  void transactionTime()
  {
    // 7 request + 6 response bytes, 10 bit each at 250 Bd = 520 ms, plus the client's response time of 100 ms
    QCOMPARE(transaction_time_ms(readReq(0x20000000U, 4, addr_width::a32), 250), 620U);
    QCOMPARE(transaction_time_ms(readReq(0x20000000U, 4, addr_width::a32), 250, 100), 720U);
    QCOMPARE(transaction_time_ms(readReq(0x20000000U, 4, addr_width::a32), 0, 20), 120U);   // no baud rate
  }

  void bigEndian()
  {
    const std::uint8_t b[] = { 0x11, 0x22, 0x33, 0x44 };
    QCOMPARE(from_big_endian(b), std::uint64_t(0x11223344U));
    std::array<std::uint8_t, 2> out {};
    to_big_endian(0xABCD, out);
    QCOMPARE(out[0], std::uint8_t(0xAB));
    QCOMPARE(out[1], std::uint8_t(0xCD));
  }

  void decodeRead()
  {
    master m;
    const auto tx = m.begin(readReq(0x100, 3, addr_width::a16));
    QCOMPARE(tx.size(), std::size_t(5));
    QCOMPARE(m.state(), status::pending);
    const auto rsp = response({ 1, 2, 3 });
    for (std::size_t i = 0; i + 1 < rsp.size(); ++i) {
      QCOMPARE(m.feed(rsp[i]), status::pending);
    }
    QCOMPARE(m.feed(rsp.back()), status::ok);
    QCOMPARE(m.data().size(), std::size_t(3));
    QCOMPARE(m.data()[2], std::uint8_t(3));
  }

  void decodeSpanStopsAtEnd()
  {
    master m;
    m.begin(readReq(0x100, 1, addr_width::a16));
    auto rsp = response({ 0x42 });
    rsp.push_back(0x99);   // trailing garbage
    std::size_t used = 0;
    QCOMPARE(m.feed(rsp, &used), status::ok);
    QCOMPARE(used, std::size_t(3));
  }

  void decodeCrcError()
  {
    master m;
    m.begin(readReq(0x100, 2, addr_width::a16));
    auto rsp = response({ 0x12, 0x34 });
    rsp.back() ^= 0x01;
    QCOMPARE(m.feed(rsp), status::crc_error);
  }

  void decodeSyncError()
  {
    master m;
    m.begin(readReq(0x100, 2, addr_width::a16));
    QCOMPARE(m.feed(std::uint8_t(0x55)), status::sync_error);
  }

  void decodeWrite()
  {
    master m;
    request r = readReq(0x100, 1, addr_width::a16);
    r.write = true;
    m.begin(r);
    QCOMPARE(m.feed(response_sync), status::pending);
    QCOMPARE(m.feed(std::uint8_t(0x00)), status::ok);
    QCOMPARE(m.data().size(), std::size_t(0));
  }

  void decodeEcho()
  {
    master m(true);
    const auto txSpan = m.begin(readReq(0x100, 1, addr_width::a16));
    const std::vector<std::uint8_t> tx(txSpan.begin(), txSpan.end());
    for (std::uint8_t b : tx) {
      QCOMPARE(m.feed(b), status::pending);
    }
    QCOMPARE(m.feed(response({ 0x7F })), status::ok);
    QCOMPARE(m.data()[0], std::uint8_t(0x7F));

    // echo mismatch
    m.begin(readReq(0x100, 1, addr_width::a16));
    QCOMPARE(m.feed(tx[0]), status::pending);
    QCOMPARE(m.feed(static_cast<std::uint8_t>(tx[1] ^ 0x10)), status::echo_error);
  }

  void decodeTimeout()
  {
    master m;
    m.begin(readReq(0x100, 4, addr_width::a16));
    m.feed(response_sync);
    QCOMPARE(m.timeout(), status::timeout);
    m.reset();
    QCOMPARE(m.state(), status::idle);
  }

  void invalidBegin()
  {
    master m;
    QVERIFY(m.begin(readReq(0x100, 0, addr_width::a16)).empty());
    QCOMPARE(m.state(), status::invalid_request);
  }

  // --- master <-> client, without a line ---

  void clientRead()
  {
    master m;
    client c;
    const std::uint32_t value = 0x12345678U;
    QCOMPARE(loopBack(m, c, hostReq(&value, 4, swdm::access::type)), status::ok);
    QCOMPARE(from_big_endian(m.data()), std::uint64_t(0x12345678U));   // type access: MSB first

    const std::uint8_t mem[5] = { 1, 2, 3, 4, 5 };
    QCOMPARE(loopBack(m, c, hostReq(mem, 5, swdm::access::byte)), status::ok);
    QCOMPARE(std::vector<std::uint8_t>(m.data().begin(), m.data().end()), std::vector<std::uint8_t>(mem, mem + 5));
  }

  void clientWrite()
  {
    master m;
    client c;
    std::uint16_t value = 0;
    request r = hostReq(&value, 2, swdm::access::type, true);
    to_big_endian(0xBEEFU, r.data, 2);
    QCOMPARE(loopBack(m, c, r), status::ok);
    QCOMPARE(value, std::uint16_t(0xBEEFU));
    QCOMPARE(m.data().size(), std::size_t(0));

    std::uint8_t mem[3] = {};
    r = hostReq(mem, 3, swdm::access::byte, true);
    r.data[0] = 7;
    r.data[1] = 8;
    r.data[2] = 9;
    QCOMPARE(loopBack(m, c, r), status::ok);
    QCOMPARE(mem[0], std::uint8_t(7));
    QCOMPARE(mem[2], std::uint8_t(9));
  }

  void clientCrcError()
  {
    client c;
    const std::uint8_t value = 0x5A;
    std::vector<std::uint8_t> rq = encoded(hostReq(&value, 1, swdm::access::byte));
    rq.back() ^= 0x01;
    for (std::uint8_t b : rq) {
      QVERIFY(!c.receive(b));   // never executed
    }
    std::uint8_t b = 0;
    QVERIFY(!c.transmit(b));    // silent

    // the next request is answered
    master m;
    QCOMPARE(loopBack(m, c, hostReq(&value, 1, swdm::access::byte)), status::ok);
    QCOMPARE(m.data()[0], std::uint8_t(0x5A));
  }

  void clientReset()
  {
    client c;
    const std::uint32_t value = 0xCAFEBABEU;
    const std::vector<std::uint8_t> rq = encoded(hostReq(&value, 4, swdm::access::type));
    for (std::size_t i = 0; i < 4; ++i) {
      QVERIFY(!c.receive(rq[i]));   // partial request: sync, mode, two address bytes
    }
    c.reset();                      // e.g. framing error of the UART

    master m;
    QCOMPARE(loopBack(m, c, hostReq(&value, 4, swdm::access::type)), status::ok);
    QCOMPARE(from_big_endian(m.data()), std::uint64_t(0xCAFEBABEU));
  }
};

QTEST_APPLESS_MAIN(TstSwdm)
#include "tst_swdm.moc"
