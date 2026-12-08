// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Serial port transport: 8N1, no flow control, any (also non-standard) baud rate.

#ifndef SDM_IO_SERIALTRANSPORT_H
#define SDM_IO_SERIALTRANSPORT_H

#include "ITransport.h"

#include <QSerialPort>

namespace io {

class SerialTransport : public ITransport
{
  Q_OBJECT

public:
  explicit SerialTransport(QObject* parent = nullptr);
  ~SerialTransport() override;

  void setPortName(const QString& name);
  void setBaudRate(int baud);

  bool open() override;
  void close() override;
  bool isOpen() const override;
  qint64 write(const QByteArray& data) override;
  QByteArray readAll() override;
  void clear() override;
  QString errorString() const override;

  // Names of the available serial ports, sorted
  static QStringList availablePorts();

private:
  void onError(QSerialPort::SerialPortError e);

  QSerialPort port_;
  int         baud_ = 250;
};

} // namespace io

#endif // SDM_IO_SERIALTRANSPORT_H
