// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Table model of the monitor list: Name, Address, Type, Size, Format, Value, Status.
// The Value column is editable (write to the target), rows can be reordered by drag and drop
// and symbols can be dropped from the symbol tree.

#ifndef SDM_VIEW_MONITORMODEL_H
#define SDM_VIEW_MONITORMODEL_H

#include "core/MonitorList.h"

#include <QAbstractTableModel>
#include <QTimer>

#include <vector>

namespace view {

class MonitorModel : public QAbstractTableModel
{
  Q_OBJECT

public:
  enum Column { ColName, ColAddress, ColType, ColSize, ColFormat, ColValue, ColStatus, ColumnCount };
  static constexpr const char* rowsMimeType = "application/x-sdm-monitor-rows";
  static constexpr qint64 highlightMs = 700;

  explicit MonitorModel(core::MonitorList& list, int addressSize = 4, QObject* parent = nullptr);

  core::MonitorList& list() { return list_; }
  const core::MonitorList& list() const { return list_; }

  // Value editing allowed (connected and not read-only)
  void setWriteEnabled(bool enabled);

  // Symbol database used to resolve rows (nullptr: no ELF). Re-resolves all rows.
  void setDatabase(const core::SymbolDb* db);
  const core::SymbolDb* database() const { return db_; }

  // List was replaced: re-resolves all rows
  void resetAll();
  // Value/status of rows changed
  void rowsUpdated(const std::vector<int>& rows);

  // Adds rows for the paths (no duplicates), inserted before row (-1 = append). Returns added count.
  int addPaths(const QStringList& paths, int row = -1);
  void removeRowsList(std::vector<int> rows);
  void setFormat(int row, core::DisplayFormat format);

  // Rows matching a symbol path or below it (members / elements)
  std::vector<int> rowsForPath(const QString& path) const;

  int rowCount(const QModelIndex& parent = {}) const override;
  int columnCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
  Qt::ItemFlags flags(const QModelIndex& index) const override;
  bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;

  Qt::DropActions supportedDropActions() const override;
  Qt::DropActions supportedDragActions() const override;
  QStringList mimeTypes() const override;
  QMimeData* mimeData(const QModelIndexList& indexes) const override;
  bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                       const QModelIndex& parent) const override;
  bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                    const QModelIndex& parent) override;

signals:
  // The user entered a new value for a row
  void writeRequested(int row, const QString& text);
  // Rows were added, removed, moved or re-resolved: the read plan must be rebuilt
  void structureChanged();
  // Row contents changed by the user (format, order ...): the document is modified
  void modified();
  // Symbols were dropped from the tree onto the list (row: insert position)
  void addRequested(const QStringList& paths, int row);

private:
  void refreshHighlights();

  core::MonitorList& list_;
  const core::SymbolDb* db_ = nullptr;
  int    addressSize_  = 4;
  bool   writeEnabled_ = false;
  QTimer highlightTimer_;
  std::vector<int> highlighted_;
};

} // namespace view

#endif // SDM_VIEW_MONITORMODEL_H
