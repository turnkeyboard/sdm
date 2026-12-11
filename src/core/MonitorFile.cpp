// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "MonitorFile.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

namespace core {

namespace {
  void setText(QString* out, const QString& msg)
  {
    if (out) {
      *out = msg;
    }
  }

  // keys of obj that are not in known
  QJsonObject unknownKeys(const QJsonObject& obj, std::initializer_list<const char*> known)
  {
    QJsonObject rest = obj;
    for (const char* k : known) {
      rest.remove(QLatin1String(k));
    }
    return rest;
  }

  // inserts all keys of extra that are not set in obj
  void mergeExtra(QJsonObject& obj, const QJsonObject& extra)
  {
    for (auto it = extra.begin(); it != extra.end(); ++it) {
      if (!obj.contains(it.key())) {
        obj.insert(it.key(), it.value());
      }
    }
  }
}


QJsonObject MonitorFile::toJson(const MonitorDocument& doc, const QString& baseDir)
{
  QJsonObject obj;
  obj.insert("format", QString::fromLatin1(formatId));
  obj.insert("version", MonitorDocument::currentVersion);
  QString elf;
  if (!doc.elfPath.isEmpty()) {
    elf = QDir(baseDir).relativeFilePath(doc.elfPath);
  }
  obj.insert("elf", elf);

  obj.insert("transport", transportName(doc.connection.transport));

  QJsonObject serial = doc.connection.serial.toJson();
  mergeExtra(serial, doc.serialExtra);
  obj.insert("serial", serial);

  // the CAN section only when it is used or was set once
  if (doc.connection.isCan() || !(doc.connection.can == CanSettings {}) || !doc.canExtra.isEmpty()) {
    QJsonObject can = doc.connection.can.toJson();
    mergeExtra(can, doc.canExtra);
    obj.insert("can", can);
  }

  QJsonObject protocol = doc.protocol.toJson();
  mergeExtra(protocol, doc.protocolExtra);
  obj.insert("protocol", protocol);

  obj.insert("readOnly", doc.readOnly);

  QJsonArray items;
  for (const MonitorItem& it : doc.items) {
    QJsonObject item {
      { "symbol", it.symbol },
      { "format", displayFormatName(it.format) }
    };
    mergeExtra(item, it.extra);
    items.append(item);
  }
  obj.insert("items", items);

  // only lists with buttons have the key
  if (!doc.actions.empty()) {
    QJsonArray actions;
    for (const ActionButton& a : doc.actions) {
      actions.append(a.toJson());
    }
    obj.insert("actions", actions);
  }

  mergeExtra(obj, doc.extra);
  return obj;
}


bool MonitorFile::fromJson(const QJsonObject& obj, const QString& baseDir, MonitorDocument& doc,
                           QString* error, QString* warning)
{
  doc = MonitorDocument {};
  if (obj.value("format").toString() != QLatin1String(formatId)) {
    setText(error, QStringLiteral("not an SDM monitor list (format must be \"%1\")").arg(QLatin1String(formatId)));
    return false;
  }
  const int version = obj.value("version").toInt(1);
  if (version > MonitorDocument::currentVersion) {
    setText(warning, QStringLiteral("file version %1 is newer than supported (%2), unknown entries are kept")
                       .arg(version).arg(MonitorDocument::currentVersion));
  }

  const QString elf = obj.value("elf").toString();
  if (!elf.isEmpty()) {
    doc.elfPath = QDir::cleanPath(QDir(baseDir).absoluteFilePath(elf));
  }

  doc.connection  = ConnectionSettings::readJson(obj);   // no "transport" (older files): serial
  doc.serialExtra = unknownKeys(obj.value("serial").toObject(), { "port", "baud", "wire", "timeoutMarginMs" });
  doc.canExtra    = unknownKeys(obj.value("can").toObject(),
                                { "plugin", "device", "bitrate", "requestId", "responseId", "extendedIds", "timeoutMarginMs" });

  const QJsonObject protocol = obj.value("protocol").toObject();
  doc.protocol      = ProtocolSettings::fromJson(protocol);
  doc.protocolExtra = unknownKeys(protocol, { "addressWidth", "mergeAdjacent" });

  doc.readOnly = obj.value("readOnly").toBool(false);

  const QJsonArray items = obj.value("items").toArray();
  for (const QJsonValue& v : items) {
    const QJsonObject io = v.toObject();
    MonitorItem it;
    it.symbol = io.value("symbol").toString().trimmed();
    if (it.symbol.isEmpty()) {
      continue;
    }
    it.format = displayFormatFromName(io.value("format").toString());
    it.extra  = unknownKeys(io, { "symbol", "format" });
    doc.items.push_back(std::move(it));
  }

  const QJsonArray actions = obj.value("actions").toArray();
  for (const QJsonValue& v : actions) {
    if (v.isObject()) {
      doc.actions.push_back(ActionButton::fromJson(v.toObject()));
    }
  }

  doc.extra = unknownKeys(obj, { "format", "version", "elf", "transport", "serial", "can", "protocol", "readOnly", "items",
                                 "actions" });
  return true;
}


bool MonitorFile::save(const QString& path, const MonitorDocument& doc, QString* error)
{
  const QString baseDir = QFileInfo(path).absolutePath();
  const QJsonDocument json(toJson(doc, baseDir));
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    setText(error, file.errorString());
    return false;
  }
  file.write(json.toJson(QJsonDocument::Indented));
  if (!file.commit()) {
    setText(error, file.errorString());
    return false;
  }
  return true;
}


bool MonitorFile::load(const QString& path, MonitorDocument& doc, QString* error, QString* warning)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    setText(error, file.errorString());
    return false;
  }
  QJsonParseError pe;
  const QJsonDocument json = QJsonDocument::fromJson(file.readAll(), &pe);
  if (pe.error != QJsonParseError::NoError) {
    setText(error, QStringLiteral("JSON error at offset %1: %2").arg(pe.offset).arg(pe.errorString()));
    return false;
  }
  if (!json.isObject()) {
    setText(error, QStringLiteral("JSON root is not an object"));
    return false;
  }
  return fromJson(json.object(), QFileInfo(path).absolutePath(), doc, error, warning);
}

} // namespace core
