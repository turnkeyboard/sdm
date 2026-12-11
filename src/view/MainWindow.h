// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Main window: symbol tree (left), monitor list (right), toolbar, menus and status bar.

#ifndef SDM_VIEW_MAINWINDOW_H
#define SDM_VIEW_MAINWINDOW_H

#include "core/MonitorFile.h"
#include "core/MonitorList.h"
#include "core/SymbolDb.h"

#include <QMainWindow>
#include <QModelIndex>
#include <QTimer>

#include <memory>

class QAction;
class QComboBox;
class QFileSystemWatcher;
class QLabel;
class QLineEdit;
class QMenu;
class QSplitter;
class QTableView;
class QTreeView;

namespace view {

class ActionBar;
class MonitorController;
class MonitorModel;
class SymbolSortProxy;
class SymbolTreeModel;

class MainWindow : public QMainWindow
{
  Q_OBJECT

public:
  explicit MainWindow(QWidget* parent = nullptr);
  ~MainWindow() override;

  // Opens an ELF or a monitor list (*.sdm.json)
  void openPath(const QString& path);

protected:
  void closeEvent(QCloseEvent* event) override;

private:
  // setup
  void createActions();
  void createMenus();
  void createToolBar();
  void createCentral();
  void createStatusBar();

  // ELF
  void openElfDialog();
  bool loadElf(const QString& path, bool reload = false);
  void reloadElf();
  void onElfFileChanged(const QString& path);
  void watchElf(const QString& path);

  // monitor list documents
  void newList();
  void openListDialog();
  bool loadList(const QString& path);
  bool saveList();
  bool saveListAs();
  bool writeList(const QString& path);
  bool maybeSave();
  void updateRecentMenu();
  void setModified(bool modified);
  void updateTitle();

  // target
  void toggleConnect(bool on);
  void togglePolling(bool on);
  void showSettings();
  void setReadOnly(bool on);
  void applySessionSettings(const core::ConnectionSettings& c, const core::ProtocolSettings& p);

  // action buttons (stored in doc_.actions)
  // Opens the button dialog at button current; add: a new button appended and selected
  void editActionButtons(int current, const core::ActionButton* add = nullptr);
  // New button for a symbol path, from the context menus
  void configureAsButton(const QString& path, const QString& value);
  void triggerActionButton(int index);
  void removeActionButton(int index);
  void showActionButtons();     // rebuilds the action bar from doc_.actions
  void refreshActionBar();      // enabled state and tooltips of the buttons

  // tree / monitor interaction
  void onTreeClicked(const QModelIndex& proxyIndex);
  void addTreeSelection();
  void addFromTree(const QModelIndexList& proxyIndexes);
  // Adds symbol paths (row: insert position, -1 = end), warns first when many are added.
  // Returns the number of rows added.
  int addSymbols(QStringList paths, int row = -1);
  void removeSelectedRows();
  void setSelectedFormat(core::DisplayFormat f);
  void treeContextMenu(const QPoint& pos);
  void monitorContextMenu(const QPoint& pos);
  void copySelectedValues();

  // state display
  void updateActions();
  void updateStatus();
  void fitAddressColumn();
  void showMessage(const QString& text, int ms = 6000);
  QString portSummary() const;

  // data
  std::unique_ptr<core::SymbolDb> db_;
  core::MonitorList     list_;
  core::MonitorDocument doc_;           // unknown JSON keys of the loaded list are kept here
  QString               listPath_;
  bool                  modified_ = false;

  // models
  SymbolTreeModel*   treeModel_  = nullptr;
  SymbolSortProxy*   treeProxy_  = nullptr;
  MonitorModel*      monitorModel_ = nullptr;
  MonitorController* controller_ = nullptr;

  // widgets
  QSplitter*  splitter_    = nullptr;
  QTreeView*  tree_        = nullptr;
  QLineEdit*  filter_      = nullptr;
  QComboBox*  sortMode_    = nullptr;
  QTableView* monitor_     = nullptr;
  QComboBox*  portCombo_   = nullptr;
  QLabel*     lblPort_     = nullptr;
  QLabel*     lblLink_     = nullptr;
  QLabel*     lblCycle_    = nullptr;
  QLabel*     lblErrors_   = nullptr;
  QLabel*     lblElf_      = nullptr;
  QMenu*      recentMenu_  = nullptr;
  ActionBar*  actionBar_   = nullptr;

  // actions
  QAction* actOpenElf_    = nullptr;
  QAction* actReloadElf_  = nullptr;
  QAction* actNewList_    = nullptr;
  QAction* actOpenList_   = nullptr;
  QAction* actSaveList_   = nullptr;
  QAction* actSaveListAs_ = nullptr;
  QAction* actExit_       = nullptr;
  QAction* actConnect_    = nullptr;
  QAction* actStart_      = nullptr;
  QAction* actReadOnce_   = nullptr;
  QAction* actSettings_   = nullptr;
  QAction* actReadOnly_   = nullptr;
  QAction* actResetStats_ = nullptr;
  QAction* actActionButtons_ = nullptr;
  QAction* actAddToMonitor_ = nullptr;
  QAction* actRemoveRows_ = nullptr;
  QAction* actCopyValue_  = nullptr;
  QAction* actAbout_      = nullptr;
  QAction* actAboutQt_    = nullptr;

  // ELF auto reload
  QFileSystemWatcher* watcher_ = nullptr;
  QTimer              reloadTimer_;
  int                 reloadRetries_ = 0;
};

} // namespace view

#endif // SDM_VIEW_MAINWINDOW_H
