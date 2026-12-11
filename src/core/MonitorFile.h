// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Monitor list file (*.sdm.json): ELF path, connection and protocol settings, rows, action buttons.
// Unknown keys are kept and written back, so the format can be extended.

#ifndef SDM_CORE_MONITORFILE_H
#define SDM_CORE_MONITORFILE_H

#include "ActionButton.h"
#include "Settings.h"
#include "ValueCodec.h"

#include <QJsonObject>
#include <QString>

#include <vector>

namespace core {

struct MonitorItem
{
  QString       symbol;
  DisplayFormat format = DisplayFormat::Auto;
  QJsonObject   extra;
};


struct MonitorDocument
{
  static constexpr int currentVersion = 1;

  QString          elfPath;     // absolute path in memory, stored relative to the JSON file
  ConnectionSettings connection;   // transport, serial line, CAN
  ProtocolSettings protocol;
  bool             readOnly = false;
  std::vector<MonitorItem> items;
  std::vector<ActionButton> actions;   // toolbar buttons that write a fixed value
  QJsonObject      extra;       // unknown top level keys
  QJsonObject      serialExtra;
  QJsonObject      canExtra;
  QJsonObject      protocolExtra;
};


class MonitorFile
{
public:
  static constexpr const char* formatId  = "sdm-monitor";
  static constexpr const char* extension = ".sdm.json";

  static bool save(const QString& path, const MonitorDocument& doc, QString* error = nullptr);
  static bool load(const QString& path, MonitorDocument& doc, QString* error = nullptr, QString* warning = nullptr);

  static QJsonObject toJson(const MonitorDocument& doc, const QString& baseDir);
  static bool fromJson(const QJsonObject& obj, const QString& baseDir, MonitorDocument& doc,
                       QString* error = nullptr, QString* warning = nullptr);
};

} // namespace core

#endif // SDM_CORE_MONITORFILE_H
