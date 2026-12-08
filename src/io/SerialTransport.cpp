// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SerialTransport.h"

#include <QSerialPortInfo>

namespace io {

SerialTransport::SerialTransport(QObject* parent)
  : ITransport(parent)
{
  connect(&port_, &QSerialPort::readyRead, this, &ITransport::readyRead);
  connect(&port_, &QSerialPort::errorOccurred, this, &SerialTransport::onError);
}


SerialTransport::~SerialTransport()
{
  close();
}


void SerialTransport::setPortName(const QString& name)
{
  port_.setPortName(name);
}


void SerialTransport::setBaudRate(int baud)
{
  baud_ = baud;
  if (port_.isOpen()) {
    port_.setBaudRate(baud_);
  }
}


bool SerialTransport::open()
{
  if (port_.isOpen()) {
    return true;
  }
  if (!port_.open(QIODevice::ReadWrite)) {
    return false;
  }
  // custom (non-standard) baud rates are passed through as integer
  if (!port_.setBaudRate(baud_) ||
      !port_.setDataBits(QSerialPort::Data8) ||
      !port_.setParity(QSerialPort::NoParity) ||
      !port_.setStopBits(QSerialPort::OneStop) ||
      !port_.setFlowControl(QSerialPort::NoFlowControl)) {
    port_.close();
    return false;
  }
  // idle line is high (recessive): keep DTR/RTS in a defined state for adapters that use them as supply
  port_.setDataTerminalReady(true);
  port_.setRequestToSend(true);
  port_.clear();
  return true;
}


void SerialTransport::close()
{
  if (port_.isOpen()) {
    port_.close();
  }
}


bool SerialTransport::isOpen() const
{
  return port_.isOpen();
}


qint64 SerialTransport::write(const QByteArray& data)
{
  return port_.write(data);
}


QByteArray SerialTransport::readAll()
{
  return port_.readAll();
}


void SerialTransport::clear()
{
  if (port_.isOpen()) {
    port_.clear(QSerialPort::AllDirections);
  }
}


QString SerialTransport::errorString() const
{
  return port_.errorString();
}


void SerialTransport::onError(QSerialPort::SerialPortError e)
{
  if (!port_.isOpen()) {
    return;   // a failed open() also emits errors, open() reports them through its result
  }
  switch (e) {
    case QSerialPort::NoError :
    case QSerialPort::TimeoutError :
      return;
    case QSerialPort::ResourceError :         // device removed
    case QSerialPort::PermissionError :
    case QSerialPort::DeviceNotFoundError :
    case QSerialPort::ReadError :
    case QSerialPort::WriteError : {
      const QString msg = port_.errorString();
      port_.close();
      emit errorOccurred(msg);
      return;
    }
    default :
      // parity/framing etc. are protocol errors, handled by the CRC check
      return;
  }
}


QStringList SerialTransport::availablePorts()
{
  QStringList out;
  for (const QSerialPortInfo& info : QSerialPortInfo::availablePorts()) {
    out << info.portName();
  }
  out.sort(Qt::CaseInsensitive);
  return out;
}

} // namespace io
