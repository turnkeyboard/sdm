// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "MonitorModel.h"

#include "SymbolTreeModel.h"
#include "TypeColors.h"

#include <QBrush>
#include <QColor>
#include <QDateTime>
#include <QFont>
#include <QGuiApplication>
#include <QMimeData>
#include <QPalette>
#include <QSet>

#include <algorithm>

namespace view {

MonitorModel::MonitorModel(core::MonitorList& list, int addressSize, QObject* parent)
  : QAbstractTableModel(parent)
  , list_(list)
  , addressSize_(addressSize)
{
  highlightTimer_.setInterval(100);
  connect(&highlightTimer_, &QTimer::timeout, this, &MonitorModel::refreshHighlights);
}


void MonitorModel::setWriteEnabled(bool enabled)
{
  if (writeEnabled_ == enabled) {
    return;
  }
  writeEnabled_ = enabled;
  if (!list_.rows.empty()) {
    emit dataChanged(index(0, ColValue), index(rowCount() - 1, ColValue));
  }
}


void MonitorModel::setDatabase(const core::SymbolDb* db)
{
  db_ = db;
  if (db_) {
    addressSize_ = db_->addressSize;
  }
  resetAll();
}


void MonitorModel::resetAll()
{
  beginResetModel();
  list_.resolveAll(db_);
  highlighted_.clear();
  endResetModel();
  emit structureChanged();
}


void MonitorModel::rowsUpdated(const std::vector<int>& rows)
{
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  for (int r : rows) {
    if (r < 0 || r >= rowCount()) {
      continue;
    }
    emit dataChanged(index(r, ColValue), index(r, ColStatus));
    if (now - list_.rows[static_cast<std::size_t>(r)].changedMs < highlightMs) {
      highlighted_.push_back(r);
    }
  }
  if (!highlighted_.empty() && !highlightTimer_.isActive()) {
    highlightTimer_.start();
  }
}


void MonitorModel::refreshHighlights()
{
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  std::vector<int> still;
  for (int r : highlighted_) {
    if (r < 0 || r >= rowCount()) {
      continue;
    }
    emit dataChanged(index(r, ColValue), index(r, ColValue), { Qt::BackgroundRole });
    if (now - list_.rows[static_cast<std::size_t>(r)].changedMs < highlightMs) {
      still.push_back(r);
    }
  }
  std::sort(still.begin(), still.end());
  still.erase(std::unique(still.begin(), still.end()), still.end());
  highlighted_ = std::move(still);
  if (highlighted_.empty()) {
    highlightTimer_.stop();
  }
}


int MonitorModel::addPaths(const QStringList& paths, int row)
{
  QStringList fresh;
  QSet<QString> seen;
  for (const QString& p : paths) {
    const QString t = p.trimmed();
    if (!t.isEmpty() && list_.indexOf(t) < 0 && !seen.contains(t)) {
      seen.insert(t);
      fresh << t;
    }
  }
  if (fresh.isEmpty()) {
    return 0;
  }
  if (row < 0 || row > rowCount()) {
    row = rowCount();
  }
  beginInsertRows({}, row, row + static_cast<int>(fresh.size()) - 1);
  std::vector<core::MonitorRow> newRows;
  for (const QString& p : fresh) {
    core::MonitorRow r;
    r.path = p;
    core::MonitorList::resolve(r, db_);
    newRows.push_back(std::move(r));
  }
  list_.rows.insert(list_.rows.begin() + row, std::make_move_iterator(newRows.begin()),
                    std::make_move_iterator(newRows.end()));
  endInsertRows();
  highlighted_.clear();
  emit structureChanged();
  emit modified();
  return static_cast<int>(fresh.size());
}


void MonitorModel::removeRowsList(std::vector<int> rows)
{
  std::sort(rows.begin(), rows.end());
  rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
  if (rows.empty()) {
    return;
  }
  for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
    const int r = *it;
    if (r < 0 || r >= rowCount()) {
      continue;
    }
    beginRemoveRows({}, r, r);
    list_.rows.erase(list_.rows.begin() + r);
    endRemoveRows();
  }
  highlighted_.clear();
  emit structureChanged();
  emit modified();
}


void MonitorModel::setFormat(int row, core::DisplayFormat format)
{
  if (row < 0 || row >= rowCount()) {
    return;
  }
  list_.rows[static_cast<std::size_t>(row)].format = format;
  emit dataChanged(index(row, ColFormat), index(row, ColValue));
  emit modified();
}


