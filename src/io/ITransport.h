// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Abstract byte pipe used by the SWDM link (serial port, or a simulated slave in tests).

#ifndef SDM_IO_ITRANSPORT_H
#define SDM_IO_ITRANSPORT_H

#include <QByteArray>
#include <QObject>
#include <QString>

namespace io {

class ITransport : public QObject
{
  Q_OBJECT

public:
  using QObject::QObject;

  virtual bool open() = 0;
  virtual void close() = 0;
  virtual bool isOpen() const = 0;

  virtual qint64 write(const QByteArray& data) = 0;
  virtual QByteArray readAll() = 0;

  // Discards all buffered input and pending output
  virtual void clear() = 0;

  virtual QString errorString() const = 0;

signals:
  void readyRead();
  // Fatal error (device removed, ...), the transport is closed afterwards
  void errorOccurred(const QString& message);
};

} // namespace io

#endif // SDM_IO_ITRANSPORT_H
