// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Connects the monitor list with the SWDM link: serial port or CAN, read plan, polling and writes.

#ifndef SDM_VIEW_MONITORCONTROLLER_H
#define SDM_VIEW_MONITORCONTROLLER_H

#include "MonitorModel.h"
#include "core/ReadPlanner.h"
#include "core/Settings.h"
#include "io/CanTransport.h"
#include "io/Poller.h"
#include "io/SerialTransport.h"
#include "io/SwdmLink.h"

#include <QObject>

#include <vector>

namespace view {

class MonitorController : public QObject
{
  Q_OBJECT

public:
  explicit MonitorController(MonitorModel* model, QObject* parent = nullptr);

  void setConnectionSettings(const core::ConnectionSettings& c);
  const core::ConnectionSettings& connectionSettings() const { return connection_; }
  // c with the port of the port box: a CAN port ("peakcan:usb0") selects CAN, any other text the serial port
  static core::ConnectionSettings withPort(core::ConnectionSettings c, const QString& port);
  void setProtocolSettings(const core::ProtocolSettings& p);
  const core::ProtocolSettings& protocolSettings() const { return protocol_; }

  bool openPort(QString* error);
  void closePort();
  bool isConnected() const;
  // false after the last transaction timed out: the port is open but the client does not answer
  bool isClientResponding() const { return responding_; }

  void startPolling();
  void stopPolling();
  bool isPolling() const;
  void readOnce();

  // Parses text for the row and queues the write requests
  bool writeValue(int row, const QString& text, QString* error);

  const io::SwdmLink::Stats& stats() const { return link_->stats(); }
  void resetStats() { link_->resetStats(); }
  qint64 lastCycleMs() const { return lastCycleMs_; }
  std::size_t blockCount() const { return blocks_.size(); }

  // Rebuild the read plan (rows/database/settings changed)
  void replan();

signals:
  void connectionChanged(bool connected);
  void pollingChanged(bool polling);
  void clientRespondingChanged(bool responding);
  void cycleCompleted(qint64 ms);
  void statsChanged();
  void message(const QString& text);

private:
  void onBlockDone(int generation, int index, swdm::status status, const QByteArray& data);
  void onWriteDone(int tag, swdm::status status);
  void onTransportError(const QString& msg);
  void onTransaction(swdm::status status);
  void setResponding(bool responding);
  void configureLink();   // transport, echo, byte time and margin of the connection

  MonitorModel*          model_;
  io::SerialTransport*   serialPort_;
  io::CanTransport*      canBus_;
  io::SwdmLink*          link_;
  io::Poller*            poller_;
  core::ConnectionSettings connection_;
  core::ProtocolSettings protocol_;
  std::vector<core::ReadBlock> blocks_;
  qint64                 lastCycleMs_ = 0;
  bool                   responding_  = true;
};

} // namespace view

#endif // SDM_VIEW_MONITORCONTROLLER_H
