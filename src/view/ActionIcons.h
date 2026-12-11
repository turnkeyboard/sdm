// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Built-in glyphs of the action buttons (play, stop, power, reset ...), drawn with QPainter in any color.

#ifndef SDM_VIEW_ACTIONICONS_H
#define SDM_VIEW_ACTIONICONS_H

#include <QColor>
#include <QIcon>
#include <QString>
#include <QStringList>

namespace view {

// Glyph ids, the first one ("") is "no icon"
QStringList actionIconIds();

// Display name of a glyph ("Power")
QString actionIconTitle(const QString& id);

// The glyph in the given color (null icon for "" and unknown ids); disabled: the glyph in disabledColor
QIcon actionIcon(const QString& id, const QColor& color, const QColor& disabledColor = {});

} // namespace view

#endif // SDM_VIEW_ACTIONICONS_H
