// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SimulatedCanClient.h"

#include <QCanBus>
#include <QCanBusDevice>
#include <QCanBusFrame>

#include <swdm.h>   // the original client (slave)

namespace test {

SimulatedCanClient::SimulatedCanClient(quint32 requestId, quint32 responseId, QObject* parent)
  : QObject(parent)
  , requestId_(requestId)
  , responseId_(responseId)
  , client_(std::make_unique<swdm::client>())
{ }


SimulatedCanClient::~SimulatedCanClient()
{
  if (device_ != nullptr) {
    device_->disconnectDevice();
  }
}


bool SimulatedCanClient::open(const QString& device, QString* error)
{
  QString err;
  device_ = QCanBus::instance()->createDevice(QStringLiteral("virtualcan"), device, &err);
  if (device_ == nullptr) {
    if (error) {
      *error = err;
    }
    return false;
  }
  device_->setParent(this);
  connect(device_, &QCanBusDevice::framesReceived, this, &SimulatedCanClient::onFramesReceived);
  if (!device_->connectDevice()) {
    if (error) {
      *error = device_->errorString();
    }
    return false;
  }
  return true;
}


bool SimulatedCanClient::isConnected() const
{
  return device_ != nullptr && device_->state() == QCanBusDevice::ConnectedState;
}


bool SimulatedCanClient::sendFrame(quint32 id, const QByteArray& payload, bool extended)
{
  QCanBusFrame frame(id, payload);
  frame.setExtendedFrameFormat(extended);
  return device_ != nullptr && device_->writeFrame(frame);
}


void SimulatedCanClient::onFramesReceived()
{
  while (device_->framesAvailable() > 0) {
    const QCanBusFrame frame = device_->readFrame();
    if (frame.frameType() != QCanBusFrame::DataFrame || frame.frameId() != requestId_ ||
        frame.hasExtendedFrameFormat()) {
      continue;
    }
    ++frames_;
    if (!enabled_) {
      continue;   // offline
    }
    // record the frames of a request from the one with the request sync on (not the noise before)
    const QByteArray payload = frame.payload();
    if (newRequest_ && !payload.isEmpty() && static_cast<std::uint8_t>(payload[0]) == swdm::request_sync) {
      current_.clear();
      newRequest_ = false;
    }
    if (!newRequest_) {
      current_.append(payload);
    }
    for (char c : payload) {
      if (client_->receive(static_cast<std::uint8_t>(c))) {
        ++requests_;
        lastRequest_ = current_;
        newRequest_  = true;
        respond();
        break;   // the rest of the frame is padding
      }
    }
  }
}


void SimulatedCanClient::respond()
{
  QByteArray rsp;
  std::uint8_t b = 0;
  while (client_->transmit(b)) {
    if (rsp.size() == corruptIndex_) {
      b = static_cast<std::uint8_t>(b ^ 0x01U);
    }
    rsp.append(static_cast<char>(b));
  }
  corruptIndex_ = -1;
  for (qsizetype pos = 0; pos < rsp.size(); pos += 8) {
    QByteArray payload = rsp.mid(pos, 8);
    payload.append(8 - payload.size(), '\0');
    device_->writeFrame(QCanBusFrame(responseId_, payload));
  }
}

} // namespace test
