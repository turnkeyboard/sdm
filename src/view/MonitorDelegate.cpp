// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "MonitorDelegate.h"

#include "MonitorModel.h"
#include "core/ValueCodec.h"

#include <QComboBox>
#include <QLineEdit>

namespace view {

namespace {
  // set on a value editor once it holds the value it was opened with
  constexpr const char* valueLoadedProperty = "sdmValueLoaded";
}


QWidget* MonitorDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
  if (index.column() == MonitorModel::ColFormat) {
    auto* combo = new QComboBox(parent);
    combo->addItems(core::displayFormatNames());
    // commit as soon as a format is picked
    connect(combo, &QComboBox::activated, this, [this, combo]() {
      emit const_cast<MonitorDelegate*>(this)->commitData(combo);
      emit const_cast<MonitorDelegate*>(this)->closeEditor(combo);
    });
    return combo;
  }
  if (index.column() == MonitorModel::ColValue) {
    auto* edit = new QLineEdit(parent);
    edit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return edit;
  }
  return QStyledItemDelegate::createEditor(parent, option, index);
}


void MonitorDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
  if (auto* combo = qobject_cast<QComboBox*>(editor)) {
    combo->setCurrentText(index.data(Qt::EditRole).toString());
    return;
  }
  if (auto* edit = qobject_cast<QLineEdit*>(editor)) {
    // The view calls this again for every refresh of the row. While polling, a changing value would overwrite the
    // text being typed: the editor takes the value only once, when it opens.
    if (edit->property(valueLoadedProperty).toBool()) {
      return;
    }
    edit->setProperty(valueLoadedProperty, true);
    edit->setText(index.data(Qt::EditRole).toString());
    edit->selectAll();
    return;
  }
  QStyledItemDelegate::setEditorData(editor, index);
}


void MonitorDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
  if (auto* combo = qobject_cast<QComboBox*>(editor)) {
    model->setData(index, combo->currentText(), Qt::EditRole);
    return;
  }
  if (auto* edit = qobject_cast<QLineEdit*>(editor)) {
    // only write when the text was changed
    if (edit->isModified()) {
      model->setData(index, edit->text(), Qt::EditRole);
    }
    return;
  }
  QStyledItemDelegate::setModelData(editor, model, index);
}

} // namespace view
