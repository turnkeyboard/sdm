// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "ActionButtonsDialog.h"

#include "ActionBar.h"
#include "ActionIcons.h"

#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace view {

namespace {

  // quick picks next to the color button
  constexpr const char* presetColors[] = {
    "#3ddc84", "#2f80ed", "#e8b83a", "#f2994a", "#e5484d", "#9b51e0", "#14b8a6", "#6b7280"
  };

  QIcon colorSwatch(const QColor& c, int size = 16)
  {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(c.darker(130));
    p.setBrush(c);
    p.drawRoundedRect(QRectF(0.5, 0.5, size - 1.0, size - 1.0), 3, 3);
    return QIcon(pm);
  }
}


QIcon ActionButtonsDialog::swatchIcon(const core::ActionButton& action)
{
  QIcon icon;
  const QColor face = ActionBar::faceColor(action);
  const QColor text = ActionBar::textColorFor(face);
  for (const int size : { 16, 24, 32, 48 }) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(face.darker(125));
    p.setBrush(face);
    p.drawRoundedRect(QRectF(0.5, 0.5, size - 1.0, size - 1.0), size / 5.0, size / 5.0);
    const QIcon glyph = actionIcon(action.icon, text);
    if (!glyph.isNull()) {
      const int inner = size * 3 / 4;
      const int off   = (size - inner) / 2;
      p.drawPixmap(off, off, glyph.pixmap(inner, inner));
    }
    p.end();
    icon.addPixmap(pm);
  }
  return icon;
}


