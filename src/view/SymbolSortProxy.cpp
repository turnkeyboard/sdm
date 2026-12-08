// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SymbolSortProxy.h"

#include "SymbolTreeModel.h"

namespace view {

SymbolSortProxy::SymbolSortProxy(QObject* parent)
  : QSortFilterProxyModel(parent)
{
  setDynamicSortFilter(true);
  setSortCaseSensitivity(Qt::CaseInsensitive);
}


void SymbolSortProxy::setSortMode(SortMode mode)
{
  mode_ = mode;
  invalidate();
  sort(0, Qt::AscendingOrder);
}


void SymbolSortProxy::setFilterText(const QString& text)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
  beginFilterChange();
  filter_ = text.trimmed();
  endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
  filter_ = text.trimmed();
  invalidateRowsFilter();
#endif
}


bool SymbolSortProxy::lessThan(const QModelIndex& left, const QModelIndex& right) const
{
  if (left.parent().isValid()) {
    return left.row() < right.row();   // members / elements: declaration order
  }
  if (mode_ == SortMode::Address) {
    const auto a = left.data(SymbolTreeModel::AddressRole).toULongLong();
    const auto b = right.data(SymbolTreeModel::AddressRole).toULongLong();
    if (a != b) {
      return a < b;
    }
  }
  const QString l = sourceModel()->index(left.row(), 0, left.parent()).data().toString();
  const QString r = sourceModel()->index(right.row(), 0, right.parent()).data().toString();
  const int c = QString::compare(l, r, Qt::CaseInsensitive);
  return c != 0 ? c < 0 : l < r;
}


bool SymbolSortProxy::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
  if (sourceParent.isValid() || filter_.isEmpty()) {
    return true;
  }
  const QString name = sourceModel()->index(sourceRow, 0, sourceParent).data().toString();
  return name.contains(filter_, Qt::CaseInsensitive);
}

} // namespace view
