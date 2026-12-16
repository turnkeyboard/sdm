// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "ReadPlanner.h"

#include <algorithm>

namespace core {

namespace {

  struct Segment
  {
    int           row       = -1;
    std::uint64_t address   = 0;
    std::uint32_t length    = 0;
    std::uint32_t rowOffset = 0;
    bool          last      = false;
    bool          typeOk    = false;   // whole row, aligned 1/2/4/8 bytes
  };

  bool isTypeSize(std::uint64_t n)
  {
    return n == 1U || n == 2U || n == 4U || n == 8U;
  }

  // protocol overhead of an additional read request in bytes on the wire
  std::uint64_t requestOverhead(swdm::addr_width w)
  {
    return 1U + 1U + swdm::addr_bytes(w) + 1U   // request: sync, mode, address, crc
         + 1U + 1U;                             // response: sync, crc
  }

  RowStatus toRowStatus(swdm::status s)
  {
    switch (s) {
      case swdm::status::ok         : return RowStatus::Ok;
      case swdm::status::timeout    : return RowStatus::Timeout;
      case swdm::status::crc_error  : return RowStatus::CrcError;
      case swdm::status::sync_error : return RowStatus::SyncError;
      case swdm::status::echo_error : return RowStatus::EchoError;
      default                       : return RowStatus::Error;
    }
  }
}


swdm::addr_width ReadPlanner::addressWidth(const ProtocolSettings& settings, std::uint64_t address, std::size_t length)
{
  switch (settings.addressWidth) {
    case AddressWidthMode::A16  : return swdm::addr_width::a16;
    case AddressWidthMode::A24  : return swdm::addr_width::a24;
    case AddressWidthMode::A32  : return swdm::addr_width::a32;
    case AddressWidthMode::A64  : return swdm::addr_width::a64;
    case AddressWidthMode::Auto : break;
  }
  return swdm::min_addr_width(address, length);
}


std::vector<ReadBlock> ReadPlanner::plan(const MonitorList& list, const ProtocolSettings& settings)
{
  std::vector<Segment> segs;
  for (std::size_t i = 0; i < list.rows.size(); ++i) {
    const MonitorRow& row = list.rows[i];
    if (!row.loc.ok || row.loc.size == 0) {
      continue;
    }
    const std::uint64_t size = row.loc.size;
    const bool typeOk = isTypeSize(size) && (row.loc.address % size) == 0U;
    for (std::uint64_t off = 0; off < size; off += swdm::max_data_length) {
      Segment s;
      s.row       = static_cast<int>(i);
      s.address   = row.loc.address + off;
      s.length    = static_cast<std::uint32_t>(std::min<std::uint64_t>(swdm::max_data_length, size - off));
      s.rowOffset = static_cast<std::uint32_t>(off);
      s.last      = off + s.length >= size;
      s.typeOk    = typeOk;
      segs.push_back(s);
    }
  }
  std::stable_sort(segs.begin(), segs.end(), [](const Segment& a, const Segment& b) {
    return a.address < b.address;
  });

  std::vector<ReadBlock> blocks;
  std::vector<Segment> cur;
  std::uint64_t start = 0;
  std::uint64_t end   = 0;

  auto flush = [&]() {
    if (cur.empty()) {
      return;
    }
    ReadBlock b;
    b.req.write   = false;
    b.req.address = start;
    if (cur.size() == 1U && cur.front().typeOk) {
      b.req.acc    = swdm::access::type;
      b.req.length = static_cast<std::uint8_t>(cur.front().length);
    }
    else {
      b.req.acc    = swdm::access::byte;
      b.req.length = static_cast<std::uint8_t>(end - start);
    }
    b.req.width = addressWidth(settings, start, b.req.length);
    for (const Segment& s : cur) {
      Slice sl;
      sl.row         = s.row;
      sl.rowOffset   = s.rowOffset;
      sl.blockOffset = static_cast<std::uint32_t>(s.address - start);
      sl.length      = s.length;
      sl.lastOfRow   = s.last;
      b.slices.push_back(sl);
    }
    blocks.push_back(std::move(b));
    cur.clear();
  };

  for (const Segment& s : segs) {
    if (!cur.empty() && settings.mergeAdjacent) {
      const std::uint64_t newEnd = std::max(end, s.address + s.length);
      const std::uint64_t gap    = s.address > end ? s.address - end : 0U;
      const swdm::addr_width w   = addressWidth(settings, start, swdm::max_data_length);
      if (newEnd - start <= swdm::max_data_length && gap < requestOverhead(w)) {
        cur.push_back(s);
        end = newEnd;
        continue;
      }
    }
    flush();
    cur.push_back(s);
    start = s.address;
    end   = s.address + s.length;
  }
  flush();
  return blocks;
}


std::vector<swdm::request> ReadPlanner::writeRequests(const MonitorRow& row, const QByteArray& mem,
                                                      const ProtocolSettings& settings)
{
  return writeRequests(row.loc, row.spec, mem, settings);
}


std::vector<swdm::request> ReadPlanner::writeRequests(const Location& loc, const ValueSpec& spec, const QByteArray& mem,
                                                      const ProtocolSettings& settings)
{
  std::vector<swdm::request> out;
  if (!loc.ok || !spec.writable() || mem.size() != static_cast<qsizetype>(spec.size)) {
    return out;
  }
  const std::uint64_t size = static_cast<std::uint64_t>(mem.size());
  // an aligned 1/2/4/8 byte value is written in one go (type access, MSB first on the wire)
  const bool typeAccess = isTypeSize(size) && (loc.address % size) == 0U;

  for (std::uint64_t off = 0; off < size; off += swdm::max_data_length) {
    swdm::request r;
    r.write   = true;
    r.acc     = typeAccess ? swdm::access::type : swdm::access::byte;
    r.address = loc.address + off;
    r.length  = static_cast<std::uint8_t>(std::min<std::uint64_t>(swdm::max_data_length, size - off));
    r.width   = addressWidth(settings, r.address, r.length);
    std::uint8_t* const first = r.data;
    std::copy_n(mem.constBegin() + static_cast<qsizetype>(off), r.length, first);
    if (typeAccess && spec.endian == util::Endian::Little) {
      std::reverse(first, first + r.length);
    }
    out.push_back(r);
  }
  return out;
}


std::uint64_t ReadPlanner::cycleTimeMs(const std::vector<ReadBlock>& blocks, std::uint32_t baud)
{
  if (baud == 0U) {
    return 0U;
  }
  std::uint64_t bytes = 0;
  for (const ReadBlock& b : blocks) {
    bytes += swdm::request_size(b.req) + swdm::response_size(b.req);
  }
  return (bytes * 10U * 1000U + baud - 1U) / baud;
}


namespace {
  // time of the given number of CAN frames in ms, rounded up
  std::uint64_t canFramesTimeMs(std::uint64_t frames, int bitrate, bool extendedIds)
  {
    const std::uint64_t rate = bitrate > 0 ? static_cast<std::uint64_t>(bitrate) : 125000U;
    const std::uint64_t bits = frames * (extendedIds ? 160U : 135U);
    return (bits * 1000U + rate - 1U) / rate;
  }
}


std::uint64_t ReadPlanner::canWireTimeMs(std::uint64_t requestBytes, std::uint64_t responseBytes, int bitrate,
                                         bool extendedIds)
{
  return canFramesTimeMs(canFrames(requestBytes) + canFrames(responseBytes), bitrate, extendedIds);
}


std::uint64_t ReadPlanner::cycleTimeMs(const std::vector<ReadBlock>& blocks, const ConnectionSettings& connection)
{
  if (!connection.isCan()) {
    return cycleTimeMs(blocks, static_cast<std::uint32_t>(std::max(0, connection.serial.baud)));
  }
  std::uint64_t frames = 0;
  for (const ReadBlock& b : blocks) {
    frames += canFrames(swdm::request_size(b.req)) + canFrames(swdm::response_size(b.req));
  }
  return canFramesTimeMs(frames, connection.can.bitrate, connection.can.extendedIds);
}


QByteArray ReadPlanner::toMemoryOrder(const swdm::request& req, const QByteArray& data, util::Endian endian)
{
  // type access is MSB first on the wire, byte access is in memory order
  QByteArray out = data;
  if (req.acc == swdm::access::type && endian == util::Endian::Little) {
    std::reverse(out.begin(), out.end());
  }
  return out;
}


std::vector<int> ReadPlanner::apply(MonitorList& list, const ReadBlock& block, swdm::status status,
                                    const QByteArray& data, util::Endian endian, qint64 nowMs)
{
  std::vector<int> touched;
  const QByteArray mem = (status == swdm::status::ok) ? toMemoryOrder(block.req, data, endian) : QByteArray();

  for (const Slice& sl : block.slices) {
    if (sl.row < 0 || sl.row >= static_cast<int>(list.rows.size())) {
      continue;
    }
    MonitorRow& row = list.rows[static_cast<std::size_t>(sl.row)];
    if (!row.loc.ok) {
      continue;
    }
    const qsizetype size = static_cast<qsizetype>(row.loc.size);

    if (status != swdm::status::ok || mem.size() < static_cast<qsizetype>(sl.blockOffset + sl.length)) {
      row.pendingOk = false;
      row.status    = toRowStatus(status == swdm::status::ok ? swdm::status::invalid_request : status);
      touched.push_back(sl.row);
      continue;
    }
    if (sl.rowOffset == 0U) {
      row.pending   = QByteArray(size, '\0');
      row.pendingOk = true;
    }
    if (row.pending.size() != size) {
      row.pending.resize(size);
    }
    std::copy_n(mem.constData() + sl.blockOffset, sl.length, row.pending.data() + sl.rowOffset);

    if (sl.lastOfRow) {
      if (row.pendingOk) {
        if (!row.value.isEmpty() && row.value != row.pending) {
          row.changedMs = nowMs;
        }
        row.value     = row.pending;
        row.status    = RowStatus::Ok;
        row.updatedMs = nowMs;
      }
      touched.push_back(sl.row);
    }
  }
  return touched;
}

} // namespace core
