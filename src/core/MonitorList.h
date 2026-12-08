// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// The monitor list: rows identified by symbol path, resolved against a SymbolDb,
// with the last read value and status of each row.

#ifndef SDM_CORE_MONITORLIST_H
#define SDM_CORE_MONITORLIST_H

#include "SymbolDb.h"
#include "ValueCodec.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <cstdint>
#include <vector>

namespace core {

enum class RowStatus : std::uint8_t {
  Unresolved,   // symbol not found in the ELF
  NotRead,      // resolved, no value yet
  Ok,
  Timeout,
  CrcError,
  SyncError,
  EchoError,
  Error         // invalid request (e.g. address does not fit the forced width)
};

QString rowStatusText(RowStatus s);


struct MonitorRow
{
  // persistent
  QString       path;
  DisplayFormat format = DisplayFormat::Auto;
  QJsonObject   extra;            // unknown JSON keys, written back unchanged

  // resolved against the symbol database
  Location      loc;
  QString       typeName;
  ValueSpec     spec;

  // runtime
  QByteArray    value;            // memory image, spec.size bytes
  QByteArray    pending;          // image being assembled from several read blocks
  bool          pendingOk = false;
  RowStatus     status    = RowStatus::Unresolved;
  qint64        updatedMs = 0;    // last successful read (ms since epoch)
  qint64        changedMs = 0;    // last value change

  QString valueText() const;
};


class MonitorList
{
public:
  std::vector<MonitorRow> rows;
  bool readOnly = false;

  int indexOf(const QString& path) const;

  // Adds a row (no duplicates), returns its index
  int add(const QString& path, DisplayFormat format = DisplayFormat::Auto);

  // Resolve one row / all rows against db (nullptr: no ELF loaded). Runtime values are reset.
  static void resolve(MonitorRow& row, const SymbolDb* db);
  void resolveAll(const SymbolDb* db);
};

} // namespace core

#endif // SDM_CORE_MONITORLIST_H
