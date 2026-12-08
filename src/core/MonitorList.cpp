// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "MonitorList.h"

namespace core {

QString rowStatusText(RowStatus s)
{
  switch (s) {
    case RowStatus::Unresolved : return QStringLiteral("missing");
    case RowStatus::NotRead    : return QStringLiteral("-");
    case RowStatus::Ok         : return QStringLiteral("ok");
    case RowStatus::Timeout    : return QStringLiteral("timeout");
    case RowStatus::CrcError   : return QStringLiteral("crc");
    case RowStatus::SyncError  : return QStringLiteral("sync");
    case RowStatus::EchoError  : return QStringLiteral("echo");
    case RowStatus::Error      : return QStringLiteral("error");
  }
  return {};
}


QString MonitorRow::valueText() const
{
  if (!loc.ok || value.isEmpty()) {
    return {};
  }
  return ValueCodec::format(spec, value, format);
}


int MonitorList::indexOf(const QString& path) const
{
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].path == path) {
      return static_cast<int>(i);
    }
  }
  return -1;
}


int MonitorList::add(const QString& path, DisplayFormat format)
{
  const int idx = indexOf(path);
  if (idx >= 0) {
    return idx;
  }
  MonitorRow row;
  row.path   = path;
  row.format = format;
  rows.push_back(std::move(row));
  return static_cast<int>(rows.size()) - 1;
}


void MonitorList::resolve(MonitorRow& row, const SymbolDb* db)
{
  row.value.clear();
  row.pending.clear();
  row.pendingOk = false;
  row.updatedMs = 0;
  row.changedMs = 0;
  if (!db) {
    row.loc      = Location {};
    row.loc.path = row.path;
    row.loc.error = QStringLiteral("no ELF loaded");
    row.typeName.clear();
    row.spec   = ValueSpec {};
    row.status = RowStatus::Unresolved;
    return;
  }
  row.loc = db->resolve(row.path);
  if (row.loc.ok) {
    row.typeName = db->typeName(row.loc.type);
    if (row.loc.bitSize) {
      row.typeName += QStringLiteral(" : %1").arg(row.loc.bitSize);
    }
    row.spec   = ValueSpec::fromLocation(*db, row.loc);
    row.status = RowStatus::NotRead;
  }
  else {
    row.typeName.clear();
    row.spec   = ValueSpec {};
    row.status = RowStatus::Unresolved;
  }
}


void MonitorList::resolveAll(const SymbolDb* db)
{
  for (MonitorRow& row : rows) {
    resolve(row, db);
  }
}

} // namespace core
