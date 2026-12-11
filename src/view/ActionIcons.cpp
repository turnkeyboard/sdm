// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "ActionIcons.h"

#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>

#include <array>
#include <cmath>
#include <numbers>

namespace view {

namespace {

  struct Glyph
  {
    const char* id;
    const char* title;
  };

  constexpr std::array<Glyph, 16> glyphs { {
    { "",      QT_TRANSLATE_NOOP("ActionIcons", "None") },
    { "play",  QT_TRANSLATE_NOOP("ActionIcons", "Play") },
    { "pause", QT_TRANSLATE_NOOP("ActionIcons", "Pause") },
    { "stop",  QT_TRANSLATE_NOOP("ActionIcons", "Stop") },
    { "power", QT_TRANSLATE_NOOP("ActionIcons", "Power") },
    { "reset", QT_TRANSLATE_NOOP("ActionIcons", "Reset") },
    { "bolt",  QT_TRANSLATE_NOOP("ActionIcons", "Bolt") },
    { "flag",  QT_TRANSLATE_NOOP("ActionIcons", "Flag") },
    { "bell",  QT_TRANSLATE_NOOP("ActionIcons", "Bell") },
    { "check", QT_TRANSLATE_NOOP("ActionIcons", "Check") },
    { "cross", QT_TRANSLATE_NOOP("ActionIcons", "Cross") },
    { "plus",  QT_TRANSLATE_NOOP("ActionIcons", "Plus") },
    { "minus", QT_TRANSLATE_NOOP("ActionIcons", "Minus") },
    { "up",    QT_TRANSLATE_NOOP("ActionIcons", "Up") },
    { "down",  QT_TRANSLATE_NOOP("ActionIcons", "Down") },
    { "star",  QT_TRANSLATE_NOOP("ActionIcons", "Star") },
  } };

  constexpr double strokeWidth = 2.6;   // in the 24 x 24 glyph box

  QPolygonF poly(std::initializer_list<QPointF> points)
  {
    return QPolygonF(QList<QPointF>(points));
  }

