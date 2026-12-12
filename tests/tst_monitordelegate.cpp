// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// The value editor of the monitor list while polling refreshes the row.

#include "TestDb.h"
#include "view/MonitorDelegate.h"
#include "view/MonitorModel.h"

#include <QDateTime>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTableView>
#include <QTest>

using namespace core;

class TstMonitorDelegate : public QObject
{
  Q_OBJECT

  test::TestDb t_ { util::Endian::Little };

  // a new value of row 0, as a completed read of the poller reports it
  static void poll(MonitorList& list, view::MonitorModel& model, quint32 v)
  {
    MonitorRow& r = list.rows[0];
    r.value     = QByteArray(reinterpret_cast<const char*>(&v), 4);   // little endian host and target
    r.status    = RowStatus::Ok;
    r.changedMs = QDateTime::currentMSecsSinceEpoch();
    model.rowsUpdated({ 0 });
  }

private slots:
  void initTestCase()
  {
    t_.var("counter", 0x1000, t_.u32);
    t_.db.finalize();
  }

  void editorKeepsTypedTextWhilePolling()
  {
    MonitorList list;
    list.add("counter");
    view::MonitorModel model(list, 4);
    model.setDatabase(&t_.db);
    model.setWriteEnabled(true);
    QTableView view;
    view.setModel(&model);
    view.setItemDelegate(new view::MonitorDelegate(&view));
    view.show();
    poll(list, model, 1);

    // the editor opens with the current value, selected
    const QModelIndex idx = model.index(0, view::MonitorModel::ColValue);
    view.edit(idx);
    auto* edit = qobject_cast<QLineEdit*>(view.indexWidget(idx));
    QVERIFY(edit);
    QCOMPARE(edit->text(), QString("1"));
    QCOMPARE(edit->selectedText(), QString("1"));

    // the counter keeps changing while the user types
    QTest::keyClicks(edit, "4");
    poll(list, model, 2);
    QTest::keyClicks(edit, "2");
    poll(list, model, 3);
    model.setWriteEnabled(false);   // refreshes the whole column
    model.setWriteEnabled(true);
    QCOMPARE(edit->text(), QString("42"));

    // Enter writes the typed value (the delegate commits and closes the editor queued)
    QSignalSpy written(&model, &view::MonitorModel::writeRequested);
    QTest::keyClick(edit, Qt::Key_Return);
    QTRY_COMPARE(written.count(), 1);
    QTRY_VERIFY(!view.indexWidget(idx));
    QCOMPARE(written.at(0).at(0).toInt(), 0);
    QCOMPARE(written.at(0).at(1).toString(), QString("42"));

    // the next editor starts with the value of that moment
    poll(list, model, 7);
    view.edit(idx);
    edit = qobject_cast<QLineEdit*>(view.indexWidget(idx));
    QVERIFY(edit);
    QCOMPARE(edit->text(), QString("7"));
  }

  void unchangedEditorWritesNothing()
  {
    MonitorList list;
    list.add("counter");
    view::MonitorModel model(list, 4);
    model.setDatabase(&t_.db);
    model.setWriteEnabled(true);
    QTableView view;
    view.setModel(&model);
    view.setItemDelegate(new view::MonitorDelegate(&view));
    view.show();
    poll(list, model, 5);

    const QModelIndex idx = model.index(0, view::MonitorModel::ColValue);
    view.edit(idx);
    auto* edit = qobject_cast<QLineEdit*>(view.indexWidget(idx));
    QVERIFY(edit);
    poll(list, model, 6);
    QSignalSpy written(&model, &view::MonitorModel::writeRequested);
    QTest::keyClick(edit, Qt::Key_Return);
    QTRY_VERIFY(!view.indexWidget(idx));
    QCOMPARE(written.count(), 0);   // nothing typed: no write
  }
};

QTEST_MAIN(TstMonitorDelegate)
#include "tst_monitordelegate.moc"
