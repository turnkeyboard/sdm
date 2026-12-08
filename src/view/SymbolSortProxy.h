// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Sorting (by name or by address) and filtering (substring) of the top level symbols.
// Members and elements keep their declaration order.

#ifndef SDM_VIEW_SYMBOLSORTPROXY_H
#define SDM_VIEW_SYMBOLSORTPROXY_H

#include <QSortFilterProxyModel>

namespace view {

class SymbolSortProxy : public QSortFilterProxyModel
{
  Q_OBJECT

public:
  enum class SortMode { Name, Address };

  explicit SymbolSortProxy(QObject* parent = nullptr);

  void setSortMode(SortMode mode);

  void setFilterText(const QString& text);

protected:
  bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
  bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
  SortMode mode_ = SortMode::Name;
  QString  filter_;
};

} // namespace view

#endif // SDM_VIEW_SYMBOLSORTPROXY_H
