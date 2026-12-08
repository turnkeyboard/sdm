// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "Settings.h"

namespace core {

QString transportName(Transport t)
{
  return t == Transport::Can ? QStringLiteral("can") : QStringLiteral("serial");
}


Transport transportFromName(const QString& name)
{
  return name.compare(QLatin1String("can"), Qt::CaseInsensitive) == 0 ? Transport::Can : Transport::Serial;
}


QJsonObject SerialSettings::toJson() const
{
  return QJsonObject {
    { "port",            port },
    { "baud",            baud },
    { "wire",            wires },
    { "timeoutMarginMs", timeoutMarginMs }
  };
}


SerialSettings SerialSettings::fromJson(const QJsonObject& obj)
{
  SerialSettings s;
  s.port            = obj.value("port").toString(s.port);
  s.baud            = obj.value("baud").toInt(s.baud);
  s.wires           = obj.value("wire").toInt(s.wires) == 2 ? 2 : 1;
  s.timeoutMarginMs = obj.value("timeoutMarginMs").toInt(s.timeoutMarginMs);
  if (s.baud <= 0) {
    s.baud = 250;
  }
  if (s.timeoutMarginMs < 0) {
    s.timeoutMarginMs = 0;
  }
  return s;
}


QString CanSettings::idText(int id)
{
  if (id < 0) {
    return {};
  }
  return QStringLiteral("0x") + QString::number(id, 16).toUpper().rightJustified(3, QLatin1Char('0'));
}


int CanSettings::idFromText(const QString& s)
{
  QString t = s.trimmed();
  if (t.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
    t = t.mid(2);
  }
  if (t.isEmpty() || t.size() > 8) {
    return -1;
  }
  bool ok = false;
  const uint v = t.toUInt(&ok, 16);
  if (!ok || v > static_cast<uint>(maxExtendedId)) {
    return -1;
  }
  return static_cast<int>(v);
}


QJsonObject CanSettings::toJson() const
{
  QJsonObject obj {
    { "plugin",          plugin },
    { "device",          device },
    { "bitrate",         bitrate },
    { "extendedIds",     extendedIds },
    { "timeoutMarginMs", timeoutMarginMs }
  };
  if (requestId >= 0) {
    obj.insert("requestId", idText(requestId));
  }
  if (responseId >= 0) {
    obj.insert("responseId", idText(responseId));
  }
  return obj;
}


CanSettings CanSettings::fromJson(const QJsonObject& obj)
{
  // an id is a hex string ("0x601") or a number
  auto id = [&obj](const char* key) {
    const QJsonValue v = obj.value(QLatin1String(key));
    if (v.isDouble()) {
      const double d = v.toDouble();
      return (d >= 0.0 && d <= maxExtendedId) ? static_cast<int>(d) : -1;
    }
    return idFromText(v.toString());
  };
  CanSettings c;
  c.plugin          = obj.value("plugin").toString(c.plugin).trimmed();
  c.device          = obj.value("device").toString(c.device).trimmed();
  c.bitrate         = obj.value("bitrate").toInt(c.bitrate);
  c.extendedIds     = obj.value("extendedIds").toBool(c.extendedIds);
  c.requestId       = id("requestId");
  c.responseId      = id("responseId");
  c.timeoutMarginMs = obj.value("timeoutMarginMs").toInt(c.timeoutMarginMs);
  if (c.bitrate < 0) {
    c.bitrate = 0;
  }
  if (c.timeoutMarginMs < 0) {
    c.timeoutMarginMs = 0;
  }
  return c;
}


void ConnectionSettings::writeJson(QJsonObject& obj) const
{
  obj.insert("transport", transportName(transport));
  obj.insert("serial", serial.toJson());
  obj.insert("can", can.toJson());
}


ConnectionSettings ConnectionSettings::readJson(const QJsonObject& obj)
{
  ConnectionSettings c;
  c.transport = transportFromName(obj.value("transport").toString());
  c.serial    = SerialSettings::fromJson(obj.value("serial").toObject());
  c.can       = CanSettings::fromJson(obj.value("can").toObject());
  return c;
}


QJsonObject ProtocolSettings::toJson() const
{
  QString aw;
  switch (addressWidth) {
    case AddressWidthMode::Auto : aw = "auto"; break;
    case AddressWidthMode::A16  : aw = "16";   break;
    case AddressWidthMode::A24  : aw = "24";   break;
    case AddressWidthMode::A32  : aw = "32";   break;
    case AddressWidthMode::A64  : aw = "64";   break;
  }
  return QJsonObject {
    { "addressWidth",  aw },
    { "mergeAdjacent", mergeAdjacent }
  };
}


ProtocolSettings ProtocolSettings::fromJson(const QJsonObject& obj)
{
  ProtocolSettings p;
  const QString aw = obj.value("addressWidth").toVariant().toString();
  if (aw == "16")      p.addressWidth = AddressWidthMode::A16;
  else if (aw == "24") p.addressWidth = AddressWidthMode::A24;
  else if (aw == "32") p.addressWidth = AddressWidthMode::A32;
  else if (aw == "64") p.addressWidth = AddressWidthMode::A64;
  else                 p.addressWidth = AddressWidthMode::Auto;
  p.mergeAdjacent = obj.value("mergeAdjacent").toBool(p.mergeAdjacent);
  return p;
}

} // namespace core
