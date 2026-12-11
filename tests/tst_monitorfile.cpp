// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "core/MonitorFile.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

using namespace core;

class TstMonitorFile : public QObject
{
  Q_OBJECT

  static MonitorDocument sample(const QString& dir)
  {
    MonitorDocument d;
    d.elfPath                 = QDir(dir).filePath("build/fw.elf");
    d.connection.serial.port             = "COM7";
    d.connection.serial.baud             = 500;
    d.connection.serial.wires            = 2;
    d.connection.serial.timeoutMarginMs  = 80;
    d.protocol.addressWidth   = AddressWidthMode::A24;
    d.protocol.mergeAdjacent  = false;
    d.readOnly                = true;
    d.items.push_back({ "g_motor.speed", DisplayFormat::Dec, {} });
    d.items.push_back({ "app::g_mode", DisplayFormat::Auto, {} });
    d.items.push_back({ "buf[3]", DisplayFormat::Hex, {} });
    return d;
  }

private slots:
  void roundTrip()
  {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString file = tmp.filePath(QStringLiteral("list") + MonitorFile::extension);
    const MonitorDocument d = sample(tmp.path());
    QString err;
    QVERIFY2(MonitorFile::save(file, d, &err), qPrintable(err));

    MonitorDocument l;
    QVERIFY2(MonitorFile::load(file, l, &err), qPrintable(err));
    QCOMPARE(QFileInfo(l.elfPath).absoluteFilePath(), QFileInfo(d.elfPath).absoluteFilePath());
    QVERIFY(l.connection == d.connection);
    QVERIFY(l.protocol == d.protocol);
    QCOMPARE(l.readOnly, true);
    QCOMPARE(l.items.size(), std::size_t(3));
    QCOMPARE(l.items[0].symbol, QString("g_motor.speed"));
    QCOMPARE(l.items[0].format, DisplayFormat::Dec);
    QCOMPARE(l.items[2].format, DisplayFormat::Hex);

    // readable JSON with the ELF path relative to the list
    QFile f(file);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    QCOMPARE(o.value("format").toString(), QString("sdm-monitor"));
    QCOMPARE(o.value("version").toInt(), 1);
    QCOMPARE(o.value("elf").toString(), QString("build/fw.elf"));
    QCOMPARE(o.value("serial").toObject().value("wire").toInt(), 2);
    QCOMPARE(o.value("protocol").toObject().value("addressWidth").toString(), QString("24"));
  }

