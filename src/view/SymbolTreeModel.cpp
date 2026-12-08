// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "SymbolTreeModel.h"

#include "TypeColors.h"

#include <QBrush>
#include <QGuiApplication>
#include <QPalette>
#include <QFont>
#include <QMimeData>
#include <QSet>

namespace view {

SymbolTreeModel::SymbolTreeModel(QObject* parent)
  : QAbstractItemModel(parent)
  , root_(std::make_unique<Node>())
{
}


SymbolTreeModel::~SymbolTreeModel() = default;


void SymbolTreeModel::setDatabase(const core::SymbolDb* db)
{
  beginResetModel();
  db_ = db;
  root_ = std::make_unique<Node>();
  root_->fetched = true;
  if (db_) {
    root_->children.reserve(db_->variables.size());
    for (std::size_t i = 0; i < db_->variables.size(); ++i) {
      auto n = std::make_unique<Node>();
      n->parent   = root_.get();
      n->row      = static_cast<int>(i);
      n->variable = static_cast<int>(i);
      n->loc      = db_->variableLocation(static_cast<int>(i));
      n->label    = db_->variables[i].name;
      root_->children.push_back(std::move(n));
    }
  }
  endResetModel();
}


SymbolTreeModel::Node* SymbolTreeModel::node(const QModelIndex& index) const
{
  return index.isValid() ? static_cast<Node*>(index.internalPointer()) : root_.get();
}


bool SymbolTreeModel::nodeHasChildren(const Node* n) const
{
  if (n == root_.get()) {
    return !n->children.empty();
  }
  if (n->isChunk) {
    return true;
  }
  if (!db_ || n->loc.bitSize) {
    return false;
  }
  if (n->variable >= 0 && db_->variables[static_cast<std::size_t>(n->variable)].symtabOnly) {
    return false;   // raw bytes of a symbol without debug info
  }
  return db_->hasChildren(n->loc.type);
}


void SymbolTreeModel::populate(Node* n) const
{
  if (n->fetched || !db_) {
    return;
  }
  n->fetched = true;

  if (n->isChunk) {
    auto children = db_->children(n->loc, n->chunkFirst, n->chunkCount);
    for (auto& c : children) {
      auto child = std::make_unique<Node>();
      child->parent = n;
      child->row    = static_cast<int>(n->children.size());
      child->label  = c.label;
      child->loc    = c.loc;
      n->children.push_back(std::move(child));
    }
    return;
  }

  const core::Type& t = db_->type(db_->strip(n->loc.type));
  if (t.kind == core::TypeKind::Array && t.count > chunkSize) {
    for (std::uint64_t first = 0; first < t.count; first += chunkSize) {
      auto child = std::make_unique<Node>();
      child->parent     = n;
      child->row        = static_cast<int>(n->children.size());
      child->isChunk    = true;
      child->chunkFirst = first;
      child->chunkCount = std::min(chunkSize, t.count - first);
      child->label      = QStringLiteral("[%1..%2]").arg(first).arg(first + child->chunkCount - 1);
      child->loc        = n->loc;   // the array itself, the elements are taken from the chunk range
      n->children.push_back(std::move(child));
    }
    return;
  }

  auto children = db_->children(n->loc);
  for (auto& c : children) {
    auto child = std::make_unique<Node>();
    child->parent = n;
    child->row    = static_cast<int>(n->children.size());
    child->label  = c.label;
    child->loc    = c.loc;
    n->children.push_back(std::move(child));
  }
}


QModelIndex SymbolTreeModel::index(int row, int column, const QModelIndex& parent) const
{
  Node* p = node(parent);
  if (!p || row < 0 || column < 0 || column >= ColumnCount || row >= static_cast<int>(p->children.size())) {
    return {};
  }
  return createIndex(row, column, p->children[static_cast<std::size_t>(row)].get());
}


QModelIndex SymbolTreeModel::parent(const QModelIndex& child) const
{
  if (!child.isValid()) {
    return {};
  }
  Node* n = node(child);
  Node* p = n->parent;
  if (!p || p == root_.get()) {
    return {};
  }
  return createIndex(p->row, 0, p);
}


int SymbolTreeModel::rowCount(const QModelIndex& parent) const
{
  if (parent.column() > 0) {
    return 0;
  }
  return static_cast<int>(node(parent)->children.size());
}


int SymbolTreeModel::columnCount(const QModelIndex&) const
{
  return ColumnCount;
}


bool SymbolTreeModel::hasChildren(const QModelIndex& parent) const
{
  if (parent.column() > 0) {
    return false;
  }
  return nodeHasChildren(node(parent));
}


bool SymbolTreeModel::canFetchMore(const QModelIndex& parent) const
{
  const Node* n = node(parent);
  return n != root_.get() && !n->fetched && nodeHasChildren(n);
}


void SymbolTreeModel::fetchMore(const QModelIndex& parent)
{
  Node* n = node(parent);
  if (n->fetched) {
    return;
  }
  // count first, then insert
  Node probe;
  probe.loc        = n->loc;
  probe.isChunk    = n->isChunk;
  probe.chunkFirst = n->chunkFirst;
  probe.chunkCount = n->chunkCount;
  probe.variable   = n->variable;
  populate(&probe);
  if (probe.children.empty()) {
    n->fetched = true;
    return;
  }
  beginInsertRows(parent, 0, static_cast<int>(probe.children.size()) - 1);
  n->children = std::move(probe.children);
  for (auto& c : n->children) {
    c->parent = n;
  }
  n->fetched = true;
  endInsertRows();
}


QString SymbolTreeModel::addressText(std::uint64_t address) const
{
  const int digits = db_ ? std::max(4, db_->addressSize * 2) : 8;
  return QStringLiteral("0x") + QString::number(address, 16).toUpper().rightJustified(digits, QChar('0'));
}


QVariant SymbolTreeModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || !db_) {
    return {};
  }
  const Node* n = node(index);

  if (role == PathRole) {
    return n->loc.path;
  }
  if (role == TopLevelRole) {
    return n->variable >= 0;
  }

  std::uint64_t address = n->loc.address;
  std::uint64_t size    = n->loc.size;
  if (n->isChunk) {
    const std::uint64_t esize = db_->sizeOf(db_->type(db_->strip(n->loc.type)).target);
    address = n->loc.address + n->chunkFirst * esize;
    size    = n->chunkCount * esize;
  }

  if (role == AddressRole) {
    return QVariant::fromValue<qulonglong>(address);
  }

  if (role == Qt::DisplayRole) {
    switch (index.column()) {
      case ColName :
        return n->label;
      case ColAddress : {
        QString a = addressText(address);
        if (n->loc.bitSize) {
          a += QStringLiteral(".%1").arg(n->loc.bitOffset);
        }
        return a;
      }
      case ColType :
        if (n->isChunk) {
          return {};
        }
        if (n->loc.bitSize) {
          return db_->typeName(n->loc.type) + QStringLiteral(" : %1").arg(n->loc.bitSize);
        }
        return db_->typeName(n->loc.type);
      case ColSize :
        if (n->loc.bitSize) {
          return QStringLiteral("%1 bit").arg(n->loc.bitSize);
        }
        return QString::number(size);
      default :
        break;
    }
  }
  if (role == Qt::ToolTipRole) {
    QString tip;
    if (n->variable >= 0) {
      const core::Variable& v = db_->variables[static_cast<std::size_t>(n->variable)];
      tip = v.name;
      if (!v.file.isEmpty()) {
        tip += QStringLiteral("\n") + v.file;
      }
      if (v.symtabOnly) {
        tip += QStringLiteral("\n(symbol table only, no debug information)");
      }
    }
    if (size == 0 && !n->loc.bitSize) {
      tip += (tip.isEmpty() ? QString() : QStringLiteral("\n")) +
             tr("Size 0: information only, cannot be added to the monitor list");
    }
    return tip.isEmpty() ? QVariant() : QVariant(tip);
  }
  if (role == Qt::TextAlignmentRole && (index.column() == ColAddress || index.column() == ColSize)) {
    return QVariant(Qt::AlignRight | Qt::AlignVCenter);
  }
  if (role == Qt::FontRole && index.column() == ColAddress) {
    QFont f(QStringLiteral("monospace"));
    f.setStyleHint(QFont::Monospace);
    return f;
  }
  if (role == Qt::ForegroundRole && size == 0 && !n->loc.bitSize) {
    // size 0 (declarations, empty structs, flexible arrays): information only, cannot be monitored
    return QGuiApplication::palette().brush(QPalette::Disabled, QPalette::Text);
  }
  if (index.column() != ColAddress && (role == Qt::ForegroundRole || role == Qt::FontRole)) {
    const TypeCategory cat = n->isChunk ? TypeCategory::Array : typeCategory(*db_, n->loc);
    if (role == Qt::ForegroundRole) {
      const QColor c = typeColor(cat);
      return c.isValid() ? QVariant(QBrush(c)) : QVariant();
    }
    if (index.column() == ColName && typeBold(cat)) {
      QFont f;
      f.setBold(true);
      return f;
    }
  }
  return {};
}


