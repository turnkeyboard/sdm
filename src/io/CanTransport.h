// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// SWDM over CAN: the request bytes go out in 8 byte data frames with the request id, the data frames with the
// response id come back as a byte stream. Frames that are not full are padded with 0x00: between requests the client
// ignores everything but the request sync 0x55, and the master stops at the end of the response.
// Any Qt SerialBus plugin (peakcan, vectorcan, systeccan, tinycan, passthrucan, socketcan, virtualcan).

#ifndef SDM_IO_CANTRANSPORT_H
#define SDM_IO_CANTRANSPORT_H

#include "ITransport.h"

#include <QCanBusDevice>
#include <QList>
#include <QStringList>

namespace io {

class CanTransport : public ITransport
{
  Q_OBJECT

public:
  static constexpr int  frameSize = 8;      // classic CAN
  static constexpr char padding   = 0x00;   // fills frames that are not full

  explicit CanTransport(QObject* parent = nullptr);
  ~CanTransport() override;

  // Take effect with the next open()
  void setDevice(const QString& plugin, const QString& device);
  void setBitrate(int bitrate);   // bit/s, 0 = keep the interface's bitrate
  void setIds(quint32 requestId, quint32 responseId, bool extended);

  bool open() override;
  void close() override;
  bool isOpen() const override;
  qint64 write(const QByteArray& data) override;
  QByteArray readAll() override;
  void clear() override;
  QString errorString() const override { return error_; }

  // The bytes as frame payloads: 8 bytes each, the last one padded with 0x00
  static QList<QByteArray> split(const QByteArray& data);

  // "plugin:device" of every CAN interface the plugins report, sorted. virtualcan is left out (it can be typed).
  static QStringList availablePorts();

  // "peakcan:usb0" -> "peakcan", "usb0". False if the text is no port of an installed plugin (e.g. "COM5").
  static bool parsePort(const QString& text, QString* plugin = nullptr, QString* device = nullptr);

private:
  void onFramesReceived();
  void onErrorOccurred(QCanBusDevice::CanBusError error);
  void onStateChanged(QCanBusDevice::CanBusDeviceState state);
  bool sendFrames(const QList<QByteArray>& payloads);
  void fail(const QString& message);   // fatal error: report and close

  QCanBusDevice*    device_ = nullptr;
  QString           plugin_;
  QString           deviceName_;
  int               bitrate_    = 500000;
  quint32           requestId_  = 0;
  quint32           responseId_ = 0;
  bool              extended_   = false;
  bool              opening_    = false;   // errors during open() are returned by open(), not signalled
  QByteArray        rx_;
  QList<QByteArray> pending_;              // written while the device is still connecting
  QString           error_;
};

} // namespace io

#endif // SDM_IO_CANTRANSPORT_H