std::vector<int> MonitorModel::rowsForPath(const QString& path) const
{
  std::vector<int> out;
  if (path.isEmpty()) {
    return out;
  }
  for (std::size_t i = 0; i < list_.rows.size(); ++i) {
    const QString& p = list_.rows[i].path;
    if (p == path || (p.startsWith(path) && p.size() > path.size() &&
                      (p.at(path.size()) == '.' || p.at(path.size()) == '['))) {
      out.push_back(static_cast<int>(i));
    }
  }
  return out;
}


int MonitorModel::rowCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : static_cast<int>(list_.rows.size());
}


int MonitorModel::columnCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : ColumnCount;
}


QVariant MonitorModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() >= rowCount()) {
    return {};
  }
  const core::MonitorRow& row = list_.rows[static_cast<std::size_t>(index.row())];

  if (role == Qt::DisplayRole || role == Qt::EditRole) {
    switch (index.column()) {
      case ColName :
        return row.path;
      case ColAddress : {
        if (!row.loc.ok) {
          return {};
        }
        QString a = QStringLiteral("0x") +
                    QString::number(row.loc.address, 16).toUpper().rightJustified(std::max(4, addressSize_ * 2), QChar('0'));
        if (row.loc.bitSize) {
          a += QStringLiteral(".%1").arg(row.loc.bitOffset);
        }
        return a;
      }
      case ColType :
        return row.typeName;
      case ColSize :
        if (!row.loc.ok) {
          return {};
        }
        return row.loc.bitSize ? QStringLiteral("%1 bit").arg(row.loc.bitSize) : QString::number(row.loc.size);
      case ColFormat :
        return core::displayFormatName(row.format);
      case ColValue :
        return row.valueText();
      case ColStatus :
        return core::rowStatusText(row.status);
      default :
        return {};
    }
  }

  if (role == Qt::ToolTipRole) {
    if (!row.loc.ok) {
      return row.loc.error;
    }
    if (index.column() == ColValue && !row.spec.writable()) {
      return tr("read only (bitfield or unsupported type)");
    }
    return {};
  }

  if (role == Qt::TextAlignmentRole) {
    switch (index.column()) {
      case ColAddress :
      case ColSize :
      case ColValue :
        return QVariant(Qt::AlignRight | Qt::AlignVCenter);
      default :
        return {};
    }
  }

  if (role == Qt::FontRole && (index.column() == ColAddress || index.column() == ColValue)) {
    QFont f(QStringLiteral("monospace"));
    f.setStyleHint(QFont::Monospace);
    return f;
  }
  if (role == Qt::FontRole && index.column() == ColName && db_ && typeBold(typeCategory(*db_, row.loc))) {
    QFont f;
    f.setBold(true);
    return f;
  }

  if (role == Qt::ForegroundRole) {
    if (!row.loc.ok) {
      return QBrush(QColor(0xC0, 0x30, 0x30));
    }
    if (row.loc.size == 0) {
      return QGuiApplication::palette().brush(QPalette::Disabled, QPalette::Text);   // not readable
    }
    if (index.column() == ColStatus && row.status != core::RowStatus::Ok && row.status != core::RowStatus::NotRead) {
      return QBrush(QColor(0xC0, 0x30, 0x30));
    }
    if (index.column() == ColValue && row.status != core::RowStatus::Ok) {
      return QGuiApplication::palette().brush(QPalette::Disabled, QPalette::Text);   // stale value
    }
    if (db_ && (index.column() == ColName || index.column() == ColType || index.column() == ColSize)) {
      const QColor c = typeColor(typeCategory(*db_, row.loc));
      if (c.isValid()) {
        return QBrush(c);
      }
    }
    return {};
  }

  if (role == Qt::BackgroundRole && index.column() == ColValue && row.changedMs) {
    const qint64 age = QDateTime::currentMSecsSinceEpoch() - row.changedMs;
    if (age >= 0 && age < highlightMs) {
      QColor c(0xFF, 0xD8, 0x4D);
      c.setAlphaF(0.75 * (1.0 - static_cast<double>(age) / highlightMs));
      return QBrush(c);
    }
  }
  return {};
}


QVariant MonitorModel::headerData(int section, Qt::Orientation orientation, int role) const
{
  if (orientation == Qt::Horizontal && role == Qt::ToolTipRole && section == ColType) {
    return typeColorLegend();
  }
  if (role != Qt::DisplayRole) {
    return {};
  }
  if (orientation == Qt::Vertical) {
    return section + 1;
  }
  switch (section) {
    case ColName    : return tr("Name");
    case ColAddress : return tr("Address");
    case ColType    : return tr("Type");
    case ColSize    : return tr("Size");
    case ColFormat  : return tr("Fmt");
    case ColValue   : return tr("Value");
    case ColStatus  : return tr("St");
    default         : return {};
  }
}


