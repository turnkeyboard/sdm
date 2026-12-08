// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Target side of SWDM over CAN for the tests: the original swdm::client on host memory behind a second VirtualCAN
// device on the same bus. The payload of every request frame goes byte by byte into receive(); when a request is
// complete, the response is sent at once in 8 byte frames with the response id, padded with 0x00, and the rest of the
// request frame (its padding) is dropped, as a firmware does.

#ifndef SDM_TEST_SIMULATEDCANCLIENT_H
#define SDM_TEST_SIMULATEDCANCLIENT_H

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>

#include <memory>

class QCanBusDevice;
namespace swdm { class client; }

namespace test {

class SimulatedCanClient : public QObject
{
  Q_OBJECT

public:
  SimulatedCanClient(quint32 requestId, quint32 responseId, QObject* parent = nullptr);
  ~SimulatedCanClient() override;

  // Connects to virtualcan:<device>, asynchronously: wait for isConnected()
  bool open(const QString& device, QString* error = nullptr);
  bool isConnected() const;

  // fault injection
  void setEnabled(bool on) { enabled_ = on; }                          // target offline: no response (timeout)
  void corruptNextResponseByte(int index) { corruptIndex_ = index; }  // flip bit 0 of a response byte
  // a frame of other traffic on the bus
  bool sendFrame(quint32 id, const QByteArray& payload, bool extended = false);

  int requests() const { return requests_; }                          // executed requests
  int framesReceived() const { return frames_; }                      // frames with the request id
  const QList<QByteArray>& lastRequestFrames() const { return lastRequest_; }   // payloads of the last request

private:
  void onFramesReceived();
  void respond();

  quint32                        requestId_;
  quint32                        responseId_;
  QCanBusDevice*                 device_ = nullptr;
  std::unique_ptr<swdm::client>  client_;
  bool                           enabled_      = true;
  int                            corruptIndex_ = -1;
  int                            requests_     = 0;
  int                            frames_       = 0;
  bool                           newRequest_   = true;
  QList<QByteArray>              current_;       // payloads of the request being received
  QList<QByteArray>              lastRequest_;
};

} // namespace test

#endif // SDM_TEST_SIMULATEDCANCLIENT_H
