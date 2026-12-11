// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "MonitorController.h"

#include "core/ValueCodec.h"

#include <QDateTime>

#include <limits>

namespace view {

MonitorController::MonitorController(MonitorModel* model, QObject* parent)
  : QObject(parent)
  , model_(model)
  , serialPort_(new io::SerialTransport(this))
  , canBus_(new io::CanTransport(this))
  , link_(new io::SwdmLink(serialPort_, this))
  , poller_(new io::Poller(link_, this))
{
  connect(poller_, &io::Poller::blockDone, this, &MonitorController::onBlockDone);
  connect(poller_, &io::Poller::writeDone, this, &MonitorController::onWriteDone);
  connect(poller_, &io::Poller::runningChanged, this, &MonitorController::pollingChanged);
  connect(poller_, &io::Poller::cycleCompleted, this, [this](qint64 ms) {
    lastCycleMs_ = ms;
    emit cycleCompleted(ms);
  });
  connect(link_, &io::SwdmLink::statsChanged, this, &MonitorController::statsChanged);
  connect(link_, &io::SwdmLink::finished, this, [this](swdm::status st, const QByteArray&) { onTransaction(st); });
  connect(serialPort_, &io::ITransport::errorOccurred, this, &MonitorController::onTransportError);
  connect(canBus_, &io::ITransport::errorOccurred, this, &MonitorController::onTransportError);
  connect(model_, &MonitorModel::structureChanged, this, &MonitorController::replan);
  connect(model_, &MonitorModel::writeRequested, this, [this](int row, const QString& text) {
    QString error;
    if (!writeValue(row, text, &error)) {
      emit message(tr("Write failed: %1").arg(error));
    }
  });
  configureLink();
}


core::ConnectionSettings MonitorController::withPort(core::ConnectionSettings c, const QString& port)
{
  QString plugin;
  QString device;
  if (io::CanTransport::parsePort(port, &plugin, &device)) {
    c.transport  = core::Transport::Can;
    c.can.plugin = plugin;
    c.can.device = device;
  }
  else {
    c.transport   = core::Transport::Serial;
    c.serial.port = port.trimmed();
  }
  return c;
}


void MonitorController::setConnectionSettings(const core::ConnectionSettings& c)
{
  const core::ConnectionSettings& o = connection_;
  // the port (or its CAN parameters) changed: reconnect; the baud rate and the margins apply at once
  const bool other = (c.transport != o.transport) ||
                     (c.isCan() ? (c.can.plugin != o.can.plugin || c.can.device != o.can.device ||
                                   c.can.bitrate != o.can.bitrate || c.can.requestId != o.can.requestId ||
                                   c.can.responseId != o.can.responseId || c.can.extendedIds != o.can.extendedIds)
                                : (c.serial.port != o.serial.port));
  const bool reopen  = isConnected() && other;
  const bool polling = isPolling();
  if (reopen) {
    closePort();
  }
  connection_ = c;
  configureLink();
  if (reopen) {
    QString error;
    if (!openPort(&error)) {
      emit message(error);
    }
    else if (polling) {
      startPolling();
    }
  }
}


void MonitorController::configureLink()
{
  if (connection_.isCan()) {
    const core::CanSettings& c = connection_.can;
    canBus_->setDevice(c.plugin, c.device);
    canBus_->setBitrate(c.bitrate);
    if (c.idsValid()) {
      canBus_->setIds(static_cast<quint32>(c.requestId), static_cast<quint32>(c.responseId), c.extendedIds);
    }
    // no echo and no byte time: the 100 ms response time of the client, the margin and the worst case frame time
    link_->setEcho(false);
    link_->setBaudRate(0);
    link_->setTimeoutMargin(c.timeoutMarginMs +
                            static_cast<int>(core::ReadPlanner::canWireTimeMs(swdm::max_request_size,
                                                                              swdm::max_response_size,
                                                                              c.bitrate, c.extendedIds)));
  }
  else {
    const core::SerialSettings& s = connection_.serial;
    serialPort_->setBaudRate(s.baud);
    link_->setEcho(s.oneWire());
    link_->setBaudRate(s.baud);
    link_->setTimeoutMargin(s.timeoutMarginMs);
  }
  io::ITransport* active = connection_.isCan() ? static_cast<io::ITransport*>(canBus_) : serialPort_;
  if (link_->transport() != active && !isConnected()) {
    link_->setTransport(active);
  }
}


void MonitorController::setProtocolSettings(const core::ProtocolSettings& p)
{
  protocol_ = p;
  replan();
}


bool MonitorController::openPort(QString* error)
{
  if (isConnected()) {
    return true;
  }
  auto fail = [error](const QString& text) {
    if (error) {
      *error = text;
    }
    return false;
  };
  if (connection_.isCan()) {
    const core::CanSettings& c = connection_.can;
    if (c.plugin.isEmpty() || c.device.isEmpty()) {
      return fail(tr("No CAN interface selected"));
    }
    if (!c.idsValid()) {
      return fail(tr("Set the CAN request and response IDs in Target → Settings"));
    }
  }
  else {
    if (connection_.serial.port.isEmpty()) {
      return fail(tr("No serial port selected"));
    }
    serialPort_->setPortName(connection_.serial.port);
  }
  configureLink();
  io::ITransport* transport = link_->transport();
  if (!transport->open()) {
    return fail(tr("Cannot open %1: %2").arg(connection_.portName(), transport->errorString()));
  }
  link_->abort();
  poller_->reset();
  setResponding(true);   // unknown until the first transaction
  emit connectionChanged(true);
  model_->setWriteEnabled(true);
  return true;
}


void MonitorController::closePort()
{
  const bool wasOpen = isConnected();
  stopPolling();
  poller_->reset();
  link_->abort();
  writes_.clear();   // the poller dropped the queued writes
  serialPort_->close();
  canBus_->close();
  model_->setWriteEnabled(false);
  if (wasOpen) {
    emit connectionChanged(false);
  }
}


bool MonitorController::isConnected() const
{
  return serialPort_->isOpen() || canBus_->isOpen();
}


void MonitorController::startPolling()
{
  if (!isConnected()) {
    QString error;
    if (!openPort(&error)) {
      emit message(error);
      return;
    }
  }
  poller_->start();
}


void MonitorController::stopPolling()
{
  poller_->stop();
}


bool MonitorController::isPolling() const
{
  return poller_->isRunning();
}


void MonitorController::readOnce()
{
  if (!isConnected()) {
    QString error;
    if (!openPort(&error)) {
      emit message(error);
      return;
    }
  }
  poller_->readOnce();
}


void MonitorController::replan()
{
  blocks_ = core::ReadPlanner::plan(model_->list(), protocol_);
  std::vector<swdm::request> reqs;
  reqs.reserve(blocks_.size());
  for (const auto& b : blocks_) {
    reqs.push_back(b.req);
  }
  poller_->setPlan(std::move(reqs));
}


bool MonitorController::writeValue(int row, const QString& text, QString* error)
{
  auto& rows = model_->list().rows;
  if (row < 0 || row >= static_cast<int>(rows.size())) {
    return false;
  }
  if (!canWrite(error)) {
    return false;
  }
  const core::MonitorRow& r = rows[static_cast<std::size_t>(row)];
  QByteArray mem;
  if (!core::ValueCodec::parse(r.spec, text, r.format, &mem, error)) {
    return false;
  }
  return queueWrite(r.loc, r.spec, mem, r.path, QString(), error);
}


bool MonitorController::writeAction(const core::ActionButton& action, QString* error)
{
  const core::ActionTarget t = action.prepare(model_->database());
  if (!t.ok) {
    if (error) *error = QStringLiteral("%1: %2").arg(action.text(), t.error);
    return false;
  }
  const QString done = tr("%1: wrote %2 to %3").arg(action.text(), action.value.trimmed(), t.loc.path);
  QString why;
  if (!queueWrite(t.loc, t.spec, t.mem, action.text(), done, &why)) {
    if (error) *error = QStringLiteral("%1: %2").arg(action.text(), why);
    return false;
  }
  return true;
}


bool MonitorController::canWrite(QString* error) const
{
  if (model_->list().readOnly) {
    if (error) *error = tr("the monitor list is read-only");
    return false;
  }
  if (!isConnected()) {
    if (error) *error = tr("not connected");
    return false;
  }
  return true;
}


bool MonitorController::queueWrite(const core::Location& loc, const core::ValueSpec& spec, const QByteArray& mem,
                                   const QString& name, const QString& doneText, QString* error)
{
  if (!canWrite(error)) {
    return false;
  }
  const auto reqs = core::ReadPlanner::writeRequests(loc, spec, mem, protocol_);
  if (reqs.empty()) {
    if (error) *error = tr("value is not writable");
    return false;
  }
  const int tag = nextWriteTag_;
  nextWriteTag_ = nextWriteTag_ == std::numeric_limits<int>::max() ? 0 : nextWriteTag_ + 1;
  writes_.insert(tag, PendingWrite { name, doneText, static_cast<int>(reqs.size()), false });
  for (const auto& req : reqs) {
    poller_->queueWrite(req, tag);
  }
  if (!isPolling()) {
    poller_->readOnce();   // show the written value
  }
  return true;
}


void MonitorController::onBlockDone(int generation, int index, swdm::status status, const QByteArray& data)
{
  if (generation != poller_->generation() || index < 0 || index >= static_cast<int>(blocks_.size())) {
    return;   // result of an outdated plan
  }
  const core::SymbolDb* db = model_->database();
  const util::Endian endian = db ? db->endian : util::Endian::Little;
  const auto touched = core::ReadPlanner::apply(model_->list(), blocks_[static_cast<std::size_t>(index)], status,
                                                data, endian, QDateTime::currentMSecsSinceEpoch());
  model_->rowsUpdated(touched);
}


void MonitorController::onWriteDone(int tag, swdm::status status)
{
  const auto it = writes_.find(tag);
  if (it == writes_.end()) {
    return;   // dropped when the port was closed
  }
  PendingWrite& w = it.value();
  if (status != swdm::status::ok && !w.failed) {
    w.failed = true;
    emit message(tr("Write %1 failed: %2").arg(w.name, io::statusText(status)));
  }
  if (--w.remaining > 0) {
    return;
  }
  if (!w.failed && !w.doneText.isEmpty()) {
    emit message(w.doneText);
  }
  writes_.erase(it);
}


void MonitorController::onTransaction(swdm::status status)
{
  switch (status) {
    case swdm::status::timeout:
      setResponding(false);
      break;
    case swdm::status::ok:
    case swdm::status::crc_error:
    case swdm::status::sync_error:
      setResponding(true);   // the client sent bytes, even if they were damaged
      break;
    default:
      break;                 // echo errors and invalid requests say nothing about the client
  }
}


void MonitorController::setResponding(bool responding)
{
  if (responding_ != responding) {
    responding_ = responding;
    emit clientRespondingChanged(responding);
  }
}


void MonitorController::onTransportError(const QString& msg)
{
  emit message(connection_.isCan() ? tr("CAN error: %1").arg(msg) : tr("Serial port error: %1").arg(msg));
  closePort();
  emit connectionChanged(false);
}

} // namespace view
