// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// SWDM link: runs one master transaction at a time over a transport.
// Handles the response timeout, the 1-wire echo and the idle gap after errors
// (the slave resets its receiver after ~40 ms of idle line).

#ifndef SDM_IO_SWDMLINK_H
#define SDM_IO_SWDMLINK_H

#include "ITransport.h"

#include <swdm.h>

#include <QByteArray>
#include <QObject>
#include <QTimer>

namespace io {

class SwdmLink : public QObject
{
  Q_OBJECT

public:
  struct Stats
  {
    quint64 transactions = 0;
    quint64 ok           = 0;
    quint64 timeouts     = 0;
    quint64 crcErrors    = 0;
    quint64 syncErrors   = 0;
    quint64 echoErrors   = 0;
    quint64 other        = 0;
  };

  explicit SwdmLink(ITransport* transport, QObject* parent = nullptr);

  // Uses another transport (serial line or CAN), drops a running transaction
  void setTransport(ITransport* transport);
  ITransport* transport() const { return transport_; }

  void setEcho(bool echo) { master_.set_echo(echo); }   // 1-wire mode
  bool echo() const { return master_.echo(); }
  // Baud rate of a serial line for the byte times; 0 = no byte time (CAN: the frame time is in the margin)
  void setBaudRate(int baud) { baud_ = baud > 0 ? baud : 0; }
  void setTimeoutMargin(int ms) { margin_ = ms < 0 ? 0 : ms; }
  void setIdleGap(int ms) { idleGap_ = ms < 0 ? 0 : ms; }

  // Transport open and no transaction running
  bool isReady() const;

  // Starts a transaction, false if the link is not ready or the request is invalid
  bool transact(const swdm::request& req);

  // Drops a running transaction (e.g. when the port is closed)
  void abort();

  const Stats& stats() const { return stats_; }
  void resetStats() { stats_ = Stats {}; emit statsChanged(); }

signals:
  // Transaction complete: status and the read data (empty for writes and errors)
  void finished(swdm::status status, const QByteArray& data);
  // The link accepts the next transaction
  void ready();
  void statsChanged();

private:
  enum class State { Idle, Busy, Recovering };

  void onReadyRead();
  void onTimeout();
  void complete(swdm::status st);

  ITransport*  transport_;
  swdm::master master_;
  State        state_   = State::Idle;
  int          baud_    = 250;   // 0 = no byte time (CAN)
  int          margin_  = 20;
  int          idleGap_ = 60;
  QTimer       timeout_;
  QTimer       recover_;
  Stats        stats_;
};

// Text of a transaction status ("crc error" ...)
QString statusText(swdm::status s);

} // namespace io

Q_DECLARE_METATYPE(swdm::status)

#endif // SDM_IO_SWDMLINK_H
