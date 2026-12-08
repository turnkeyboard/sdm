// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// sdm_elfdump <file.elf> [filter]
// Prints the target info and all variable leaves as SDM decodes them, with the initial
// value from the ELF image where available. Debugging aid for the ELF/DWARF reader.

#include "ElfImage.h"
#include "core/SymbolLoader.h"
#include "core/ValueCodec.h"

#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char* argv[])
{
  QCoreApplication app(argc, argv);
  const QStringList args = app.arguments();
  QTextStream out(stdout);
  if (args.size() < 2) {
    out << "usage: sdm_elfdump <file.elf> [filter]\n";
    return 2;
  }
  const QString filter = args.size() > 2 ? args.at(2) : QString();

  core::SymbolDb db;
  QString error;
  if (!core::SymbolLoader::load(args.at(1), db, &error)) {
    out << "error: " << error << "\n";
    return 1;
  }
  test::ElfImage image;
  image.load(args.at(1));

  out << "machine " << db.machineName << ", ELF" << db.elfClass << ", "
      << (db.endian == util::Endian::Little ? "little" : "big") << " endian, "
      << db.variables.size() << " variables, " << db.types.size() << " types\n";
  for (const QString& w : db.warnings) {
    out << "warning: " << w << "\n";
  }

  for (int i = 0; i < static_cast<int>(db.variables.size()); ++i) {
    const core::Variable& v = db.variables[static_cast<std::size_t>(i)];
    if (!filter.isEmpty() && !v.name.contains(filter)) {
      continue;
    }
    const core::Location loc = db.variableLocation(i);
    out << QStringLiteral("%1  %2  %3  (%4)%5\n")
             .arg(v.address, 8, 16, QLatin1Char('0'))
             .arg(v.name, db.typeName(v.type))
             .arg(loc.size)
             .arg(v.file.isEmpty() ? QString() : QStringLiteral("  ") + v.file);
    for (const core::Location& leaf : db.leaves(loc, 64)) {
      const core::ValueSpec spec = core::ValueSpec::fromLocation(db, leaf);
      const QByteArray mem = image.read(leaf.address, leaf.size);
      out << QStringLiteral("    %1  %2 : %3 = %4\n")
               .arg(leaf.address, 8, 16, QLatin1Char('0'))
               .arg(leaf.path, db.typeName(leaf.type),
                    mem.isEmpty() ? QStringLiteral("?")
                                  : core::ValueCodec::format(spec, mem, core::DisplayFormat::Auto));
    }
  }
  return 0;
}