  // Draws the glyph in a 24 x 24 box; false for unknown ids
  bool drawGlyph(QPainter& p, const QString& id, const QColor& color)
  {
    QPen pen(color, strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const auto stroke = [&]() {
      p.setPen(pen);
      p.setBrush(Qt::NoBrush);
    };
    const auto fill = [&]() {
      // a thin outline in the same color rounds the corners of filled shapes
      p.setPen(QPen(color, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(color);
    };

    if (id == QLatin1String("play")) {
      fill();
      p.drawPolygon(poly({ { 7.5, 4.5 }, { 19.5, 12 }, { 7.5, 19.5 } }));
    }
    else if (id == QLatin1String("pause")) {
      fill();
      p.drawRoundedRect(QRectF(6, 5, 4, 14), 1, 1);
      p.drawRoundedRect(QRectF(14, 5, 4, 14), 1, 1);
    }
    else if (id == QLatin1String("stop")) {
      fill();
      p.drawRoundedRect(QRectF(5.5, 5.5, 13, 13), 2, 2);
    }
    else if (id == QLatin1String("power")) {
      stroke();
      // open ring with a gap at the top, and the bar through the gap
      p.drawArc(QRectF(4.5, 5, 15, 15), 120 * 16, 300 * 16);
      p.drawLine(QPointF(12, 3), QPointF(12, 11.5));
    }
    else if (id == QLatin1String("reset")) {
      stroke();
      // ring open at the upper right, the arrow head at its right end points up (counterclockwise)
      p.drawArc(QRectF(4.5, 4.5, 15, 15), 70 * 16, 290 * 16);
      fill();
      p.drawPolygon(poly({ { 19.5, 6.6 }, { 23, 12.3 }, { 16, 12.3 } }));
    }
    else if (id == QLatin1String("bolt")) {
      fill();
      p.drawPolygon(poly({ { 14, 2 }, { 5, 13.5 }, { 11.5, 13.5 }, { 10, 22 }, { 19, 10 }, { 12.5, 10 } }));
    }
    else if (id == QLatin1String("flag")) {
      stroke();
      p.drawLine(QPointF(6, 3.5), QPointF(6, 20.5));
      fill();
      p.drawPolygon(poly({ { 6, 4 }, { 19, 4 }, { 15.5, 8.5 }, { 19, 13 }, { 6, 13 } }));
    }
    else if (id == QLatin1String("bell")) {
      fill();
      QPainterPath bell;
      bell.moveTo(4.5, 17);
      bell.lineTo(6.5, 14.5);
      bell.lineTo(6.5, 10.5);
      bell.cubicTo(6.5, 6.8, 9, 4.2, 12, 4.2);
      bell.cubicTo(15, 4.2, 17.5, 6.8, 17.5, 10.5);
      bell.lineTo(17.5, 14.5);
      bell.lineTo(19.5, 17);
      bell.closeSubpath();
      p.drawPath(bell);
      p.drawEllipse(QPointF(12, 19.6), 2, 2);
      p.drawEllipse(QPointF(12, 3.2), 1.3, 1.3);
    }
    else if (id == QLatin1String("check")) {
      stroke();
      p.drawPolyline(poly({ { 5, 12.5 }, { 10, 17.5 }, { 19, 7 } }));
    }
    else if (id == QLatin1String("cross")) {
      stroke();
      p.drawLine(QPointF(6, 6), QPointF(18, 18));
      p.drawLine(QPointF(18, 6), QPointF(6, 18));
    }
    else if (id == QLatin1String("plus")) {
      stroke();
      p.drawLine(QPointF(12, 5), QPointF(12, 19));
      p.drawLine(QPointF(5, 12), QPointF(19, 12));
    }
    else if (id == QLatin1String("minus")) {
      stroke();
      p.drawLine(QPointF(5, 12), QPointF(19, 12));
    }
    else if (id == QLatin1String("up")) {
      stroke();
      p.drawLine(QPointF(12, 19.5), QPointF(12, 5));
      p.drawPolyline(poly({ { 6, 11 }, { 12, 5 }, { 18, 11 } }));
    }
    else if (id == QLatin1String("down")) {
      stroke();
      p.drawLine(QPointF(12, 4.5), QPointF(12, 19));
      p.drawPolyline(poly({ { 6, 13 }, { 12, 19 }, { 18, 13 } }));
    }
    else if (id == QLatin1String("star")) {
      fill();
      QPolygonF star;
      for (int i = 0; i < 10; ++i) {
        const double r = (i % 2 == 0) ? 9.5 : 4.0;
        const double a = -std::numbers::pi / 2 + i * std::numbers::pi / 5;
        star << QPointF(12 + r * std::cos(a), 12.8 + r * std::sin(a));
      }
      p.drawPolygon(star);
    }
    else {
      return false;
    }
    return true;
  }

  QPixmap glyphPixmap(const QString& id, const QColor& color, int size)
  {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    drawGlyph(p, id, color);
    return pm;
  }
}


QStringList actionIconIds()
{
  QStringList ids;
  for (const Glyph& g : glyphs) {
    ids << QString::fromLatin1(g.id);
  }
  return ids;
}


QString actionIconTitle(const QString& id)
{
  for (const Glyph& g : glyphs) {
    if (id == QLatin1String(g.id)) {
      return QCoreApplication::translate("ActionIcons", g.title);
    }
  }
  return id;
}


QIcon actionIcon(const QString& id, const QColor& color, const QColor& disabledColor)
{
  QIcon icon;
  if (id.isEmpty() || !actionIconIds().contains(id)) {
    return icon;
  }
  for (const int size : { 16, 20, 24, 32, 40, 48, 64 }) {
    icon.addPixmap(glyphPixmap(id, color, size), QIcon::Normal);
    if (disabledColor.isValid()) {
      icon.addPixmap(glyphPixmap(id, disabledColor, size), QIcon::Disabled);
    }
  }
  return icon;
}

} // namespace view
