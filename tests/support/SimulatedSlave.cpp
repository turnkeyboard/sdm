// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SimulatedSlave.h"

#include <QTimer>

#include <vector>

#include <swdm.h>   // the original client (slave) of turnkeyboard: swdm::uart

namespace test {

namespace {
  constexpr int samplesPerBit = 4;   // SWDM_SAMPLE_PERIOD
}


// Slave with the line access routed into the simulation
struct SimulatedSlave::Slave : public swdm::uart
{
  mutable bool line   = true;   // line state seen by the slave (wired AND), set before service()
  mutable bool output = true;   // slave driver: true = released (high)

  bool get_line() const override { return line; }
  void set_line(bool value) const override { output = value; }
};


// Simulated UART receiver of the master, 4 samples per bit
class MasterRx
{
public:
  void sample(bool level, QByteArray& out)
  {
    if (!active_) {
      if (last_ && !level) {
        active_ = true;   // falling edge: start bit
        count_  = 0;
      }
      last_ = level;
      return;
    }
    last_ = level;
    ++count_;
    // sample in the middle of each bit: start bit at 2, data bit i at 2 + 4 * (i + 1), stop at 2 + 36
    const int pos = count_ - samplesPerBit / 2;
    if (pos < 0 || pos % samplesPerBit != 0) {
      return;
    }
    const int bit = pos / samplesPerBit;
    if (bit == 0) {
      if (level) {
        active_ = false;   // glitch, no start bit
      }
      byte_ = 0;
    }
    else if (bit <= 8) {
      if (level) {
        byte_ |= static_cast<std::uint8_t>(1U << (bit - 1));
      }
    }
    else {
      if (level) {
        out.append(static_cast<char>(byte_));
      }
      active_ = false;   // stop bit (framing errors dropped)
    }
  }

private:
  bool active_ = false;
  bool last_   = true;
  int  count_  = 0;
  std::uint8_t byte_ = 0;
};


SimulatedSlave::SimulatedSlave(bool oneWire, QObject* parent)
  : io::ITransport(parent)
  , oneWire_(oneWire)
  , slave_(std::make_unique<Slave>())
{
}


SimulatedSlave::~SimulatedSlave() = default;


qint64 SimulatedSlave::write(const QByteArray& data)
{
  if (!open_) {
    return -1;
  }
  simulate(data);
  QTimer::singleShot(0, this, [this]() {
    if (!rx_.isEmpty()) {
      emit readyRead();
    }
  });
  return data.size();
}


QByteArray SimulatedSlave::readAll()
{
  QByteArray out;
  out.swap(rx_);
  return out;
}


void SimulatedSlave::simulate(const QByteArray& tx)
{
  // master TX bit stream: idle, frames (start, 8 data LSB first, stop)
  std::vector<bool> stream;
  for (int i = 0; i < 2 * samplesPerBit; ++i) {
    stream.push_back(true);
  }
  for (char ch : tx) {
    const auto b = static_cast<std::uint8_t>(ch);
    auto pushBit = [&](bool v) {
      for (int i = 0; i < samplesPerBit; ++i) {
        stream.push_back(v);
      }
    };
    pushBit(false);
    for (int i = 0; i < 8; ++i) {
      pushBit(((b >> i) & 1U) != 0U);
    }
    pushBit(true);
  }

  MasterRx rx;
  QByteArray received;
  // run the request plus enough idle time for the longest response (18 bytes) and the idle reset
  const std::size_t total = stream.size() + 20U * 10U * samplesPerBit + 60U;
  for (std::size_t t = 0; t < total; ++t) {
    const bool masterOut = t < stream.size() ? stream[t] : true;
    const bool slaveOut  = slaveEnabled_ ? slave_->output : true;
    const bool line      = masterOut && slaveOut;   // open collector

    if (slaveEnabled_) {
      slave_->line = line;
      slave_->service();
    }
    ++ticks_;

    // master receiver: 1-wire sees the line (incl. own echo), 2-wire only the slave output
    rx.sample(oneWire_ ? line : slaveOut, received);
  }

  QByteArray echo;
  QByteArray response = received;
  if (oneWire_) {
    echo     = received.left(tx.size());
    response = received.mid(tx.size());
  }

  if (corruptEcho_ && !echo.isEmpty()) {
    echo[echo.size() / 2] = static_cast<char>(echo[echo.size() / 2] ^ 0x01);
    corruptEcho_ = false;
  }
  if (corruptIndex_ >= 0 && corruptIndex_ < response.size()) {
    response[corruptIndex_] = static_cast<char>(response[corruptIndex_] ^ 0x01);
    corruptIndex_ = -1;
  }
  rx_ += echo;
  rx_ += response;
}

} // namespace test
