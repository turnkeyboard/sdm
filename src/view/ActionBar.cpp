// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "ActionBar.h"

#include "ActionIcons.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QMenu>
#include <QToolButton>

namespace view {

ActionBar::ActionBar(QWidget* parent)
  : QToolBar(tr("Actions"), parent)
{
  setObjectName(QStringLiteral("actionToolBar"));
  setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  setIconSize(QSize(16, 16));
  // shown exactly when the monitor list has buttons, not switched in the toolbar menu
  toggleViewAction()->setVisible(false);
  setVisible(false);
}


void ActionBar::setButtons(const std::vector<core::ActionButton>& buttons)
{
  buttons_ = buttons;
  qDeleteAll(actions_);   // QToolBar::clear() would only remove them
  actions_.clear();
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    const core::ActionButton& b = buttons_[i];
    QAction* a = addAction(b.text());
    const int index = static_cast<int>(i);
    connect(a, &QAction::triggered, this, [this, index]() { emit triggered(index); });
    if (auto* tb = qobject_cast<QToolButton*>(widgetForAction(a))) {
      applyStyle(tb, b);
      a->setIcon(tb->icon());   // the button takes its icon from the action whenever the action changes
    }
    actions_ << a;
  }
  setVisible(!buttons_.empty());
}


void ActionBar::refresh(const core::SymbolDb* db, const QString& blockedReason)
{
  const int addressSize = db ? db->addressSize : 4;
  for (int i = 0; i < actions_.size(); ++i) {
    const core::ActionButton& b = buttons_[static_cast<std::size_t>(i)];
    const core::ActionTarget t = b.prepare(db);
    QString tip = describe(b, t, addressSize);
    if (t.ok && !blockedReason.isEmpty()) {
      tip += QStringLiteral("\n") + tr("Disabled: %1").arg(blockedReason);
    }
    actions_[i]->setEnabled(t.ok && blockedReason.isEmpty());
    actions_[i]->setToolTip(tip);
  }
}


QColor ActionBar::faceColor(const core::ActionButton& action)
{
  const QColor c(action.color);
  return c.isValid() ? c : QColor(QString::fromLatin1(core::ActionButton::defaultColor));
}


QColor ActionBar::textColorFor(const QColor& face)
{
  // perceived brightness (ITU-R BT.601)
  const double y = 0.299 * face.red() + 0.587 * face.green() + 0.114 * face.blue();
  return y > 150.0 ? QColor(0x14, 0x14, 0x14) : QColor(Qt::white);
}


void ActionBar::applyStyle(QToolButton* button, const core::ActionButton& action)
{
  const QColor face = faceColor(action);
  const QColor text = textColorFor(face);
  // disabled: the face blended into the background, the text in the contrast color of that blend, dimmed
  const QColor bg = button->palette().color(QPalette::Window);
  const auto mix = [](const QColor& a, const QColor& b, double t) {
    return QColor::fromRgbF(static_cast<float>(a.redF() * (1.0 - t) + b.redF() * t),
                            static_cast<float>(a.greenF() * (1.0 - t) + b.greenF() * t),
                            static_cast<float>(a.blueF() * (1.0 - t) + b.blueF() * t));
  };
  const QColor fadedFace = mix(face, bg, 0.55);
  const QColor fadedText = mix(textColorFor(fadedFace), fadedFace, 0.35);
  const auto rgba = [](const QColor& c) {
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
  };

  button->setIcon(actionIcon(action.icon, text, fadedText));
  button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button->setStyleSheet(QStringLiteral(
    "QToolButton { background-color: %1; color: %2; border: 1px solid %3; border-radius: 4px;"
    " padding: 2px 9px 2px 6px; margin: 1px 2px; }"
    "QToolButton:hover { background-color: %4; }"
    "QToolButton:pressed { background-color: %3; }"
    "QToolButton:disabled { background-color: %5; color: %6; border-color: %5; }")
    .arg(face.name(), text.name(), face.darker(125).name(), face.lighter(112).name(), rgba(fadedFace),
         rgba(fadedText)));
}


QString ActionBar::describe(const core::ActionButton& action, const core::ActionTarget& target, int addressSize)
{
  if (!target.ok) {
    return tr("Cannot write: %1").arg(target.error);
  }
  const QString address = QStringLiteral("0x") +
                          QString::number(target.loc.address, 16).toUpper().rightJustified(addressSize * 2, QChar('0'));
  return tr("Writes %1 to %2 (%3, %4)").arg(action.value.trimmed(), target.loc.path, address, target.typeName);
}


void ActionBar::contextMenuEvent(QContextMenuEvent* event)
{
  const int index = static_cast<int>(actions_.indexOf(actionAt(event->pos())));
  QMenu menu(this);
  if (index >= 0) {
    connect(menu.addAction(tr("&Edit...")), &QAction::triggered, this, [this, index]() { emit editRequested(index); });
    connect(menu.addAction(tr("&Remove")), &QAction::triggered, this, [this, index]() { emit removeRequested(index); });
    menu.addSeparator();
  }
  connect(menu.addAction(tr("&Add Action Button...")), &QAction::triggered, this, &ActionBar::addRequested);
  menu.exec(event->globalPos());
  event->accept();
}

} // namespace view
