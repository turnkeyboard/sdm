// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Settings of the session: port (serial or CAN), baud rate, 1/2-wire, CAN bitrate and ids, timeouts and protocol options.

#ifndef SDM_VIEW_SETTINGSDIALOG_H
#define SDM_VIEW_SETTINGSDIALOG_H

#include "core/Settings.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QGroupBox;
class QLineEdit;
class QRadioButton;
class QSpinBox;
class QLabel;

namespace view {

class SettingsDialog : public QDialog
{
  Q_OBJECT

public:
  SettingsDialog(const core::ConnectionSettings& connection, const core::ProtocolSettings& protocol,
                 QWidget* parent = nullptr);

  core::ConnectionSettings connectionSettings() const;
  core::ProtocolSettings protocolSettings() const;

private:
  void refreshPorts();
  void updateState();   // enabled group, info text, OK button

  core::ConnectionSettings initial_;   // keeps what the dialog does not show

  QComboBox*        port_;
  QGroupBox*        serialGroup_;
  QComboBox*        baud_;
  QRadioButton*     oneWire_;
  QRadioButton*     twoWire_;
  QSpinBox*         margin_;
  QGroupBox*        canGroup_;
  QComboBox*        bitrate_;
  QLineEdit*        requestId_;
  QLineEdit*        responseId_;
  QCheckBox*        extendedIds_;
  QSpinBox*         canMargin_;
  QComboBox*        addressWidth_;
  QCheckBox*        merge_;
  QLabel*           info_;
  QDialogButtonBox* buttons_;
};

} // namespace view

#endif // SDM_VIEW_SETTINGSDIALOG_H
