// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SwdmLink.h"

namespace io {

QString statusText(swdm::status s)
{
  switch (s) {
    case swdm::status::idle            : return QStringLiteral("idle");
    case swdm::status::pending         : return QStringLiteral("pending");
    case swdm::status::ok              : return QStringLiteral("ok");
    case swdm::status::timeout         : return QStringLiteral("timeout");
    case swdm::status::crc_error       : return QStringLiteral("crc error");
    case swdm::status::sync_error      : return QStringLiteral("sync error");
    case swdm::status::echo_error      : return QStringLiteral("echo error");
    case swdm::status::invalid_request : return QStringLiteral("invalid request");
  }
  return QStringLiteral("?");
}


SwdmLink::SwdmLink(ITransport* transport, QObject* parent)
  : QObject(parent)
  , transport_(transport)
{
  qRegisterMetaType<swdm::status>("swdm::status");

  timeout_.setSingleShot(true);
  timeout_.setTimerType(Qt::PreciseTimer);
  recover_.setSingleShot(true);
  recover_.setTimerType(Qt::PreciseTimer);

  if (transport_ != nullptr) {
    connect(transport_, &ITransport::readyRead, this, &SwdmLink::onReadyRead);
  }
  connect(&timeout_, &QTimer::timeout, this, &SwdmLink::onTimeout);
  connect(&recover_, &QTimer::timeout, this, [this]() {
    // the line was idle long enough: drop everything received meanwhile and continue
    if (transport_ != nullptr && transport_->isOpen()) {
      transport_->readAll();
    }
    state_ = State::Idle;
    emit ready();
  });
}


void SwdmLink::setTransport(ITransport* transport)
{
  if (transport == transport_) {
    return;
  }
  abort();
  if (transport_ != nullptr) {
    disconnect(transport_, &ITransport::readyRead, this, &SwdmLink::onReadyRead);
  }
  transport_ = transport;
  if (transport_ != nullptr) {
    connect(transport_, &ITransport::readyRead, this, &SwdmLink::onReadyRead);
  }
}


bool SwdmLink::isReady() const
{
  return state_ == State::Idle && transport_ != nullptr && transport_->isOpen();
}


bool SwdmLink::transact(const swdm::request& req)
{
  if (!isReady()) {
    return false;
  }
  const auto tx = master_.begin(req);
  if (tx.empty()) {
    return false;
  }
  transport_->readAll();   // stray bytes from before
  state_ = State::Busy;
  ++stats_.transactions;
  timeout_.start(static_cast<int>(swdm::transaction_time_ms(req, static_cast<std::uint32_t>(baud_),
                                                            static_cast<std::uint32_t>(margin_))));
  const QByteArray bytes(reinterpret_cast<const char*>(tx.data()), static_cast<qsizetype>(tx.size()));
  if (transport_->write(bytes) != bytes.size()) {
    master_.reset();
    complete(swdm::status::timeout);   // reported like a missing response
  }
  return true;
}


void SwdmLink::abort()
{
  timeout_.stop();
  recover_.stop();
  master_.reset();
  state_ = State::Idle;
}


void SwdmLink::onReadyRead()
{
  const QByteArray data = transport_->readAll();
  if (state_ != State::Busy || data.isEmpty()) {
    return;   // not in a transaction: stray bytes, or bytes during recovery
  }
  const swdm::status st = master_.feed(swdm::bytes(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                                   static_cast<std::size_t>(data.size())));
  if (st != swdm::status::pending) {
    complete(st);
  }
}


void SwdmLink::onTimeout()
{
  if (state_ == State::Busy) {
    complete(master_.timeout());
  }
}


void SwdmLink::complete(swdm::status st)
{
  timeout_.stop();
  switch (st) {
    case swdm::status::ok         : ++stats_.ok; break;
    case swdm::status::timeout    : ++stats_.timeouts; break;
    case swdm::status::crc_error  : ++stats_.crcErrors; break;
    case swdm::status::sync_error : ++stats_.syncErrors; break;
    case swdm::status::echo_error : ++stats_.echoErrors; break;
    default                       : ++stats_.other; break;
  }

  QByteArray data;
  if (st == swdm::status::ok) {
    const auto d = master_.data();
    data = QByteArray(reinterpret_cast<const char*>(d.data()), static_cast<qsizetype>(d.size()));
    state_ = State::Idle;
  }
  else {
    // let the line become idle, so the slave resynchronizes, before the next request
    state_ = State::Recovering;
    recover_.start(idleGap_);
  }
  emit statsChanged();
  emit finished(st, data);
  if (state_ == State::Idle) {
    QMetaObject::invokeMethod(this, &SwdmLink::ready, Qt::QueuedConnection);
  }
}

} // namespace io