  void unknownKeysKept()
  {
    const QByteArray json = R"({
      "format": "sdm-monitor", "version": 1,
      "elf": "fw.elf",
      "serial": { "port": "ttyUSB0", "baud": 250, "wire": 1, "parity": "none" },
      "protocol": { "addressWidth": "auto", "future": 1 },
      "plot": { "enabled": true },
      "items": [ { "symbol": "x", "format": "bin", "color": "#ff0000" } ]
    })";
    MonitorDocument d;
    QString err;
    QString warn;
    QVERIFY2(MonitorFile::fromJson(QJsonDocument::fromJson(json).object(), "/base", d, &err, &warn), qPrintable(err));
    QCOMPARE(d.connection.serial.port, QString("ttyUSB0"));
    QCOMPARE(d.connection.serial.timeoutMarginMs, 20);    // default for a missing key
    QCOMPARE(d.items[0].format, DisplayFormat::Bin);

    const QJsonObject out = MonitorFile::toJson(d, "/base");
    QCOMPARE(out.value("plot").toObject().value("enabled").toBool(), true);
    QCOMPARE(out.value("serial").toObject().value("parity").toString(), QString("none"));
    QCOMPARE(out.value("protocol").toObject().value("future").toInt(), 1);
    QCOMPARE(out.value("items").toArray().at(0).toObject().value("color").toString(), QString("#ff0000"));
    // a serial list without CAN settings gets no "can" section
    QCOMPARE(out.value("transport").toString(), QString("serial"));
    QVERIFY(!out.contains("can"));
    // a list without action buttons gets no "actions" key
    QVERIFY(d.actions.empty());
    QVERIFY(!out.contains("actions"));
  }

  void actionsRoundTrip()
  {
    MonitorDocument d;
    ActionButton reset;
    reset.label  = "Reset";
    reset.target = "g_cmd.reset";
    reset.type   = "uint8";   // a symbol brings its type from the ELF: not stored
    reset.value  = "1";
    reset.color  = "#e5484d";
    reset.icon   = "power";
    ActionButton mode;
    mode.label  = "Mode 2";
    mode.target = "0x0000F010";
    mode.type   = "uint16";
    mode.value  = "2";
    mode.extra.insert("shortcut", "F9");
    d.actions = { reset, mode };

    const QJsonObject o = MonitorFile::toJson(d, "/base");
    const QJsonArray a = o.value("actions").toArray();
    QCOMPARE(a.size(), qsizetype(2));
    QCOMPARE(a.at(0).toObject().value("target").toString(), QString("g_cmd.reset"));
    QVERIFY(!a.at(0).toObject().contains("type"));
    QCOMPARE(a.at(1).toObject().value("type").toString(), QString("uint16"));
    QCOMPARE(a.at(1).toObject().value("shortcut").toString(), QString("F9"));

    MonitorDocument l;
    QString err;
    QVERIFY2(MonitorFile::fromJson(o, "/base", l, &err), qPrintable(err));
    QCOMPARE(l.actions.size(), std::size_t(2));
    reset.type.clear();
    QVERIFY(l.actions[0] == reset);
    QVERIFY(l.actions[1] == mode);
    QVERIFY(!l.extra.contains("actions"));   // a known key, not kept twice
  }

  void canRoundTrip()
  {
    MonitorDocument d;
    d.connection.transport           = Transport::Can;
    d.connection.can.plugin          = "peakcan";
    d.connection.can.device          = "usb0";
    d.connection.can.bitrate         = 250000;
    d.connection.can.requestId       = 0x601;
    d.connection.can.responseId      = 0x581;
    d.connection.can.timeoutMarginMs = 50;
    d.connection.serial.port         = "COM5";   // kept for switching back
    d.canExtra.insert("fd", false);

    const QJsonObject o = MonitorFile::toJson(d, "/base");
    QCOMPARE(o.value("transport").toString(), QString("can"));
    const QJsonObject can = o.value("can").toObject();
    QCOMPARE(can.value("requestId").toString(), QString("0x601"));   // readable hex
    QCOMPARE(can.value("responseId").toString(), QString("0x581"));
    QCOMPARE(can.value("fd").toBool(true), false);

    MonitorDocument l;
    QString err;
    QVERIFY2(MonitorFile::fromJson(o, "/base", l, &err), qPrintable(err));
    QVERIFY(l.connection == d.connection);
    QCOMPARE(l.connection.portName(), QString("peakcan:usb0"));
    QVERIFY(l.connection.can.idsValid());
    QCOMPARE(l.canExtra.value("fd").toBool(true), false);
  }

  void canIds()
  {
    const QByteArray json = R"({
      "format": "sdm-monitor", "transport": "can",
      "can": { "plugin": "socketcan", "device": "can0", "requestId": 1793, "responseId": "zz" }
    })";
    MonitorDocument d;
    QString err;
    QVERIFY2(MonitorFile::fromJson(QJsonDocument::fromJson(json).object(), "/", d, &err), qPrintable(err));
    QVERIFY(d.connection.isCan());
    QCOMPARE(d.connection.can.requestId, 0x701);   // a number is accepted as well
    QCOMPARE(d.connection.can.responseId, -1);     // invalid: not set
    QCOMPARE(d.connection.can.bitrate, 500000);    // default
    QVERIFY(!d.connection.can.idsValid());

    CanSettings c;
    QCOMPARE(CanSettings::idFromText("0x7FF"), 0x7FF);
    QCOMPARE(CanSettings::idFromText("18daf110"), 0x18DAF110);
    QCOMPARE(CanSettings::idFromText("0x20000000"), -1);   // more than 29 bit
    QCOMPARE(CanSettings::idFromText(""), -1);
    QCOMPARE(CanSettings::idText(0x12), QString("0x012"));
    c.requestId  = 0x800;
    c.responseId = 0x581;
    QVERIFY(!c.idsValid());   // 0x800 needs 29-bit ids
    c.extendedIds = true;
    QVERIFY(c.idsValid());
    c.responseId = 0x800;
    QVERIFY(!c.idsValid());   // the same id twice
  }

  void rejectsOtherFormats()
  {
    MonitorDocument d;
    QString err;
    QVERIFY(!MonitorFile::fromJson(QJsonObject { { "format", "something" } }, "/", d, &err));
    QVERIFY(!err.isEmpty());
  }

  void newerVersionWarns()
  {
    MonitorDocument d;
    QString err;
    QString warn;
    const QJsonObject o { { "format", "sdm-monitor" }, { "version", 99 }, { "items", QJsonArray() } };
    QVERIFY(MonitorFile::fromJson(o, "/", d, &err, &warn));
    QVERIFY(!warn.isEmpty());
  }

  void missingFile()
  {
    MonitorDocument d;
    QString err;
    QVERIFY(!MonitorFile::load("does/not/exist.sdm.json", d, &err));
    QVERIFY(!err.isEmpty());
  }
};

QTEST_GUILESS_MAIN(TstMonitorFile)
#include "tst_monitorfile.moc"
