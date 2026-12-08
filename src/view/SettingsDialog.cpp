// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SettingsDialog.h"

#include "MonitorController.h"
#include "core/ReadPlanner.h"
#include "io/CanTransport.h"
#include "io/SerialTransport.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QVBoxLayout>

namespace view {

namespace {
  // text of a CAN bitrate
  QString bitrateText(int bitrate)
  {
    if (bitrate <= 0) {
      return QObject::tr("Interface default");
    }
    if (bitrate % 1000 == 0) {
      return QObject::tr("%1 kbit/s").arg(bitrate / 1000);
    }
    return QObject::tr("%1 bit/s").arg(bitrate);
  }

  QSpinBox* marginBox(QWidget* parent, const QString& tooltip)
  {
    auto* box = new QSpinBox(parent);
    box->setRange(0, 10000);
    box->setSuffix(QObject::tr(" ms"));
    box->setToolTip(tooltip);
    return box;
  }

  QLineEdit* idEdit(QWidget* parent)
  {
    auto* edit = new QLineEdit(parent);
    edit->setPlaceholderText(QObject::tr("hex, e.g. 0x601"));
    edit->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("(0[xX])?[0-9a-fA-F]{0,8}")), edit));
    return edit;
  }
}


SettingsDialog::SettingsDialog(const core::ConnectionSettings& connection, const core::ProtocolSettings& protocol,
                               QWidget* parent)
  : QDialog(parent)
  , initial_(connection)
{
  setWindowTitle(tr("Settings"));

  // --- port: serial ports and CAN interfaces ---
  port_ = new QComboBox(this);
  port_->setEditable(true);
  port_->setMinimumContentsLength(16);
  port_->setToolTip(tr("Serial port (COM5, ttyUSB0 ...) or CAN interface as plugin:interface (peakcan:usb0, socketcan:can0 ...)"));
  auto* refresh = new QPushButton(tr("Refresh"), this);
  connect(refresh, &QPushButton::clicked, this, &SettingsDialog::refreshPorts);
  auto* portRow = new QHBoxLayout;
  portRow->addWidget(port_, 1);
  portRow->addWidget(refresh);
  auto* portForm = new QFormLayout;
  portForm->addRow(tr("Port:"), portRow);

  // --- serial line ---
  baud_ = new QComboBox(this);
  baud_->setEditable(true);
  for (int b : { 250, 500, 1000, 2000, 2400, 4800, 9600, 19200, 38400, 57600, 115200 }) {
    baud_->addItem(QString::number(b));
  }
  baud_->setValidator(new QIntValidator(1, 10000000, baud_));
  baud_->setToolTip(tr("SWDM: 1 ms service tick with 4x oversampling = 250 Bd"));

  oneWire_ = new QRadioButton(tr("1-wire (TX and RX tied, echo is checked)"), this);
  twoWire_ = new QRadioButton(tr("2-wire (separate TX and RX)"), this);
  auto* wireGroup = new QButtonGroup(this);
  wireGroup->addButton(oneWire_);
  wireGroup->addButton(twoWire_);
  auto* wireBox = new QVBoxLayout;
  wireBox->addWidget(oneWire_);
  wireBox->addWidget(twoWire_);

  margin_ = marginBox(this, tr("Added to the transaction time (request + response at the baud rate + 100 ms response time "
                               "of the client): latency of the serial adapter"));

  serialGroup_ = new QGroupBox(tr("Serial line"), this);
  auto* serialForm = new QFormLayout(serialGroup_);
  serialForm->addRow(tr("Baud rate:"), baud_);
  serialForm->addRow(tr("Wiring:"), wireBox);
  serialForm->addRow(tr("Timeout margin:"), margin_);

  // --- CAN ---
  bitrate_ = new QComboBox(this);
  for (int b : { 0, 10000, 20000, 33333, 50000, 83333, 100000, 125000, 250000, 500000, 800000, 1000000 }) {
    bitrate_->addItem(bitrateText(b), b);
  }
  bitrate_->setToolTip(tr("Interface default: the bitrate is not set by SDM (e.g. SocketCAN configured with ip link)"));
  requestId_  = idEdit(this);
  requestId_->setToolTip(tr("CAN id of the request frames (SDM → target)"));
  responseId_ = idEdit(this);
  responseId_->setToolTip(tr("CAN id of the response frames (target → SDM)"));
  extendedIds_ = new QCheckBox(tr("29-bit IDs (extended frame format)"), this);
  canMargin_ = marginBox(this, tr("Added to the transaction time (CAN frames + 100 ms response time of the client): "
                                  "latency of the CAN adapter"));

  canGroup_ = new QGroupBox(tr("CAN"), this);
  auto* canForm = new QFormLayout(canGroup_);
  canForm->addRow(tr("Bitrate:"), bitrate_);
  canForm->addRow(tr("Request ID:"), requestId_);
  canForm->addRow(tr("Response ID:"), responseId_);
  canForm->addRow(QString(), extendedIds_);
  canForm->addRow(tr("Timeout margin:"), canMargin_);
  canForm->addRow(QString(), new QLabel(tr("8 byte frames, padded with 0x00"), this));

  // --- protocol ---
  addressWidth_ = new QComboBox(this);
  addressWidth_->addItem(tr("Auto (shortest)"), static_cast<int>(core::AddressWidthMode::Auto));
  addressWidth_->addItem(tr("16 bit"), static_cast<int>(core::AddressWidthMode::A16));
  addressWidth_->addItem(tr("24 bit"), static_cast<int>(core::AddressWidthMode::A24));
  addressWidth_->addItem(tr("32 bit"), static_cast<int>(core::AddressWidthMode::A32));
  addressWidth_->addItem(tr("64 bit"), static_cast<int>(core::AddressWidthMode::A64));

  merge_ = new QCheckBox(tr("Merge neighbouring variables into block reads (up to 16 bytes)"), this);

  auto* protoGroup = new QGroupBox(tr("SWDM protocol"), this);
  auto* protoForm = new QFormLayout(protoGroup);
  protoForm->addRow(tr("Address width:"), addressWidth_);
  protoForm->addRow(QString(), merge_);

  info_ = new QLabel(this);
  info_->setWordWrap(true);
  info_->setStyleSheet(QStringLiteral("color: palette(mid);"));

  buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);

  auto* layout = new QVBoxLayout(this);
  layout->addLayout(portForm);
  layout->addWidget(serialGroup_);
  layout->addWidget(canGroup_);
  layout->addWidget(protoGroup);
  layout->addWidget(info_);
  layout->addWidget(buttons_);

  // values
  refreshPorts();
  port_->setCurrentText(connection.portName());
  const core::SerialSettings& serial = connection.serial;
  baud_->setCurrentText(QString::number(serial.baud));
  (serial.oneWire() ? oneWire_ : twoWire_)->setChecked(true);
  margin_->setValue(serial.timeoutMarginMs);
  const core::CanSettings& can = connection.can;
  if (bitrate_->findData(can.bitrate) < 0) {
    bitrate_->addItem(bitrateText(can.bitrate), can.bitrate);
  }
  bitrate_->setCurrentIndex(bitrate_->findData(can.bitrate));
  requestId_->setText(core::CanSettings::idText(can.requestId));
  responseId_->setText(core::CanSettings::idText(can.responseId));
  extendedIds_->setChecked(can.extendedIds);
  canMargin_->setValue(can.timeoutMarginMs);
  addressWidth_->setCurrentIndex(std::max(0, addressWidth_->findData(static_cast<int>(protocol.addressWidth))));
  merge_->setChecked(protocol.mergeAdjacent);

  connect(port_, &QComboBox::currentTextChanged, this, &SettingsDialog::updateState);
  connect(baud_, &QComboBox::currentTextChanged, this, &SettingsDialog::updateState);
  connect(bitrate_, &QComboBox::currentIndexChanged, this, &SettingsDialog::updateState);
  connect(requestId_, &QLineEdit::textChanged, this, &SettingsDialog::updateState);
  connect(responseId_, &QLineEdit::textChanged, this, &SettingsDialog::updateState);
  connect(extendedIds_, &QCheckBox::toggled, this, &SettingsDialog::updateState);
  updateState();
}


