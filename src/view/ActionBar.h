// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Toolbar of the action buttons: each button writes a fixed value to its target.
// The face has the configured color, icon and label are white or black, whichever contrasts better.

#ifndef SDM_VIEW_ACTIONBAR_H
#define SDM_VIEW_ACTIONBAR_H

#include "core/ActionButton.h"

#include <QList>
#include <QToolBar>

#include <vector>

class QAction;
class QToolButton;

namespace view {

class ActionBar : public QToolBar
{
  Q_OBJECT

public:
  explicit ActionBar(QWidget* parent = nullptr);

  // Rebuilds the buttons; the bar is hidden while there are none
  void setButtons(const std::vector<core::ActionButton>& buttons);

  // Enables the buttons that can write and sets their tooltips.
  // blockedReason: why nothing can be written ("not connected" ...), empty = writes allowed
  void refresh(const core::SymbolDb* db, const QString& blockedReason);

  // Look of a button (also used by the preview in the dialog)
  static void applyStyle(QToolButton* button, const core::ActionButton& action);
  // Black or white, whichever contrasts better with the color
  static QColor textColorFor(const QColor& face);
  // The face color of an action (the default color if it is invalid)
  static QColor faceColor(const core::ActionButton& action);
  // "Writes 1 to g_cmd.reset (0x00012345, uint8_t)" or the reason why the button cannot write
  static QString describe(const core::ActionButton& action, const core::ActionTarget& target, int addressSize);

signals:
  void triggered(int index);
  void editRequested(int index);
  void removeRequested(int index);
  void addRequested();

protected:
  void contextMenuEvent(QContextMenuEvent* event) override;

private:
  std::vector<core::ActionButton> buttons_;
  QList<QAction*>                 actions_;
};

} // namespace view

#endif // SDM_VIEW_ACTIONBAR_H
