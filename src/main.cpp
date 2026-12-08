// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// SDM is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3
// of the License, or (at your option) any later version.

#include "view/MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char* argv[])
{
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("SDM"));
  QApplication::setApplicationDisplayName(QStringLiteral("Serial Debug Monitor"));
  QApplication::setOrganizationName(QStringLiteral("turnkeyboard"));
  QApplication::setApplicationVersion(QStringLiteral(SDM_VERSION));

  QCommandLineParser parser;
  parser.setApplicationDescription(QStringLiteral("Serial Debug Monitor - SWDM master"));
  parser.addHelpOption();
  parser.addVersionOption();
  parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("ELF file or monitor list (*.sdm.json) to open"));
  parser.process(app);

  view::MainWindow window;
  window.show();
  for (const QString& file : parser.positionalArguments()) {
    window.openPath(file);
  }
  return QApplication::exec();
}