void SettingsDialog::refreshPorts()
{
  const QString current = port_->currentText();
  port_->clear();
  port_->addItems(io::SerialTransport::availablePorts());
  const QStringList can = io::CanTransport::availablePorts();
  if (!can.isEmpty()) {
    port_->insertSeparator(port_->count());
    port_->addItems(can);
  }
  port_->setCurrentText(current);
}


void SettingsDialog::updateState()
{
  const core::ConnectionSettings c = connectionSettings();
  serialGroup_->setEnabled(!c.isCan());
  canGroup_->setEnabled(c.isCan());

  bool ok = true;
  QString text;
  if (c.isCan()) {
    if (!c.can.idsValid()) {
      ok   = false;
      text = tr("Enter the request and response ID: different, up to %1 for %2-bit IDs.")
               .arg(core::CanSettings::idText(c.can.extendedIds ? core::CanSettings::maxExtendedId
                                                                : core::CanSettings::maxStandardId))
               .arg(c.can.extendedIds ? 29 : 11);
    }
    else {
      // 32 bit address, 4 byte read: request 7 + response 6 bytes, one frame each
      const auto ms = core::ReadPlanner::canWireTimeMs(7U, 6U, c.can.bitrate, c.can.extendedIds);
      text = tr("One 4-byte read with a 32-bit address takes 2 CAN frames, up to %1 ms on the bus, "
                "plus the response time of the target.").arg(ms);
    }
  }
  else {
    const int baud = c.serial.baud;
    if (baud > 0) {
      // 32 bit address, 4 byte read: request 7 + response 6 bytes, 10 bit each
      const double ms = 13.0 * 10.0 * 1000.0 / baud;
      text = tr("At %1 Bd one 4-byte read with a 32-bit address takes about %2 ms.").arg(baud).arg(ms, 0, 'f', 0);
    }
  }
  info_->setText(text);
  buttons_->button(QDialogButtonBox::Ok)->setEnabled(ok);
}


core::ConnectionSettings SettingsDialog::connectionSettings() const
{
  core::ConnectionSettings c = MonitorController::withPort(initial_, port_->currentText());
  c.serial.baud            = std::max(1, baud_->currentText().toInt());
  c.serial.wires           = oneWire_->isChecked() ? 1 : 2;
  c.serial.timeoutMarginMs = margin_->value();
  c.can.bitrate            = bitrate_->currentData().toInt();
  c.can.requestId          = core::CanSettings::idFromText(requestId_->text());
  c.can.responseId         = core::CanSettings::idFromText(responseId_->text());
  c.can.extendedIds        = extendedIds_->isChecked();
  c.can.timeoutMarginMs    = canMargin_->value();
  return c;
}


core::ProtocolSettings SettingsDialog::protocolSettings() const
{
  core::ProtocolSettings p;
  p.addressWidth  = static_cast<core::AddressWidthMode>(addressWidth_->currentData().toInt());
  p.mergeAdjacent = merge_->isChecked();
  return p;
}

} // namespace view