Qt::ItemFlags MonitorModel::flags(const QModelIndex& index) const
{
  if (!index.isValid()) {
    return Qt::ItemIsDropEnabled;
  }
  Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
  const core::MonitorRow& row = list_.rows[static_cast<std::size_t>(index.row())];
  if (index.column() == ColFormat) {
    f |= Qt::ItemIsEditable;
  }
  if (index.column() == ColValue && writeEnabled_ && !list_.readOnly && row.loc.ok && row.spec.writable()) {
    f |= Qt::ItemIsEditable;
  }
  return f;
}


bool MonitorModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
  if (!index.isValid() || role != Qt::EditRole) {
    return false;
  }
  if (index.column() == ColFormat) {
    setFormat(index.row(), core::displayFormatFromName(value.toString()));
    return true;
  }
  if (index.column() == ColValue) {
    emit writeRequested(index.row(), value.toString());
    return true;
  }
  return false;
}


Qt::DropActions MonitorModel::supportedDropActions() const
{
  return Qt::CopyAction | Qt::MoveAction;
}


Qt::DropActions MonitorModel::supportedDragActions() const
{
  return Qt::MoveAction;
}


QStringList MonitorModel::mimeTypes() const
{
  return { QString::fromLatin1(rowsMimeType), QString::fromLatin1(SymbolTreeModel::mimeType) };
}


QMimeData* MonitorModel::mimeData(const QModelIndexList& indexes) const
{
  QSet<int> rows;
  for (const QModelIndex& i : indexes) {
    rows.insert(i.row());
  }
  QList<int> sorted(rows.begin(), rows.end());
  std::sort(sorted.begin(), sorted.end());
  QStringList parts;
  QStringList paths;
  for (int r : sorted) {
    parts << QString::number(r);
    paths << list_.rows[static_cast<std::size_t>(r)].path;
  }
  auto* mime = new QMimeData;
  mime->setData(QString::fromLatin1(rowsMimeType), parts.join(QChar(',')).toLatin1());
  mime->setText(paths.join(QChar('\n')));
  return mime;
}


bool MonitorModel::canDropMimeData(const QMimeData* data, Qt::DropAction, int, int, const QModelIndex&) const
{
  return data && (data->hasFormat(QString::fromLatin1(rowsMimeType)) ||
                  data->hasFormat(QString::fromLatin1(SymbolTreeModel::mimeType)));
}


bool MonitorModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int, const QModelIndex& parent)
{
  if (!data || action == Qt::IgnoreAction) {
    return false;
  }
  if (row < 0 && parent.isValid()) {
    row = parent.row();   // dropped onto a row: insert before it
  }
  if (row < 0) {
    row = rowCount();
  }

  if (data->hasFormat(QString::fromLatin1(SymbolTreeModel::mimeType))) {
    const QStringList paths = QString::fromUtf8(data->data(QString::fromLatin1(SymbolTreeModel::mimeType)))
                                .split(QChar('\n'), Qt::SkipEmptyParts);
    emit addRequested(paths, row);   // the window confirms large additions first
    return false;   // nothing to remove on the source side
  }

  if (data->hasFormat(QString::fromLatin1(rowsMimeType))) {
    // internal move
    std::vector<int> moving;
    for (const QByteArray& part : data->data(QString::fromLatin1(rowsMimeType)).split(',')) {
      bool ok = false;
      const int r = part.toInt(&ok);
      if (ok && r >= 0 && r < rowCount()) {
        moving.push_back(r);
      }
    }
    if (moving.empty()) {
      return false;
    }
    beginResetModel();
    std::vector<core::MonitorRow> taken;
    int insertAt = row;
    for (int r : moving) {
      if (r < row) {
        --insertAt;
      }
    }
    for (auto it = moving.rbegin(); it != moving.rend(); ++it) {
      taken.insert(taken.begin(), std::move(list_.rows[static_cast<std::size_t>(*it)]));
      list_.rows.erase(list_.rows.begin() + *it);
    }
    insertAt = std::clamp(insertAt, 0, static_cast<int>(list_.rows.size()));
    list_.rows.insert(list_.rows.begin() + insertAt, std::make_move_iterator(taken.begin()),
                      std::make_move_iterator(taken.end()));
    highlighted_.clear();
    endResetModel();
    emit structureChanged();
    emit modified();
    return false;   // rows are already moved, the view must not remove anything
  }
  return false;
}

} // namespace view
