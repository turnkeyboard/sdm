// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "TypeColors.h"

#include <QGuiApplication>
#include <QPalette>

namespace view {

namespace {

bool darkTheme()
{
  return QGuiApplication::palette().color(QPalette::Base).lightness() < 128;
}

struct Shade
{
  QRgb light;   // on light backgrounds
  QRgb dark;    // on dark backgrounds
};

Shade shade(TypeCategory c)
{
  switch (c) {
    case TypeCategory::Size8    : return { 0x2E7D32, 0x81C784 };   // green
    case TypeCategory::Size16   : return { 0x00838F, 0x4DD0E1 };   // cyan
    case TypeCategory::Size32   : return { 0x1565C0, 0x64B5F6 };   // blue
    case TypeCategory::Size64   : return { 0x6A1B9A, 0xCE93D8 };   // purple
    case TypeCategory::Bitfield : return { 0xD84315, 0xFFA726 };   // orange
    case TypeCategory::Struct   : return { 0xAD1457, 0xF06292 };   // magenta
    case TypeCategory::Array    : return { 0x8A6D00, 0xFFE057 };   // yellow
    case TypeCategory::Other    : break;
  }
  return { 0, 0 };
}

} // namespace


TypeCategory typeCategory(const core::SymbolDb& db, const core::Location& loc)
{
  if (loc.type < 0) {
    return TypeCategory::Other;
  }
  if (loc.bitSize) {
    return TypeCategory::Bitfield;
  }
  const core::Type& t = db.type(db.strip(loc.type));
  switch (t.kind) {
    case core::TypeKind::Struct :
    case core::TypeKind::Class :
    case core::TypeKind::Union :
      return TypeCategory::Struct;
    case core::TypeKind::Array :
      return TypeCategory::Array;
    case core::TypeKind::Base :
    case core::TypeKind::Enum :
    case core::TypeKind::Pointer :
      switch (db.sizeOf(loc.type)) {
        case 1  : return TypeCategory::Size8;
        case 2  : return TypeCategory::Size16;
        case 4  : return TypeCategory::Size32;
        case 8  : return TypeCategory::Size64;
        default : return TypeCategory::Other;
      }
    default :
      return TypeCategory::Other;
  }
}


QColor typeColor(TypeCategory c)
{
  if (c == TypeCategory::Other) {
    return {};
  }
  const Shade s = shade(c);
  return QColor::fromRgb(darkTheme() ? s.dark : s.light);
}


bool typeBold(TypeCategory c)
{
  return c == TypeCategory::Struct;
}


QString typeColorLegend()
{
  const struct { TypeCategory c; const char* text; } items[] = {
    { TypeCategory::Size8,    "8 bit" },
    { TypeCategory::Size16,   "16 bit" },
    { TypeCategory::Size32,   "32 bit" },
    { TypeCategory::Size64,   "64 bit" },
    { TypeCategory::Bitfield, "bitfield" },
    { TypeCategory::Struct,   "struct / class / union" },
    { TypeCategory::Array,    "array" },
  };
  QString html;
  for (const auto& i : items) {
    html += QStringLiteral("<span style=\"color:%1\">&#9632; %2</span><br>")
              .arg(typeColor(i.c).name(), QString::fromLatin1(i.text));
  }
  return html;
}

} // namespace view
