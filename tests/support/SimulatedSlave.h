// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Transport that runs the original SWDM client (swdm::uart of src/lib/swdm/swdm.h) in a bit level simulation:
// the master's UART frames are clocked into swdm::uart::service() at 4 samples per bit
// (1 ms tick, 250 Bd), the slave's line output is decoded by a simulated master UART.
// The line is open collector (wired AND): in 1-wire mode the master receives its own echo.
// The slave accesses host memory, so test variables are plain host objects.

#ifndef SDM_TEST_SIMULATEDSLAVE_H
#define SDM_TEST_SIMULATEDSLAVE_H

#include "io/ITransport.h"

#include <QByteArray>

#include <memory>

namespace test {

class SimulatedSlave : public io::ITransport
{
  Q_OBJECT

public:
  explicit SimulatedSlave(bool oneWire, QObject* parent = nullptr);
  ~SimulatedSlave() override;

  bool open() override { open_ = true; return true; }
  void close() override { open_ = false; }
  bool isOpen() const override { return open_; }
  qint64 write(const QByteArray& data) override;
  QByteArray readAll() override;
  void clear() override { rx_.clear(); }
  QString errorString() const override { return {}; }

  // fault injection
  void setSlaveEnabled(bool on) { slaveEnabled_ = on; }   // no response (timeout)
  void corruptNextResponseByte(int index) { corruptIndex_ = index; }   // flip bit 0 of response byte
  void corruptNextEcho() { corruptEcho_ = true; }

  quint64 ticks() const { return ticks_; }

private:
  struct Slave;
  void simulate(const QByteArray& tx);

  bool open_ = false;
  bool oneWire_;
  bool slaveEnabled_ = true;
  int  corruptIndex_ = -1;
  bool corruptEcho_  = false;
  QByteArray rx_;
  quint64 ticks_ = 0;
  std::unique_ptr<Slave> slave_;
};

} // namespace test

#endif
