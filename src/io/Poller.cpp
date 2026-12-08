// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "Poller.h"

#include <QTimer>

namespace io {

Poller::Poller(SwdmLink* link, QObject* parent)
  : QObject(parent)
  , link_(link)
{
  connect(link_, &SwdmLink::ready, this, &Poller::next);
  connect(link_, &SwdmLink::finished, this, &Poller::onFinished);
}


void Poller::setPlan(std::vector<swdm::request> plan)
{
  plan_  = std::move(plan);
  index_ = 0;
  ++generation_;
  QMetaObject::invokeMethod(this, &Poller::next, Qt::QueuedConnection);
}


void Poller::start()
{
  if (running_) {
    return;
  }
  running_ = true;
  index_   = 0;
  emit runningChanged(true);
  next();
}


void Poller::stop()
{
  if (!running_) {
    return;
  }
  running_ = false;
  once_    = false;
  emit runningChanged(false);
}


void Poller::readOnce()
{
  if (running_ || plan_.empty()) {
    return;
  }
  once_  = true;
  index_ = 0;
  next();
}


void Poller::queueWrite(const swdm::request& req, int tag)
{
  writes_.emplace_back(req, tag);
  next();
}


void Poller::reset()
{
  current_ = Current::None;
  index_   = 0;
  once_    = false;
  writes_.clear();
}


void Poller::next()
{
  if (current_ != Current::None || !link_->isReady()) {
    return;
  }

  if (!writes_.empty()) {
    const auto [req, tag] = writes_.front();
    writes_.pop_front();
    current_ = Current::Write;
    curTag_  = tag;
    if (!link_->transact(req)) {
      current_ = Current::None;
      emit writeDone(tag, swdm::status::invalid_request);
      QMetaObject::invokeMethod(this, &Poller::next, Qt::QueuedConnection);
    }
    return;
  }

  if ((!running_ && !once_) || plan_.empty()) {
    return;
  }
  if (index_ >= plan_.size()) {
    index_ = 0;
  }
  if (index_ == 0) {
    cycleTimer_.start();
  }
  current_  = Current::Read;
  curIndex_ = static_cast<int>(index_);
  curGen_   = generation_;
  const swdm::request req = plan_[index_++];
  if (!link_->transact(req)) {
    // invalid request (e.g. address does not fit the forced width): report and continue a bit later,
    // so a plan of invalid requests does not spin the event loop
    onFinished(swdm::status::invalid_request, {});
    QTimer::singleShot(invalidRetryMs, this, &Poller::next);
  }
}


void Poller::onFinished(swdm::status st, const QByteArray& data)
{
  const Current cur = current_;
  current_ = Current::None;

  if (cur == Current::Write) {
    emit writeDone(curTag_, st);
    return;
  }
  if (cur != Current::Read) {
    return;
  }
  emit blockDone(curGen_, curIndex_, st, data);
  if (curGen_ == generation_ && curIndex_ == static_cast<int>(plan_.size()) - 1) {
    emit cycleCompleted(cycleTimer_.elapsed());
    if (once_) {
      once_ = false;
    }
  }
}

} // namespace io