ActionButtonsDialog::ActionButtonsDialog(std::vector<core::ActionButton> buttons, const core::SymbolDb* db,
                                         int current, QWidget* parent)
  : QDialog(parent)
  , buttons_(std::move(buttons))
  , db_(db)
{
  setWindowTitle(tr("Action Buttons"));

  // --- list of buttons ---
  list_ = new QListWidget(this);
  list_->setIconSize(QSize(20, 20));
  list_->setMinimumWidth(180);
  btnAdd_    = new QPushButton(tr("&Add"), this);
  btnDup_    = new QPushButton(tr("Du&plicate"), this);
  btnRemove_ = new QPushButton(tr("&Remove"), this);
  btnUp_     = new QPushButton(tr("Move &Up"), this);
  btnDown_   = new QPushButton(tr("Move &Down"), this);
  auto* listButtons = new QHBoxLayout;
  listButtons->addWidget(btnAdd_);
  listButtons->addWidget(btnDup_);
  listButtons->addWidget(btnRemove_);
  auto* moveButtons = new QHBoxLayout;
  moveButtons->addWidget(btnUp_);
  moveButtons->addWidget(btnDown_);
  auto* left = new QVBoxLayout;
  left->addWidget(list_, 1);
  left->addLayout(listButtons);
  left->addLayout(moveButtons);

  // --- form of the selected button ---
  form_ = new QWidget(this);
  formLayout_ = new QFormLayout(form_);
  formLayout_->setContentsMargins(0, 0, 0, 0);

  label_ = new QLineEdit(form_);
  label_->setPlaceholderText(tr("text on the button, default: the target"));
  formLayout_->addRow(tr("&Label:"), label_);

  target_ = new QLineEdit(form_);
  target_->setPlaceholderText(tr("symbol path (g_cmd.reset) or address (0x0000F010)"));
  if (db_) {
    QStringList names;
    names.reserve(static_cast<qsizetype>(db_->variables.size()));
    for (const core::Variable& v : db_->variables) {
      names << v.name;
    }
    names.sort(Qt::CaseInsensitive);
    auto* completer = new QCompleter(names, target_);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    completer->setMaxVisibleItems(15);
    target_->setCompleter(completer);
  }
  formLayout_->addRow(tr("&Target:"), target_);

  type_ = new QComboBox(form_);
  type_->addItems(core::ActionButton::typeNames());
  type_->setToolTip(tr("Type of the value at the address. A symbol brings its type from the ELF."));
  formLayout_->addRow(tr("T&ype:"), type_);

  value_ = new QLineEdit(form_);
  value_->setPlaceholderText(tr("1, 0x10, 0b101, -5, 2.5, an enum name ..."));
  formLayout_->addRow(tr("&Value:"), value_);

  icon_ = new QComboBox(form_);
  const QColor glyphColor = palette().color(QPalette::Text);
  for (const QString& id : actionIconIds()) {
    icon_->addItem(actionIcon(id, glyphColor), actionIconTitle(id), id);
  }
  formLayout_->addRow(tr("&Icon:"), icon_);

  auto* colorRow = new QHBoxLayout;
  colorRow->setSpacing(3);
  color_ = new QToolButton(form_);
  color_->setText(tr("&Color..."));
  color_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  colorRow->addWidget(color_);
  colorRow->addSpacing(6);
  for (const char* name : presetColors) {
    const QColor c(QString::fromLatin1(name));
    auto* preset = new QToolButton(form_);
    preset->setIcon(colorSwatch(c));
    preset->setAutoRaise(true);
    preset->setToolTip(c.name());
    connect(preset, &QToolButton::clicked, this, [this, c]() { setColor(c); });
    colorRow->addWidget(preset);
  }
  colorRow->addStretch(1);
  formLayout_->addRow(tr("Color:"), colorRow);

  check_ = new QLabel(form_);
  check_->setWordWrap(true);
  check_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  formLayout_->addRow(tr("Check:"), check_);

  preview_ = new QToolButton(form_);
  preview_->setFocusPolicy(Qt::NoFocus);
  preview_->setIconSize(QSize(16, 16));
  formLayout_->addRow(tr("Preview:"), preview_);

  auto* hint = new QLabel(tr("A click on the button writes the value to the target. A symbol brings its type "
                             "from the ELF; an address needs the type."), form_);
  hint->setWordWrap(true);
  hint->setForegroundRole(QPalette::PlaceholderText);
  formLayout_->addRow(hint);

  auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

  auto* top = new QHBoxLayout;
  top->addLayout(left);
  top->addSpacing(8);
  top->addWidget(form_, 1);
  auto* main = new QVBoxLayout(this);
  main->addLayout(top, 1);
  main->addWidget(box);

  // --- behaviour ---
  connect(list_, &QListWidget::currentRowChanged, this, &ActionButtonsDialog::select);
  connect(btnAdd_, &QPushButton::clicked, this, &ActionButtonsDialog::addButton);
  connect(btnDup_, &QPushButton::clicked, this, &ActionButtonsDialog::duplicateButton);
  connect(btnRemove_, &QPushButton::clicked, this, &ActionButtonsDialog::removeButton);
  connect(btnUp_, &QPushButton::clicked, this, [this]() { moveButton(-1); });
  connect(btnDown_, &QPushButton::clicked, this, [this]() { moveButton(+1); });
  for (QLineEdit* e : { label_, target_, value_ }) {
    connect(e, &QLineEdit::textChanged, this, &ActionButtonsDialog::storeForm);
  }
  connect(type_, &QComboBox::currentIndexChanged, this, &ActionButtonsDialog::storeForm);
  connect(icon_, &QComboBox::currentIndexChanged, this, &ActionButtonsDialog::storeForm);
  connect(color_, &QToolButton::clicked, this, [this]() {
    if (current_ < 0) {
      return;
    }
    const QColor c = QColorDialog::getColor(ActionBar::faceColor(buttons_[static_cast<std::size_t>(current_)]), this,
                                            tr("Button Color"));
    if (c.isValid()) {
      setColor(c);
    }
  });

  for (const core::ActionButton& b : buttons_) {
    list_->addItem(new QListWidgetItem(swatchIcon(b), b.text()));
  }
  const int count = static_cast<int>(buttons_.size());
  const int start = (current >= 0 && current < count) ? current : (count > 0 ? 0 : -1);
  if (start >= 0) {
    list_->setCurrentRow(start);
  }
  else {
    select(-1);
  }
  resize(760, 440);
}


void ActionButtonsDialog::select(int row)
{
  current_ = row;
  loadForm();
  updateControls();
  if (row >= 0) {
    target_->setFocus();
  }
}


void ActionButtonsDialog::loadForm()
{
  loading_ = true;
  if (current_ >= 0) {
    const core::ActionButton& b = buttons_[static_cast<std::size_t>(current_)];
    label_->setText(b.label);
    target_->setText(b.target);
    const int ti = type_->findText(b.type);
    type_->setCurrentIndex(ti >= 0 ? ti : 0);
    value_->setText(b.value);
    const int ii = icon_->findData(b.icon);
    icon_->setCurrentIndex(ii >= 0 ? ii : 0);
  }
  else {
    label_->clear();
    target_->clear();
    value_->clear();
    type_->setCurrentIndex(0);
    icon_->setCurrentIndex(0);
  }
  loading_ = false;
  storeForm();
}


