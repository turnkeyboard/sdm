// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Symbol tree: variables at the top level, struct/class/union members, base classes and array
// elements below (created lazily on expansion; large arrays are grouped in chunks of 100).

#ifndef SDM_VIEW_SYMBOLTREEMODEL_H
#define SDM_VIEW_SYMBOLTREEMODEL_H

#include "core/SymbolDb.h"

#include <QAbstractItemModel>
#include <QStringList>

#include <memory>
#include <vector>

namespace view {

class SymbolTreeModel : public QAbstractItemModel
{
  Q_OBJECT

public:
  enum Column { ColName, ColAddress, ColType, ColSize, ColumnCount };
  enum Role {
    PathRole = Qt::UserRole + 1,   // symbol path (QString)
    AddressRole,                   // address (qulonglong), for sorting
    TopLevelRole                   // true for variables
  };

  static constexpr std::uint64_t chunkSize = 100;
  static constexpr const char* mimeType = "application/x-sdm-symbol-paths";

  explicit SymbolTreeModel(QObject* parent = nullptr);
  ~SymbolTreeModel() override;

  void setDatabase(const core::SymbolDb* db);

  // Monitor rows to add for a node: the leaves below it (scalars, strings, bitfields)
  QStringList leafPaths(const QModelIndex& index, std::size_t maxCount) const;

  QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
  QModelIndex parent(const QModelIndex& child) const override;
  int rowCount(const QModelIndex& parent = {}) const override;
  int columnCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
  Qt::ItemFlags flags(const QModelIndex& index) const override;
  bool hasChildren(const QModelIndex& parent = {}) const override;
  bool canFetchMore(const QModelIndex& parent) const override;
  void fetchMore(const QModelIndex& parent) override;

  QStringList mimeTypes() const override;
  QMimeData* mimeData(const QModelIndexList& indexes) const override;

private:
  struct Node
  {
    Node*         parent = nullptr;
    int           row    = 0;
    QString       label;
    core::Location loc;
    int           variable  = -1;     // top level: variable index
    bool          isChunk   = false;  // group of array elements
    std::uint64_t chunkFirst = 0;
    std::uint64_t chunkCount = 0;
    bool          fetched   = false;
    std::vector<std::unique_ptr<Node>> children;
  };

  Node* node(const QModelIndex& index) const;
  bool nodeHasChildren(const Node* n) const;
  void populate(Node* n) const;
  QString addressText(std::uint64_t address) const;

  const core::SymbolDb* db_ = nullptr;
  std::unique_ptr<Node> root_;
};

} // namespace view

#endif // SDM_VIEW_SYMBOLTREEMODEL_H
