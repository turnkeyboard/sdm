// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Cyclic poller: sends the read requests of the current plan in a loop. Queued writes are
// served first, between two reads.

#ifndef SDM_IO_POLLER_H
#define SDM_IO_POLLER_H

#include "SwdmLink.h"

#include <QElapsedTimer>
#include <QObject>

#include <deque>
#include <vector>

namespace io {

class Poller : public QObject
{
  Q_OBJECT

public:
  explicit Poller(SwdmLink* link, QObject* parent = nullptr);

  // New read plan; restarts the cycle. Results of the old plan carry the old generation.
  void setPlan(std::vector<swdm::request> plan);
  int generation() const { return generation_; }

  void start();
  void stop();
  bool isRunning() const { return running_; }

  // Read the plan once (also when stopped)
  void readOnce();

  void queueWrite(const swdm::request& req, int tag);

  // Drops the current transaction state (port closed)
  void reset();

signals:
  void blockDone(int generation, int index, swdm::status status, const QByteArray& data);
  void writeDone(int tag, swdm::status status);
  void cycleCompleted(qint64 ms);
  void runningChanged(bool running);

private:
  enum class Current { None, Read, Write };
  static constexpr int invalidRetryMs = 10;   // delay after an invalid request

  void next();
  void onFinished(swdm::status st, const QByteArray& data);

  SwdmLink*  link_;
  bool       running_  = false;
  bool       once_     = false;
  int        generation_ = 0;
  std::vector<swdm::request> plan_;
  std::size_t index_   = 0;

  Current    current_  = Current::None;
  int        curIndex_ = -1;
  int        curGen_   = 0;
  int        curTag_   = 0;
  std::deque<std::pair<swdm::request, int>> writes_;
  QElapsedTimer cycleTimer_;
};

} // namespace io

#endif // SDM_IO_POLLER_H
