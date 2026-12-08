// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "AppSettings.h"

#include <QDir>
#include <QJsonDocument>
#include <QSettings>

namespace util {

namespace {
  constexpr auto keyRecent        = "recentLists";
  constexpr auto keyLastDir       = "lastDirectory";
  constexpr auto keyGeometry      = "window/geometry";
  constexpr auto keyState         = "window/state";
  constexpr auto keySplitter      = "window/splitter";
  constexpr auto keyMonitorHeader = "window/monitorHeader";
  constexpr auto keySession       = "session";
}


QStringList AppSettings::recentLists()
{
  return QSettings().value(keyRecent).toStringList();
}


void AppSettings::addRecentList(const QString& path)
{
  const QString p = QDir::cleanPath(path);
  QStringList list = recentLists();
  list.removeAll(p);
  list.prepend(p);
  while (list.size() > maxRecentFiles) {
    list.removeLast();
  }
  QSettings().setValue(keyRecent, list);
}


void AppSettings::removeRecentList(const QString& path)
{
  QStringList list = recentLists();
  list.removeAll(QDir::cleanPath(path));
  QSettings().setValue(keyRecent, list);
}



QString AppSettings::lastDirectory()                { return QSettings().value(keyLastDir).toString(); }
void AppSettings::setLastDirectory(const QString& dir) { QSettings().setValue(keyLastDir, dir); }

QByteArray AppSettings::windowGeometry()            { return QSettings().value(keyGeometry).toByteArray(); }
void AppSettings::setWindowGeometry(const QByteArray& v) { QSettings().setValue(keyGeometry, v); }
QByteArray AppSettings::windowState()               { return QSettings().value(keyState).toByteArray(); }
void AppSettings::setWindowState(const QByteArray& v)    { QSettings().setValue(keyState, v); }
QByteArray AppSettings::splitterState()             { return QSettings().value(keySplitter).toByteArray(); }
void AppSettings::setSplitterState(const QByteArray& v)  { QSettings().setValue(keySplitter, v); }
QByteArray AppSettings::monitorHeaderState()        { return QSettings().value(keyMonitorHeader).toByteArray(); }
void AppSettings::setMonitorHeaderState(const QByteArray& v) { QSettings().setValue(keyMonitorHeader, v); }


QJsonObject AppSettings::lastSessionSettings()
{
  const QByteArray json = QSettings().value(keySession).toByteArray();
  return QJsonDocument::fromJson(json).object();
}


void AppSettings::setLastSessionSettings(const QJsonObject& obj)
{
  QSettings().setValue(keySession, QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

} // namespace util
