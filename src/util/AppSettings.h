// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Persistent application settings (QSettings): recent files, window layout, last session values.

#ifndef SDM_UTIL_APPSETTINGS_H
#define SDM_UTIL_APPSETTINGS_H

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace util {

class AppSettings
{
public:
  static constexpr int maxRecentFiles = 10;

  static QStringList recentLists();
  static void addRecentList(const QString& path);
  static void removeRecentList(const QString& path);

  static QString lastDirectory();
  static void setLastDirectory(const QString& dir);

  static QByteArray windowGeometry();
  static void setWindowGeometry(const QByteArray& geometry);
  static QByteArray windowState();
  static void setWindowState(const QByteArray& state);
  static QByteArray splitterState();
  static void setSplitterState(const QByteArray& state);
  static QByteArray monitorHeaderState();
  static void setMonitorHeaderState(const QByteArray& state);

  // last used session settings (serial + protocol) as JSON, used for new monitor lists
  static QJsonObject lastSessionSettings();
  static void setLastSessionSettings(const QJsonObject& obj);
};

} // namespace util

#endif // SDM_UTIL_APPSETTINGS_H
