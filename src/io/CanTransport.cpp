// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "CanTransport.h"

#include <QCanBus>
#include <QCanBusFrame>
#include <QVariant>

#include <utility>

namespace io {

namespace {
  const QLatin1String virtualPlugin("virtualcan");
}


CanTransport::CanTransport(QObject* parent)
  : ITransport(parent)
{ }


CanTransport::~CanTransport()
{
  close();
}


void CanTransport::setDevice(const QString& plugin, const QString& device)
{
  plugin_     = plugin;
  deviceName_ = device;
}


void CanTransport::setBitrate(int bitrate)
{
  bitrate_ = bitrate > 0 ? bitrate : 0;
}


void CanTransport::setIds(quint32 requestId, quint32 responseId, bool extended)
{
  requestId_  = requestId;
  responseId_ = responseId;
  extended_   = extended;
}


bool CanTransport::open()
{
  close();
  error_.clear();
  QString err;
  QCanBusDevice* dev = QCanBus::instance()->createDevice(plugin_, deviceName_, &err);
  if (dev == nullptr) {
    error_ = err.isEmpty() ? tr("CAN plugin \"%1\" not found").arg(plugin_) : err;
    return false;
  }
  dev->setParent(this);
  device_ = dev;
  connect(dev, &QCanBusDevice::framesReceived, this, &CanTransport::onFramesReceived);
  connect(dev, &QCanBusDevice::errorOccurred, this, &CanTransport::onErrorOccurred);
  connect(dev, &QCanBusDevice::stateChanged, this, &CanTransport::onStateChanged);
  if (bitrate_ > 0) {
    dev->setConfigurationParameter(QCanBusDevice::BitRateKey, QVariant(bitrate_));
  }

  opening_ = true;
  const bool ok = dev->connectDevice();
  opening_ = false;
  if (!ok) {
    if (error_.isEmpty()) {
      error_ = dev->errorString();
    }
    close();
    return false;
  }
  return true;
}


void CanTransport::close()
{
  pending_.clear();
  rx_.clear();
  if (device_ == nullptr) {
    return;
  }
  QCanBusDevice* dev = device_;
  device_ = nullptr;
  dev->disconnect(this);
  if (dev->state() != QCanBusDevice::UnconnectedState) {
    dev->disconnectDevice();
  }
  dev->deleteLater();   // may be inside one of its signals
}


bool CanTransport::isOpen() const
{
  return device_ != nullptr && (device_->state() == QCanBusDevice::ConnectedState ||
                                device_->state() == QCanBusDevice::ConnectingState);
}


qint64 CanTransport::write(const QByteArray& data)
{
  if (!isOpen()) {
    return -1;
  }
  const QList<QByteArray> payloads = split(data);
  if (device_->state() != QCanBusDevice::ConnectedState) {
    pending_.append(payloads);   // sent when connected
    return data.size();
  }
  return sendFrames(payloads) ? data.size() : -1;
}


QByteArray CanTransport::readAll()
{
  QByteArray out;
  out.swap(rx_);
  return out;
}


void CanTransport::clear()
{
  // only the own buffers: QCanBusDevice::clear() is not supported by every plugin
  rx_.clear();
  pending_.clear();
}


QList<QByteArray> CanTransport::split(const QByteArray& data)
{
  QList<QByteArray> out;
  for (qsizetype pos = 0; pos < data.size(); pos += frameSize) {
    QByteArray payload = data.mid(pos, frameSize);
    payload.append(frameSize - payload.size(), padding);
    out.append(payload);
  }
  return out;
}


QStringList CanTransport::availablePorts()
{
  QStringList out;
  QCanBus* bus = QCanBus::instance();
  for (const QString& plugin : bus->plugins()) {
    if (plugin == virtualPlugin) {
      continue;
    }
    for (const QCanBusDeviceInfo& info : bus->availableDevices(plugin)) {
      out.append(plugin + QLatin1Char(':') + info.name());
    }
  }
  out.sort();
  return out;
}


bool CanTransport::parsePort(const QString& text, QString* plugin, QString* device)
{
  const QString t = text.trimmed();
  const qsizetype colon = t.indexOf(QLatin1Char(':'));
  if (colon <= 0 || colon + 1 >= t.size()) {
    return false;
  }
  const QString p = t.left(colon);
  if (!QCanBus::instance()->plugins().contains(p)) {
    return false;
  }
  if (plugin != nullptr) {
    *plugin = p;
  }
  if (device != nullptr) {
    *device = t.mid(colon + 1);
  }
  return true;
}


void CanTransport::onFramesReceived()
{
  bool any = false;
  while (device_ != nullptr && device_->framesAvailable() > 0) {
    const QCanBusFrame frame = device_->readFrame();
    if (frame.frameType() != QCanBusFrame::DataFrame || frame.hasLocalEcho() ||
        frame.frameId() != responseId_ || frame.hasExtendedFrameFormat() != extended_) {
      continue;   // other traffic on the bus, error and remote frames
    }
    rx_.append(frame.payload());
    any = true;
  }
  if (any) {
    emit readyRead();
  }
}


void CanTransport::onErrorOccurred(QCanBusDevice::CanBusError error)
{
  if (device_ == nullptr || error == QCanBusDevice::NoError) {
    return;
  }
  error_ = device_->errorString();
  if (opening_) {
    return;   // returned by open()
  }
  // a lost connection is fatal; read, write and bus errors show up as timeouts of the transactions
  if (error == QCanBusDevice::ConnectionError) {
    fail(error_);
  }
}


void CanTransport::onStateChanged(QCanBusDevice::CanBusDeviceState state)
{
  if (device_ == nullptr) {
    return;
  }
  if (state == QCanBusDevice::ConnectedState && !pending_.isEmpty()) {
    const QList<QByteArray> frames = std::exchange(pending_, {});
    sendFrames(frames);   // a failure is a timeout of the transaction
  }
  else if (state == QCanBusDevice::UnconnectedState && !opening_) {
    fail(error_.isEmpty() ? tr("CAN interface %1:%2 disconnected").arg(plugin_, deviceName_) : error_);
  }
}


bool CanTransport::sendFrames(const QList<QByteArray>& payloads)
{
  for (const QByteArray& payload : payloads) {
    QCanBusFrame frame(requestId_, payload);
    frame.setExtendedFrameFormat(extended_);
    if (device_ == nullptr || !device_->writeFrame(frame)) {
      if (device_ != nullptr) {
        error_ = device_->errorString();
      }
      return false;
    }
  }
  return true;
}


void CanTransport::fail(const QString& message)
{
  close();
  emit errorOccurred(message);
}

} // namespace io