void ActionButtonsDialog::storeForm()
{
  if (loading_) {
    return;
  }
  if (current_ >= 0) {
    core::ActionButton& b = buttons_[static_cast<std::size_t>(current_)];
    b.label  = label_->text();
    b.target = target_->text().trimmed();
    b.value  = value_->text();
    b.icon   = icon_->currentData().toString();
    // only an address has an explicit type, a symbol brings its type from the ELF
    b.type = b.isAddress() ? type_->currentText() : QString();
    if (QListWidgetItem* item = list_->item(current_)) {
      item->setText(b.text());
      item->setIcon(swatchIcon(b));
    }
  }
  updateCheck();
}


void ActionButtonsDialog::updateCheck()
{
  if (current_ < 0) {
    formLayout_->setRowVisible(type_, false);
    check_->clear();
    preview_->hide();
    return;
  }
  const core::ActionButton& b = buttons_[static_cast<std::size_t>(current_)];
  formLayout_->setRowVisible(type_, b.isAddress());

  const core::ActionTarget t = b.prepare(db_);
  if (t.ok) {
    const int addressSize = db_ ? db_->addressSize : 4;
    const QString address = QStringLiteral("0x") +
                            QString::number(t.loc.address, 16).toUpper().rightJustified(addressSize * 2, QChar('0'));
    check_->setText(tr("%1 · %2 · writes %3").arg(address, t.typeName,
                                                    QString::fromLatin1(t.mem.toHex(' ').toUpper())));
    check_->setStyleSheet(QString());
  }
  else {
    QString text = t.error;
    if (t.resolved) {
      text = tr("%1 (%2)").arg(t.error, t.typeName);
    }
    check_->setText(text);
    check_->setStyleSheet(QStringLiteral("color: #d33;"));
  }

  preview_->show();
  preview_->setText(b.text().isEmpty() ? tr("(no label)") : b.text());
  ActionBar::applyStyle(preview_, b);
  preview_->setToolTip(ActionBar::describe(b, t, db_ ? db_->addressSize : 4));
  color_->setIcon(colorSwatch(ActionBar::faceColor(b)));
}


void ActionButtonsDialog::updateControls()
{
  const int count = static_cast<int>(buttons_.size());
  form_->setEnabled(current_ >= 0);
  btnDup_->setEnabled(current_ >= 0);
  btnRemove_->setEnabled(current_ >= 0);
  btnUp_->setEnabled(current_ > 0);
  btnDown_->setEnabled(current_ >= 0 && current_ < count - 1);
}


void ActionButtonsDialog::addButton()
{
  core::ActionButton b;
  b.icon = QStringLiteral("bolt");
  buttons_.push_back(b);
  list_->addItem(new QListWidgetItem(swatchIcon(b), b.text()));
  list_->setCurrentRow(static_cast<int>(buttons_.size()) - 1);
}


void ActionButtonsDialog::duplicateButton()
{
  if (current_ < 0) {
    return;
  }
  core::ActionButton b = buttons_[static_cast<std::size_t>(current_)];
  const int row = current_ + 1;
  buttons_.insert(buttons_.begin() + row, b);
  list_->insertItem(row, new QListWidgetItem(swatchIcon(b), b.text()));
  list_->setCurrentRow(row);
}


void ActionButtonsDialog::removeButton()
{
  if (current_ < 0) {
    return;
  }
  const int row = current_;
  buttons_.erase(buttons_.begin() + row);
  const int count = static_cast<int>(buttons_.size());
  const int next  = count > 0 ? std::min(row, count - 1) : -1;
  {
    // the list must not select rows while it and buttons_ differ
    const QSignalBlocker block(list_);
    delete list_->takeItem(row);
    list_->setCurrentRow(next);
  }
  select(next);
}


void ActionButtonsDialog::moveButton(int delta)
{
  const int from = current_;
  const int to   = from + delta;
  if (from < 0 || to < 0 || to >= static_cast<int>(buttons_.size())) {
    return;
  }
  std::swap(buttons_[static_cast<std::size_t>(from)], buttons_[static_cast<std::size_t>(to)]);
  {
    const QSignalBlocker block(list_);
    QListWidgetItem* item = list_->takeItem(from);
    list_->insertItem(to, item);
    list_->setCurrentRow(to);
  }
  select(to);
}


void ActionButtonsDialog::setColor(const QColor& color)
{
  if (current_ < 0 || !color.isValid()) {
    return;
  }
  buttons_[static_cast<std::size_t>(current_)].color = color.name();
  storeForm();
}

} // namespace view