QVariant SymbolTreeModel::headerData(int section, Qt::Orientation orientation, int role) const
{
  if (orientation == Qt::Horizontal && role == Qt::ToolTipRole && section == ColType) {
    return typeColorLegend();
  }
  if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
    return {};
  }
  switch (section) {
    case ColName    : return tr("Name");
    case ColAddress : return tr("Address");
    case ColType    : return tr("Type");
    case ColSize    : return tr("Size");
    default         : return {};
  }
}


Qt::ItemFlags SymbolTreeModel::flags(const QModelIndex& index) const
{
  if (!index.isValid()) {
    return Qt::NoItemFlags;
  }
  const Node* n = node(index);
  const bool empty = !n->isChunk && n->loc.size == 0 && !n->loc.bitSize;
  return Qt::ItemIsEnabled | Qt::ItemIsSelectable | (empty ? Qt::NoItemFlags : Qt::ItemIsDragEnabled);
}


QStringList SymbolTreeModel::leafPaths(const QModelIndex& index, std::size_t maxCount) const
{
  QStringList out;
  if (!db_ || !index.isValid()) {
    return out;
  }
  const Node* n = node(index);
  if (n->variable >= 0 && db_->variables[static_cast<std::size_t>(n->variable)].symtabOnly) {
    out << n->loc.path;
    return out;
  }
  std::vector<core::Location> leaves;
  if (n->isChunk) {
    for (const auto& c : db_->children(n->loc, n->chunkFirst, n->chunkCount)) {
      for (const auto& l : db_->leaves(c.loc, maxCount - std::min(maxCount, leaves.size()))) {
        leaves.push_back(l);
      }
      if (leaves.size() >= maxCount) {
        break;
      }
    }
  }
  else {
    leaves = db_->leaves(n->loc, maxCount);
  }
  for (const auto& l : leaves) {
    if (l.size > 0) {   // size 0 leaves (e.g. flexible array members) cannot be read
      out << l.path;
    }
  }
  return out;
}


QStringList SymbolTreeModel::mimeTypes() const
{
  return { QString::fromLatin1(mimeType) };
}


QMimeData* SymbolTreeModel::mimeData(const QModelIndexList& indexes) const
{
  QStringList paths;
  QSet<QString> seen;
  QSet<const void*> nodes;
  for (const QModelIndex& idx : indexes) {
    if (!idx.isValid() || nodes.contains(idx.internalPointer())) {
      continue;
    }
    nodes.insert(idx.internalPointer());
    for (const QString& p : leafPaths(idx.sibling(idx.row(), 0), 10000)) {
      if (!seen.contains(p)) {
        seen.insert(p);
        paths << p;
      }
    }
  }
  auto* mime = new QMimeData;
  mime->setData(QString::fromLatin1(mimeType), paths.join(QChar('\n')).toUtf8());
  mime->setText(paths.join(QChar('\n')));
  return mime;
}

} // namespace view
