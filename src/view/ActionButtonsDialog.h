// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Configures the action buttons of the monitor list: label, target (symbol path or address with a type),
// value, icon and color, with a live check against the loaded ELF and a preview of the button.

#ifndef SDM_VIEW_ACTIONBUTTONSDIALOG_H
#define SDM_VIEW_ACTIONBUTTONSDIALOG_H

#include "core/ActionButton.h"

#include <QDialog>

#include <vector>

class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QToolButton;

namespace view {

class ActionButtonsDialog : public QDialog
{
  Q_OBJECT

public:
  // current: the button selected at the start (-1 = the first one)
  ActionButtonsDialog(std::vector<core::ActionButton> buttons, const core::SymbolDb* db, int current,
                      QWidget* parent = nullptr);

  const std::vector<core::ActionButton>& buttons() const { return buttons_; }

  // Icon of a button in lists: the glyph on the face color
  static QIcon swatchIcon(const core::ActionButton& action);

private:
  void select(int row);
  void loadForm();
  void storeForm();
  void updateCheck();
  void updateControls();
  void addButton();
  void duplicateButton();
  void removeButton();
  void moveButton(int delta);
  void setColor(const QColor& color);

  std::vector<core::ActionButton> buttons_;
  const core::SymbolDb* db_;
  int  current_ = -1;
  bool loading_ = false;

  QListWidget* list_      = nullptr;
  QPushButton* btnAdd_    = nullptr;
  QPushButton* btnDup_    = nullptr;
  QPushButton* btnRemove_ = nullptr;
  QPushButton* btnUp_     = nullptr;
  QPushButton* btnDown_   = nullptr;
  QWidget*     form_      = nullptr;
  QFormLayout* formLayout_ = nullptr;
  QLineEdit*   label_     = nullptr;
  QLineEdit*   target_    = nullptr;
  QComboBox*   type_      = nullptr;
  QLineEdit*   value_     = nullptr;
  QComboBox*   icon_      = nullptr;
  QToolButton* color_     = nullptr;
  QLabel*      check_     = nullptr;
  QToolButton* preview_   = nullptr;
};

} // namespace view

#endif // SDM_VIEW_ACTIONBUTTONSDIALOG_H
