// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Builds the SWDM requests for one polling cycle and the write requests for a value.
//
// Read plan: rows are split into segments of at most 16 bytes, sorted by address and merged into
// byte access blocks when the gap between them costs less than the overhead of a new request.
// A block with a single aligned 1/2/4/8 byte scalar uses type access (one atomic access on the target).

#ifndef SDM_CORE_READPLANNER_H
#define SDM_CORE_READPLANNER_H

#include "MonitorList.h"
#include "Settings.h"

#include <swdm.h>

#include <QByteArray>

#include <cstdint>
#include <vector>

namespace core {

// Part of a read block that belongs to a row
struct Slice
{
  int           row         = -1;
  std::uint32_t rowOffset   = 0;   // offset in the row image
  std::uint32_t blockOffset = 0;   // offset in the block data
  std::uint32_t length      = 0;
  bool          lastOfRow   = false;
};


struct ReadBlock
{
  swdm::request      req;
  std::vector<Slice> slices;
};


class ReadPlanner
{
public:
  static std::vector<ReadBlock> plan(const MonitorList& list, const ProtocolSettings& settings);

  // Write requests for a memory image of a row (empty if the row is not writable / invalid)
  static std::vector<swdm::request> writeRequests(const MonitorRow& row, const QByteArray& mem,
                                                  const ProtocolSettings& settings);
  // The same for any location and value spec (action buttons)
  static std::vector<swdm::request> writeRequests(const Location& loc, const ValueSpec& spec, const QByteArray& mem,
                                                  const ProtocolSettings& settings);

  // Address width for a request according to the settings
  static swdm::addr_width addressWidth(const ProtocolSettings& settings, std::uint64_t address, std::size_t length);

  // Converts the response data of a block to the target memory order (type access is MSB first)
  static QByteArray toMemoryOrder(const swdm::request& req, const QByteArray& data, util::Endian endian);

  // Estimated duration of one polling cycle in ms: wire time of all requests and responses
  // at the given baud rate (1 start + 8 data + 1 stop bit per byte), without timeout margins
  static std::uint64_t cycleTimeMs(const std::vector<ReadBlock>& blocks, std::uint32_t baud);

  // The same with the wire timing of the connection: serial bytes at the baud rate, or CAN frames at the bitrate
  static std::uint64_t cycleTimeMs(const std::vector<ReadBlock>& blocks, const ConnectionSettings& connection);

  // CAN: number of 8 byte frames for the given number of bytes (the last one padded)
  static std::uint64_t canFrames(std::uint64_t bytes) { return (bytes + 7U) / 8U; }

  // CAN: worst case time in ms of the frames of one transaction (request and response). An 8 byte data frame takes
  // up to 135 bits with 11 bit ids and 160 bits with 29 bit ids (bit stuffing, interframe space).
  // Bitrate 0 (keep the interface's bitrate) counts as 125 kbit/s.
  static std::uint64_t canWireTimeMs(std::uint64_t requestBytes, std::uint64_t responseBytes, int bitrate, bool extendedIds);

  // Applies a block result to the rows. Returns the rows whose value changed or completed.
  static std::vector<int> apply(MonitorList& list, const ReadBlock& block, swdm::status status,
                                const QByteArray& data, util::Endian endian, qint64 nowMs);
};

} // namespace core

#endif // SDM_CORE_READPLANNER_H
