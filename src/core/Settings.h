// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Session settings stored with a monitor list: connection (serial line or CAN) and SWDM protocol options.

#ifndef SDM_CORE_SETTINGS_H
#define SDM_CORE_SETTINGS_H

#include <QJsonObject>
#include <QString>

namespace core {

// How SWDM reaches the target
enum class Transport { Serial, Can };

QString   transportName(Transport t);               // "serial", "can"
Transport transportFromName(const QString& name);   // unknown = serial


struct SerialSettings
{
  QString port;                   // e.g. "COM5", "ttyUSB0", "cu.usbserial-1"
  int     baud            = 250;  // SWDM default: 1 ms tick, 4x oversampling
  int     wires           = 1;    // 1 = TX/RX tied (echo), 2 = separate lines
  int     timeoutMarginMs = 20;   // added to the transaction time: latency of the serial adapter

  bool oneWire() const { return wires == 1; }

  QJsonObject toJson() const;
  static SerialSettings fromJson(const QJsonObject& obj);   // missing keys keep their defaults
  bool operator==(const SerialSettings&) const = default;
};


// SWDM over CAN: the request bytes in 8 byte frames with the request id, the response in frames with the response id,
// frames that are not full padded with 0x00
struct CanSettings
{
  static constexpr int maxStandardId = 0x7FF;
  static constexpr int maxExtendedId = 0x1FFFFFFF;

  QString plugin;                   // Qt SerialBus plugin: "peakcan", "vectorcan", "socketcan" ...
  QString device;                   // interface of the plugin: "usb0", "can0" ...
  int     bitrate         = 500000; // bit/s, 0 = keep the bitrate of the interface
  int     requestId       = -1;     // -1 = not set
  int     responseId      = -1;     // -1 = not set
  bool    extendedIds     = false;  // 29 bit ids instead of 11 bit
  int     timeoutMarginMs = 20;     // added to the transaction time: latency of the CAN adapter

  bool idValid(int id) const { return id >= 0 && id <= (extendedIds ? maxExtendedId : maxStandardId); }
  // both ids set, in range and different
  bool idsValid() const { return idValid(requestId) && idValid(responseId) && requestId != responseId; }
  // port text of the port box: "peakcan:usb0"
  QString port() const { return plugin + QLatin1Char(':') + device; }

  static QString idText(int id);                // "0x601", empty for -1
  static int     idFromText(const QString& s);  // hex with or without 0x, -1 if invalid

  QJsonObject toJson() const;
  static CanSettings fromJson(const QJsonObject& obj);   // missing keys keep their defaults
  bool operator==(const CanSettings&) const = default;
};


struct ConnectionSettings
{
  Transport      transport = Transport::Serial;
  SerialSettings serial;
  CanSettings    can;

  bool isCan() const { return transport == Transport::Can; }
  // "COM5" or "peakcan:usb0"
  QString portName() const { return isCan() ? can.port() : serial.port; }

  // keys "transport", "serial" and "can" of a session object (monitor list, last session)
  void writeJson(QJsonObject& obj) const;
  static ConnectionSettings readJson(const QJsonObject& obj);
  bool operator==(const ConnectionSettings&) const = default;
};


enum class AddressWidthMode { Auto = 0, A16 = 16, A24 = 24, A32 = 32, A64 = 64 };

struct ProtocolSettings
{
  AddressWidthMode addressWidth  = AddressWidthMode::Auto;  // Auto = shortest width that fits
  bool             mergeAdjacent = true;                    // combine neighbouring rows into block reads

  QJsonObject toJson() const;
  static ProtocolSettings fromJson(const QJsonObject& obj);
  bool operator==(const ProtocolSettings&) const = default;
};

} // namespace core

#endif // SDM_CORE_SETTINGS_H
