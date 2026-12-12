// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Editors of the monitor list: format combo box and value line edit.
// The value editor keeps what is typed while polling refreshes the row.

#ifndef SDM_VIEW_MONITORDELEGATE_H
#define SDM_VIEW_MONITORDELEGATE_H

#include <QStyledItemDelegate>

namespace view {

class MonitorDelegate : public QStyledItemDelegate
{
  Q_OBJECT

public:
  using QStyledItemDelegate::QStyledItemDelegate;

  QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
  void setEditorData(QWidget* editor, const QModelIndex& index) const override;
  void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
};

} // namespace view

#endif // SDM_VIEW_MONITORDELEGATE_H
