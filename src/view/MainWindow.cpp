// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "MainWindow.h"

#include "ActionBar.h"
#include "ActionButtonsDialog.h"
#include "MonitorController.h"
#include "MonitorDelegate.h"
#include "MonitorModel.h"
#include "SettingsDialog.h"
#include "SymbolSortProxy.h"
#include "SymbolTreeModel.h"

#include "core/ReadPlanner.h"
#include "core/SymbolLoader.h"
#include "io/CanTransport.h"
#include "io/SerialTransport.h"
#include "util/AppSettings.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPalette>
#include <QSplitter>
#include <QPushButton>
#include <QStatusBar>
#include <QStyle>
#include <QTableView>
#include <QToolBar>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

namespace view {

namespace {

  // adding more entries at once asks first: each one makes the polling cycle longer
  constexpr int maxEntriesWithoutWarning = 16;
  constexpr std::size_t maxLeaves = 10000;

  // the serial ports, then the CAN interfaces ("peakcan:usb0")
  void addPorts(QComboBox* combo)
  {
    combo->addItems(io::SerialTransport::availablePorts());
    const QStringList can = io::CanTransport::availablePorts();
    if (!can.isEmpty()) {
      combo->insertSeparator(combo->count());
      combo->addItems(can);
    }
  }

  // Port selector that refreshes the available ports when opened
  class PortComboBox : public QComboBox
  {
  public:
    using QComboBox::QComboBox;
    void showPopup() override
    {
      const QString current = currentText();
      blockSignals(true);
      clear();
      addPorts(this);
      setCurrentText(current);
      blockSignals(false);
      QComboBox::showPopup();
    }
  };

  QString listFilter()
  {
    return QObject::tr("SDM monitor lists (*.sdm.json);;JSON files (*.json);;All files (*)");
  }

  // Short name of a symbol path for a button label: "g_motor.cfg.speed" -> "speed", "app::g_mode" -> "g_mode",
  // "s_buf@file.c" -> "s_buf", "buf[3]" -> "buf[3]"
  QString shortName(const QString& path, const core::SymbolDb* db)
  {
    QString p = path.trimmed();
    QString indexes;   // trailing array indexes stay
    while (p.endsWith(QChar(']'))) {
      const qsizetype open = p.lastIndexOf(QChar('['));
      if (open <= 0) {
        break;
      }
      indexes.prepend(p.mid(open));
      p.truncate(open);
    }
    QString name;
    if (db && db->findVariable(p) >= 0) {
      // a variable: without the file of a static ("s_buf@file.c") and the scope ("ns::", "func::")
      name = p.section(QChar('@'), 0, 0);
      const qsizetype scope = name.lastIndexOf(QLatin1String("::"));
      if (scope >= 0) {
        name = name.mid(scope + 2);
      }
    }
    else {
      // a member: after the last '.' outside of template arguments
      int depth = 0;
      qsizetype cut = -1;
      for (qsizetype i = 0; i < p.size(); ++i) {
        const QChar c = p.at(i);
        if (c == '<' || c == '(') ++depth;
        else if ((c == '>' || c == ')') && depth > 0) --depth;
        else if (c == '.' && depth == 0) cut = i;
      }
      name = p.mid(cut + 1);
    }
    return name + indexes;
  }

  // The current value of a row as input text of a button (empty if there is none): hex or binary as shown,
  // otherwise as shown without a format (enum names, true/false) or decimal ('a' (97) cannot be entered)
  QString buttonValue(const core::MonitorRow& r)
  {
    if (!r.loc.ok || r.value.isEmpty() || !r.spec.writable()) {
      return {};
    }
    std::vector<core::DisplayFormat> formats { core::DisplayFormat::Auto };
    if (r.spec.kind != core::ValueKind::Bytes && r.spec.kind != core::ValueKind::String) {
      if (r.format == core::DisplayFormat::Hex || r.format == core::DisplayFormat::Bin) {
        formats.insert(formats.begin(), r.format);
      }
      formats.push_back(core::DisplayFormat::Dec);
    }
    QByteArray probe;
    for (const core::DisplayFormat f : formats) {
      const QString text = core::ValueCodec::format(r.spec, r.value, f);
      if (core::ValueCodec::parse(r.spec, text, core::DisplayFormat::Auto, &probe, nullptr) && probe == r.value) {
        return text;
      }
    }
    return {};
  }

  // A new action button with the default look
  core::ActionButton newActionButton()
  {
    core::ActionButton b;
    b.icon = QStringLiteral("bolt");
    return b;
  }
}


MainWindow::MainWindow(QWidget* parent)
  : QMainWindow(parent)
{
  treeModel_    = new SymbolTreeModel(this);
  treeProxy_    = new SymbolSortProxy(this);
  treeProxy_->setSourceModel(treeModel_);
  monitorModel_ = new MonitorModel(list_, 4, this);
  controller_   = new MonitorController(monitorModel_, this);

  watcher_ = new QFileSystemWatcher(this);
  connect(watcher_, &QFileSystemWatcher::fileChanged, this, &MainWindow::onElfFileChanged);
  reloadTimer_.setSingleShot(true);
  reloadTimer_.setInterval(500);
  connect(&reloadTimer_, &QTimer::timeout, this, [this]() {
    if (!db_) {
      return;
    }
    const QString path = db_->path;
    // the linker may still be writing the new file: retry for 10 s
    if (QFileInfo::exists(path) && loadElf(path, true)) {
      reloadRetries_ = 0;
      showMessage(tr("ELF reloaded: %1").arg(QFileInfo(path).fileName()));
    }
    else if (++reloadRetries_ < 20) {
      reloadTimer_.start();
    }
    else {
      watchElf(path);   // a replaced file is no longer watched: keep watching for the next build
    }
  });

  createActions();
  createMenus();
  createToolBar();
  createCentral();
  createStatusBar();

  connect(controller_, &MonitorController::connectionChanged, this, [this](bool) { updateActions(); updateStatus(); });
  connect(controller_, &MonitorController::pollingChanged, this, [this](bool) { updateActions(); updateStatus(); });
  connect(controller_, &MonitorController::clientRespondingChanged, this, &MainWindow::updateStatus);
  connect(controller_, &MonitorController::cycleCompleted, this, [this](qint64) { updateStatus(); });
  connect(controller_, &MonitorController::statsChanged, this, &MainWindow::updateStatus);
  connect(controller_, &MonitorController::message, this, [this](const QString& m) { showMessage(m); });
  connect(monitorModel_, &MonitorModel::modified, this, [this]() { setModified(true); });
  // drops from the tree go through the same confirmation (queued: not inside the drop event)
  connect(monitorModel_, &MonitorModel::addRequested, this,
          [this](const QStringList& paths, int row) { addSymbols(paths, row); }, Qt::QueuedConnection);
  // address column width follows the longest address in the list
  connect(monitorModel_, &MonitorModel::structureChanged, this, &MainWindow::fitAddressColumn);
  connect(monitorModel_, &QAbstractItemModel::modelReset, this, &MainWindow::fitAddressColumn);
  connect(monitorModel_, &QAbstractItemModel::rowsInserted, this, &MainWindow::fitAddressColumn);
  connect(monitorModel_, &QAbstractItemModel::rowsRemoved, this, &MainWindow::fitAddressColumn);

  // session defaults from the last run
  const QJsonObject last = util::AppSettings::lastSessionSettings();
  applySessionSettings(core::ConnectionSettings::readJson(last),
                       core::ProtocolSettings::fromJson(last.value("protocol").toObject()));

  restoreGeometry(util::AppSettings::windowGeometry());
  restoreState(util::AppSettings::windowState());
  const QByteArray split = util::AppSettings::splitterState();
  if (!split.isEmpty()) {
    splitter_->restoreState(split);
  }
  const QByteArray header = util::AppSettings::monitorHeaderState();
  if (!header.isEmpty()) {
    QHeaderView* h = monitor_->horizontalHeader();
    h->restoreState(header);
    // the saved state also holds the resize modes of older versions
    h->setSectionResizeMode(QHeaderView::Interactive);
    h->setSectionResizeMode(MonitorModel::ColName, QHeaderView::Stretch);
  }
  fitAddressColumn();
  showActionButtons();   // the restored window state may show the action bar, the new list has no buttons

  updateRecentMenu();
  updateActions();
  updateStatus();
  updateTitle();
}


MainWindow::~MainWindow()
{
  controller_->closePort();
  // models refer to the database
  treeModel_->setDatabase(nullptr);
  monitorModel_->setDatabase(nullptr);
}


// ---------------------------------------------------------------------------------------------
// setup

void MainWindow::createActions()
{
  actOpenElf_ = new QAction(tr("Open &ELF..."), this);
  actOpenElf_->setShortcut(QKeySequence::Open);
  connect(actOpenElf_, &QAction::triggered, this, &MainWindow::openElfDialog);

  actReloadElf_ = new QAction(tr("&Reload ELF"), this);
  actReloadElf_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
  connect(actReloadElf_, &QAction::triggered, this, &MainWindow::reloadElf);

  actNewList_ = new QAction(tr("&New Monitor List"), this);
  actNewList_->setShortcut(QKeySequence::New);
  connect(actNewList_, &QAction::triggered, this, &MainWindow::newList);

  actOpenList_ = new QAction(tr("&Load Monitor List..."), this);
  actOpenList_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
  connect(actOpenList_, &QAction::triggered, this, &MainWindow::openListDialog);

  actSaveList_ = new QAction(tr("&Save Monitor List"), this);
  actSaveList_->setShortcut(QKeySequence::Save);
  connect(actSaveList_, &QAction::triggered, this, &MainWindow::saveList);

  actSaveListAs_ = new QAction(tr("Save Monitor List &As..."), this);
  actSaveListAs_->setShortcut(QKeySequence::SaveAs);
  connect(actSaveListAs_, &QAction::triggered, this, &MainWindow::saveListAs);

  actExit_ = new QAction(tr("E&xit"), this);
  actExit_->setShortcut(QKeySequence::Quit);
  actExit_->setMenuRole(QAction::QuitRole);
  connect(actExit_, &QAction::triggered, this, &QWidget::close);

  actConnect_ = new QAction(tr("&Connect"), this);
  actConnect_->setCheckable(true);
  actConnect_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
  connect(actConnect_, &QAction::triggered, this, &MainWindow::toggleConnect);

  actStart_ = new QAction(tr("&Start Polling"), this);
  actStart_->setCheckable(true);
  actStart_->setShortcut(QKeySequence(Qt::Key_F5));
  connect(actStart_, &QAction::triggered, this, &MainWindow::togglePolling);

  actReadOnce_ = new QAction(tr("Read &Once"), this);
  actReadOnce_->setShortcut(QKeySequence(Qt::Key_F6));
  connect(actReadOnce_, &QAction::triggered, controller_, &MonitorController::readOnce);

  actSettings_ = new QAction(tr("Se&ttings..."), this);
  actSettings_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));
  actSettings_->setMenuRole(QAction::PreferencesRole);
  connect(actSettings_, &QAction::triggered, this, &MainWindow::showSettings);

  actReadOnly_ = new QAction(tr("Read-&only (lock writes)"), this);
  actReadOnly_->setCheckable(true);
  connect(actReadOnly_, &QAction::toggled, this, &MainWindow::setReadOnly);

  actResetStats_ = new QAction(tr("Reset &Statistics"), this);
  connect(actResetStats_, &QAction::triggered, controller_, &MonitorController::resetStats);

  actActionButtons_ = new QAction(tr("Action &Buttons..."), this);
  connect(actActionButtons_, &QAction::triggered, this, [this]() { editActionButtons(-1); });

  actAddToMonitor_ = new QAction(tr("&Add to Monitor"), this);
  actAddToMonitor_->setShortcuts({ QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) });
  actAddToMonitor_->setShortcutContext(Qt::WidgetShortcut);
  actAddToMonitor_->setShortcutVisibleInContextMenu(false);   // "Add to Monitor", not "Add to Monitor Return"
  connect(actAddToMonitor_, &QAction::triggered, this, &MainWindow::addTreeSelection);

  actRemoveRows_ = new QAction(tr("&Remove"), this);
  actRemoveRows_->setShortcut(QKeySequence::Delete);
  actRemoveRows_->setShortcutContext(Qt::WidgetShortcut);
  connect(actRemoveRows_, &QAction::triggered, this, &MainWindow::removeSelectedRows);

  actCopyValue_ = new QAction(tr("&Copy"), this);
  actCopyValue_->setShortcut(QKeySequence::Copy);
  actCopyValue_->setShortcutContext(Qt::WidgetShortcut);
  connect(actCopyValue_, &QAction::triggered, this, &MainWindow::copySelectedValues);

  actAbout_ = new QAction(tr("&About SDM"), this);
  actAbout_->setMenuRole(QAction::AboutRole);
  connect(actAbout_, &QAction::triggered, this, [this]() {
    QMessageBox::about(this, tr("About SDM"),
      tr("<h3>SDM - Serial Debug Monitor %1</h3>"
         "<p>Master for the Single Wire Debug Monitor (SWDM) protocol: browse the variables of an "
         "ELF file and monitor or change them on the target over a serial line or CAN.</p>"
         "<p>Developed and created by Marco Paland.</p>"
         "<p>License: GNU General Public License v3 or later.</p>"
         "<p>Uses Qt %2, libdwarf and libelf (LGPL).</p>")
        .arg(QApplication::applicationVersion(), QString::fromLatin1(qVersion())));
  });

  actAboutQt_ = new QAction(tr("About &Qt"), this);
  actAboutQt_->setMenuRole(QAction::AboutQtRole);
  connect(actAboutQt_, &QAction::triggered, qApp, &QApplication::aboutQt);
}


void MainWindow::createMenus()
{
  QMenu* file = menuBar()->addMenu(tr("&File"));
  file->addAction(actOpenElf_);
  file->addAction(actReloadElf_);
  file->addSeparator();
  file->addAction(actNewList_);
  file->addAction(actOpenList_);
  recentMenu_ = file->addMenu(tr("Recent Monitor &Lists"));
  file->addAction(actSaveList_);
  file->addAction(actSaveListAs_);
  file->addSeparator();
  file->addAction(actExit_);

  QMenu* target = menuBar()->addMenu(tr("&Target"));
  target->addAction(actConnect_);
  target->addAction(actStart_);
  target->addAction(actReadOnce_);
  target->addSeparator();
  target->addAction(actReadOnly_);
  target->addAction(actResetStats_);
  target->addSeparator();
  target->addAction(actActionButtons_);
  target->addAction(actSettings_);

  QMenu* help = menuBar()->addMenu(tr("&Help"));
  help->addAction(actAbout_);
  help->addAction(actAboutQt_);
}


void MainWindow::createToolBar()
{
  QToolBar* tb = addToolBar(tr("Main"));
  tb->setObjectName(QStringLiteral("mainToolBar"));
  tb->setToolButtonStyle(Qt::ToolButtonTextOnly);
  tb->addAction(actOpenElf_);
  tb->addSeparator();

  tb->addWidget(new QLabel(tr(" Port: "), tb));
  portCombo_ = new PortComboBox(tb);
  portCombo_->setEditable(true);
  portCombo_->setMinimumContentsLength(12);
  addPorts(portCombo_);
  portCombo_->setToolTip(tr("Serial port (COM5, ttyUSB0 ...) or CAN interface as plugin:interface (peakcan:usb0 ...)"));
  connect(portCombo_, &QComboBox::currentTextChanged, this, [this](const QString& text) {
    const core::ConnectionSettings c = MonitorController::withPort(controller_->connectionSettings(), text);
    if (c == controller_->connectionSettings()) {
      return;
    }
    controller_->setConnectionSettings(c);
    setModified(true);
    updateStatus();
  });
  tb->addWidget(portCombo_);
  tb->addAction(actConnect_);
  tb->addSeparator();
  tb->addAction(actStart_);
  tb->addAction(actReadOnce_);
  tb->addSeparator();
  tb->addAction(actSettings_);

  // action buttons of the monitor list, next to the main toolbar
  actionBar_ = new ActionBar(this);
  addToolBar(actionBar_);
  connect(actionBar_, &ActionBar::triggered, this, &MainWindow::triggerActionButton);
  connect(actionBar_, &ActionBar::editRequested, this, [this](int index) { editActionButtons(index); });
  connect(actionBar_, &ActionBar::removeRequested, this, &MainWindow::removeActionButton);
  connect(actionBar_, &ActionBar::addRequested, this, [this]() {
    const core::ActionButton b = newActionButton();
    editActionButtons(-1, &b);
  });
}


void MainWindow::createCentral()
{
  // --- symbol tree ---
  auto* left = new QWidget(this);
  filter_ = new QLineEdit(left);
  filter_->setPlaceholderText(tr("Filter symbols..."));
  filter_->setClearButtonEnabled(true);
  connect(filter_, &QLineEdit::textChanged, treeProxy_, &SymbolSortProxy::setFilterText);

  sortMode_ = new QComboBox(left);
  sortMode_->addItem(tr("Sort: Name"));
  sortMode_->addItem(tr("Sort: Address"));
  connect(sortMode_, &QComboBox::currentIndexChanged, this, [this](int i) {
    treeProxy_->setSortMode(i == 1 ? SymbolSortProxy::SortMode::Address : SymbolSortProxy::SortMode::Name);
  });

  tree_ = new QTreeView(left);
  tree_->setModel(treeProxy_);
  tree_->setUniformRowHeights(true);
  tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  tree_->setDragEnabled(true);
  tree_->setDragDropMode(QAbstractItemView::DragOnly);
  tree_->setContextMenuPolicy(Qt::CustomContextMenu);
  tree_->setSortingEnabled(false);
  tree_->header()->setStretchLastSection(false);
  tree_->header()->setSectionResizeMode(SymbolTreeModel::ColName, QHeaderView::Stretch);
  tree_->header()->setSectionResizeMode(SymbolTreeModel::ColAddress, QHeaderView::ResizeToContents);
  tree_->header()->setSectionResizeMode(SymbolTreeModel::ColType, QHeaderView::Interactive);
  tree_->header()->setSectionResizeMode(SymbolTreeModel::ColSize, QHeaderView::ResizeToContents);
  tree_->addAction(actAddToMonitor_);
  treeProxy_->setSortMode(SymbolSortProxy::SortMode::Name);
  connect(tree_, &QTreeView::clicked, this, &MainWindow::onTreeClicked);
  connect(tree_, &QTreeView::doubleClicked, this, [this](const QModelIndex& idx) { addFromTree({ idx }); });
  connect(tree_, &QTreeView::customContextMenuRequested, this, &MainWindow::treeContextMenu);

  auto* filterRow = new QHBoxLayout;
  filterRow->setContentsMargins(0, 0, 0, 0);
  filterRow->addWidget(filter_, 1);
  filterRow->addWidget(sortMode_);
  auto* leftLayout = new QVBoxLayout(left);
  leftLayout->setContentsMargins(0, 0, 0, 0);
  leftLayout->addLayout(filterRow);
  leftLayout->addWidget(tree_, 1);

  // --- monitor list ---
  monitor_ = new QTableView(this);
  monitor_->setModel(monitorModel_);
  monitor_->setItemDelegate(new MonitorDelegate(monitor_));
  monitor_->setSelectionBehavior(QAbstractItemView::SelectRows);
  monitor_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  monitor_->setDragEnabled(true);
  monitor_->setAcceptDrops(true);
  monitor_->setDropIndicatorShown(true);
  monitor_->setDragDropMode(QAbstractItemView::DragDrop);
  monitor_->setDefaultDropAction(Qt::MoveAction);
  monitor_->setDragDropOverwriteMode(false);
  monitor_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                            QAbstractItemView::SelectedClicked);
  monitor_->setContextMenuPolicy(Qt::CustomContextMenu);
  monitor_->setWordWrap(false);
  monitor_->verticalHeader()->setDefaultSectionSize(monitor_->fontMetrics().height() + 6);
  monitor_->verticalHeader()->setSectionsClickable(false);
  QHeaderView* h = monitor_->horizontalHeader();
  h->setSectionResizeMode(QHeaderView::Interactive);
  h->setStretchLastSection(false);
  h->setSectionResizeMode(MonitorModel::ColName, QHeaderView::Stretch);
  h->resizeSection(MonitorModel::ColType, 130);
  h->resizeSection(MonitorModel::ColSize, 50);
  h->resizeSection(MonitorModel::ColFormat, 60);
  h->resizeSection(MonitorModel::ColValue, 140);
  h->resizeSection(MonitorModel::ColStatus, 60);
  monitor_->addAction(actRemoveRows_);
  monitor_->addAction(actCopyValue_);
  connect(monitor_, &QTableView::customContextMenuRequested, this, &MainWindow::monitorContextMenu);

  splitter_ = new QSplitter(Qt::Horizontal, this);
  splitter_->addWidget(left);
  splitter_->addWidget(monitor_);
  splitter_->setStretchFactor(0, 2);
  splitter_->setStretchFactor(1, 3);
  setCentralWidget(splitter_);
  resize(1300, 760);
}


void MainWindow::createStatusBar()
{
  lblPort_   = new QLabel(this);
  lblLink_   = new QLabel(this);
  lblCycle_  = new QLabel(this);
  lblErrors_ = new QLabel(this);
  lblElf_    = new QLabel(this);
  for (QLabel* l : { lblElf_, lblPort_, lblLink_, lblCycle_, lblErrors_ }) {
    l->setContentsMargins(4, 0, 6, 0);   // keep the text off the separator lines
    statusBar()->addPermanentWidget(l);
  }
}


// ---------------------------------------------------------------------------------------------
// ELF

void MainWindow::openElfDialog()
{
  QString dir = db_ ? QFileInfo(db_->path).absolutePath() : util::AppSettings::lastDirectory();
  const QString path = QFileDialog::getOpenFileName(this, tr("Open ELF File"), dir,
                                                    tr("ELF files (*.elf *.axf *.out *.o);;All files (*)"));
  if (path.isEmpty()) {
    return;
  }
  util::AppSettings::setLastDirectory(QFileInfo(path).absolutePath());
  if (loadElf(path) && !listPath_.isEmpty()) {
    setModified(true);   // the list now refers to another ELF
  }
}


bool MainWindow::loadElf(const QString& path, bool reload)
{
  auto db = std::make_unique<core::SymbolDb>();
  QString error;
  QApplication::setOverrideCursor(Qt::WaitCursor);
  const bool ok = core::SymbolLoader::load(QFileInfo(path).absoluteFilePath(), *db, &error);
  QApplication::restoreOverrideCursor();
  if (!ok) {
    if (reload) {
      showMessage(tr("ELF reload failed: %1").arg(error));
    }
    else {
      QMessageBox::warning(this, tr("Open ELF"), error);
    }
    return false;
  }

  // keep the tree position on reload
  const QString currentPath = tree_->currentIndex().isValid()
                            ? tree_->currentIndex().data(SymbolTreeModel::PathRole).toString() : QString();
  treeModel_->setDatabase(db.get());
  monitorModel_->setDatabase(db.get());
  db_ = std::move(db);
  treeProxy_->sort(0);

  if (!currentPath.isEmpty()) {
    for (int r = 0; r < treeProxy_->rowCount(); ++r) {
      const QModelIndex idx = treeProxy_->index(r, 0);
      if (idx.data(SymbolTreeModel::PathRole).toString() == currentPath) {
        tree_->setCurrentIndex(idx);
        tree_->scrollTo(idx);
        break;
      }
    }
  }

  watchElf(db_->path);
  if (!reload) {
    showMessage(tr("Loaded %1: %2 variables").arg(QFileInfo(path).fileName()).arg(db_->variables.size()));
    if (!db_->warnings.isEmpty()) {
      QMessageBox::information(this, tr("Open ELF"), db_->warnings.join(QChar('\n')));
    }
  }
  updateActions();
  updateStatus();
  updateTitle();
  return true;
}


void MainWindow::reloadElf()
{
  if (!db_) {
    return;
  }
  const QString path = db_->path;   // a copy: loadElf() replaces db_
  if (loadElf(path, true)) {
    showMessage(tr("ELF reloaded"));
  }
}


void MainWindow::watchElf(const QString& path)
{
  const QStringList watched = watcher_->files();
  if (!watched.isEmpty()) {
    watcher_->removePaths(watched);
  }
  if (!path.isEmpty() && QFileInfo::exists(path)) {
    watcher_->addPath(path);
  }
}


void MainWindow::onElfFileChanged(const QString& path)
{
  // the file may be replaced (new inode): watch it again after the reload
  if (db_ && path == db_->path) {
    reloadRetries_ = 0;
    reloadTimer_.start();
  }
}


// ---------------------------------------------------------------------------------------------
// monitor list documents

void MainWindow::newList()
{
  if (!maybeSave()) {
    return;
  }
  list_.rows.clear();
  list_.readOnly = false;
  const core::ConnectionSettings connection = controller_->connectionSettings();
  const core::ProtocolSettings protocol = controller_->protocolSettings();
  doc_ = core::MonitorDocument {};
  doc_.connection = connection;
  doc_.protocol   = protocol;
  listPath_.clear();
  actReadOnly_->setChecked(false);
  monitorModel_->resetAll();
  showActionButtons();
  setModified(false);
  updateTitle();
}


void MainWindow::openListDialog()
{
  if (!maybeSave()) {
    return;
  }
  const QString dir = listPath_.isEmpty() ? util::AppSettings::lastDirectory() : QFileInfo(listPath_).absolutePath();
  const QString path = QFileDialog::getOpenFileName(this, tr("Load Monitor List"), dir, listFilter());
  if (!path.isEmpty()) {
    util::AppSettings::setLastDirectory(QFileInfo(path).absolutePath());
    loadList(path);
  }
}


bool MainWindow::loadList(const QString& path)
{
  core::MonitorDocument doc;
  QString error;
  QString warning;
  if (!core::MonitorFile::load(path, doc, &error, &warning)) {
    QMessageBox::warning(this, tr("Load Monitor List"), tr("%1\n\n%2").arg(QDir::toNativeSeparators(path), error));
    util::AppSettings::removeRecentList(path);
    updateRecentMenu();
    return false;
  }
  doc_      = doc;
  listPath_ = QFileInfo(path).absoluteFilePath();
  applySessionSettings(doc.connection, doc.protocol);

  // load the ELF of the list if it differs from the current one, before the rows are replaced:
  // loadElf() may show a message box, the views must not see rows the model has not announced
  if (!doc.elfPath.isEmpty() && (!db_ || QFileInfo(db_->path) != QFileInfo(doc.elfPath))) {
    if (QFileInfo::exists(doc.elfPath)) {
      loadElf(doc.elfPath);
    }
    else {
      showMessage(tr("ELF file of the list not found: %1").arg(QDir::toNativeSeparators(doc.elfPath)), 10000);
    }
  }

  list_.rows.clear();
  for (const core::MonitorItem& it : doc.items) {
    core::MonitorRow row;
    row.path   = it.symbol;
    row.format = it.format;
    row.extra  = it.extra;
    list_.rows.push_back(std::move(row));
  }
  list_.readOnly = doc.readOnly;
  monitorModel_->resetAll();
  actReadOnly_->setChecked(doc.readOnly);
  showActionButtons();

  util::AppSettings::addRecentList(listPath_);
  updateRecentMenu();
  setModified(false);
  updateTitle();
  if (!warning.isEmpty()) {
    showMessage(warning, 10000);
  }
  return true;
}


bool MainWindow::saveList()
{
  if (listPath_.isEmpty()) {
    return saveListAs();
  }
  return writeList(listPath_);
}


bool MainWindow::saveListAs()
{
  QString suggestion = listPath_;
  if (suggestion.isEmpty()) {
    const QString dir = db_ ? QFileInfo(db_->path).absolutePath() : util::AppSettings::lastDirectory();
    const QString base = db_ ? QFileInfo(db_->path).completeBaseName() : QStringLiteral("monitor");
    suggestion = QDir(dir).filePath(base + QString::fromLatin1(core::MonitorFile::extension));
  }
  QString path = QFileDialog::getSaveFileName(this, tr("Save Monitor List"), suggestion, listFilter());
  if (path.isEmpty()) {
    return false;
  }
  if (!path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
    path += QString::fromLatin1(core::MonitorFile::extension);
  }
  util::AppSettings::setLastDirectory(QFileInfo(path).absolutePath());
  return writeList(path);
}


bool MainWindow::writeList(const QString& path)
{
  doc_.elfPath  = db_ ? db_->path : doc_.elfPath;
  doc_.connection = controller_->connectionSettings();
  doc_.protocol   = controller_->protocolSettings();
  doc_.readOnly = list_.readOnly;
  doc_.items.clear();
  for (const core::MonitorRow& r : list_.rows) {
    doc_.items.push_back(core::MonitorItem { r.path, r.format, r.extra });
  }
  QString error;
  if (!core::MonitorFile::save(path, doc_, &error)) {
    QMessageBox::warning(this, tr("Save Monitor List"), tr("%1\n\n%2").arg(QDir::toNativeSeparators(path), error));
    return false;
  }
  listPath_ = QFileInfo(path).absoluteFilePath();
  util::AppSettings::addRecentList(listPath_);
  updateRecentMenu();
  setModified(false);
  updateTitle();
  showMessage(tr("Saved %1").arg(QFileInfo(path).fileName()));
  return true;
}


bool MainWindow::maybeSave()
{
  if (!modified_ || (list_.rows.empty() && doc_.actions.empty())) {
    return true;
  }
  const auto ret = QMessageBox::warning(this, tr("SDM"),
                                        tr("The monitor list has been modified.\nDo you want to save your changes?"),
                                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
  if (ret == QMessageBox::Save) {
    return saveList();
  }
  return ret == QMessageBox::Discard;
}


void MainWindow::updateRecentMenu()
{
  recentMenu_->clear();
  const QStringList recent = util::AppSettings::recentLists();
  for (const QString& p : recent) {
    QAction* a = recentMenu_->addAction(QDir::toNativeSeparators(p));
    connect(a, &QAction::triggered, this, [this, p]() {
      if (maybeSave()) {
        loadList(p);
      }
    });
  }
  recentMenu_->setEnabled(!recent.isEmpty());
}


void MainWindow::setModified(bool modified)
{
  modified_ = modified;
  setWindowModified(modified);
}


void MainWindow::updateTitle()
{
  QString title = QStringLiteral("SDM - Serial Debug Monitor");
  if (!listPath_.isEmpty()) {
    title = QFileInfo(listPath_).fileName() + QStringLiteral("[*] - ") + title;
  }
  else {
    title = QStringLiteral("[*]") + title;
  }
  setWindowTitle(title);
  setWindowModified(modified_);
}


void MainWindow::openPath(const QString& path)
{
  if (path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
    loadList(path);
  }
  else {
    loadElf(path);
  }
}


void MainWindow::closeEvent(QCloseEvent* event)
{
  if (!maybeSave()) {
    event->ignore();
    return;
  }
  controller_->closePort();
  util::AppSettings::setWindowGeometry(saveGeometry());
  util::AppSettings::setWindowState(saveState());
  util::AppSettings::setSplitterState(splitter_->saveState());
  util::AppSettings::setMonitorHeaderState(monitor_->horizontalHeader()->saveState());
  QJsonObject session { { "protocol", controller_->protocolSettings().toJson() } };
  controller_->connectionSettings().writeJson(session);
  util::AppSettings::setLastSessionSettings(session);
  event->accept();
}


// ---------------------------------------------------------------------------------------------
// target

void MainWindow::toggleConnect(bool on)
{
  if (on) {
    QString error;
    if (!controller_->openPort(&error)) {
      QMessageBox::warning(this, tr("Connect"), error);
    }
  }
  else {
    controller_->closePort();
  }
  updateActions();
  updateStatus();
}


void MainWindow::togglePolling(bool on)
{
  if (on) {
    controller_->startPolling();
  }
  else {
    controller_->stopPolling();
  }
  updateActions();
  updateStatus();
}


void MainWindow::showSettings()
{
  SettingsDialog dlg(controller_->connectionSettings(), controller_->protocolSettings(), this);
  if (dlg.exec() != QDialog::Accepted) {
    return;
  }
  const auto c = dlg.connectionSettings();
  const auto p = dlg.protocolSettings();
  if (!(c == controller_->connectionSettings()) || !(p == controller_->protocolSettings())) {
    applySessionSettings(c, p);
    setModified(true);
  }
}


void MainWindow::applySessionSettings(const core::ConnectionSettings& c, const core::ProtocolSettings& p)
{
  controller_->setConnectionSettings(c);
  controller_->setProtocolSettings(p);
  portCombo_->blockSignals(true);
  portCombo_->setCurrentText(c.portName());
  portCombo_->blockSignals(false);
  updateStatus();
}


void MainWindow::setReadOnly(bool on)
{
  if (list_.readOnly == on) {
    return;
  }
  list_.readOnly = on;
  // toggle to refresh the editability of the value column
  monitorModel_->setWriteEnabled(false);
  monitorModel_->setWriteEnabled(controller_->isConnected());
  refreshActionBar();
  setModified(true);
}


// ---------------------------------------------------------------------------------------------
// action buttons

void MainWindow::editActionButtons(int current, const core::ActionButton* add)
{
  std::vector<core::ActionButton> buttons = doc_.actions;
  if (add || buttons.empty()) {
    buttons.push_back(add ? *add : newActionButton());
    current = static_cast<int>(buttons.size()) - 1;
  }
  ActionButtonsDialog dlg(std::move(buttons), db_.get(), current, this);
  if (dlg.exec() != QDialog::Accepted || dlg.buttons() == doc_.actions) {
    return;
  }
  doc_.actions = dlg.buttons();
  showActionButtons();
  setModified(true);
}


void MainWindow::configureAsButton(const QString& path, const QString& value)
{
  core::ActionButton b = newActionButton();
  b.target = path;
  b.label  = shortName(path, db_.get());
  b.value  = value;
  editActionButtons(-1, &b);
}


void MainWindow::triggerActionButton(int index)
{
  if (index < 0 || index >= static_cast<int>(doc_.actions.size())) {
    return;
  }
  QString error;
  if (!controller_->writeAction(doc_.actions[static_cast<std::size_t>(index)], &error)) {
    showMessage(tr("Write failed: %1").arg(error));
  }
}


void MainWindow::removeActionButton(int index)
{
  if (index < 0 || index >= static_cast<int>(doc_.actions.size())) {
    return;
  }
  const QString name = doc_.actions[static_cast<std::size_t>(index)].text();
  if (QMessageBox::question(this, tr("Remove Action Button"), tr("Remove the action button \"%1\"?").arg(name)) !=
      QMessageBox::Yes) {
    return;
  }
  doc_.actions.erase(doc_.actions.begin() + index);
  showActionButtons();
  setModified(true);
}


void MainWindow::showActionButtons()
{
  actionBar_->setButtons(doc_.actions);
  refreshActionBar();
}


void MainWindow::refreshActionBar()
{
  QString reason;
  if (list_.readOnly) {
    reason = tr("the monitor list is read-only");
  }
  else if (!controller_->isConnected()) {
    reason = tr("not connected");
  }
  actionBar_->refresh(db_.get(), reason);
}


// ---------------------------------------------------------------------------------------------
// tree / monitor interaction

void MainWindow::onTreeClicked(const QModelIndex& proxyIndex)
{
  const QString path = proxyIndex.data(SymbolTreeModel::PathRole).toString();
  const std::vector<int> rows = monitorModel_->rowsForPath(path);
  if (rows.empty()) {
    return;
  }
  QItemSelection sel;
  for (int r : rows) {
    sel.select(monitorModel_->index(r, 0), monitorModel_->index(r, MonitorModel::ColumnCount - 1));
  }
  monitor_->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect);
  monitor_->selectionModel()->setCurrentIndex(monitorModel_->index(rows.front(), 0), QItemSelectionModel::NoUpdate);
  monitor_->scrollTo(monitorModel_->index(rows.front(), 0));
}


void MainWindow::addTreeSelection()
{
  addFromTree(tree_->selectionModel()->selectedRows(0));
}


void MainWindow::addFromTree(const QModelIndexList& proxyIndexes)
{
  if (!db_) {
    return;
  }
  QStringList paths;
  for (const QModelIndex& pi : proxyIndexes) {
    const QModelIndex src = treeProxy_->mapToSource(pi.sibling(pi.row(), 0));
    paths << treeModel_->leafPaths(src, maxLeaves);
  }
  if (addSymbols(paths) == 0 && !proxyIndexes.isEmpty()) {
    onTreeClicked(proxyIndexes.front());   // already in the list: select the existing rows
  }
}


int MainWindow::addSymbols(QStringList paths, int row)
{
  paths.removeDuplicates();
  paths.erase(std::remove_if(paths.begin(), paths.end(),
                             [this](const QString& p) { return list_.indexOf(p) >= 0; }),
              paths.end());
  if (paths.isEmpty()) {
    return 0;
  }

  if (paths.size() > maxEntriesWithoutWarning) {
    // estimated polling cycle before and after, with the current protocol settings
    core::MonitorList after;
    for (const core::MonitorRow& r : list_.rows) {
      after.add(r.path);
    }
    const core::ProtocolSettings& protocol = controller_->protocolSettings();
    const core::ConnectionSettings& connection = controller_->connectionSettings();
    const std::uint64_t nowMs = core::ReadPlanner::cycleTimeMs(core::ReadPlanner::plan(list_, protocol), connection);
    for (const QString& p : paths) {
      after.add(p);
    }
    after.resolveAll(db_.get());
    const std::uint64_t newMs = core::ReadPlanner::cycleTimeMs(core::ReadPlanner::plan(after, protocol), connection);
    const QString rate = connection.isCan() ? (connection.can.bitrate > 0 ? tr("%1 kbit/s").arg(connection.can.bitrate / 1000)
                                                                          : tr("the CAN bitrate"))
                                            : tr("%1 Bd").arg(connection.serial.baud);

    auto seconds = [](std::uint64_t ms) { return QString::number(static_cast<double>(ms) / 1000.0, 'f', 1); };
    QMessageBox box(QMessageBox::Warning, tr("Add to Monitor"),
                    tr("Add %1 variables to the monitor list?").arg(paths.size()),
                    QMessageBox::Yes | QMessageBox::Cancel, this);
    box.setInformativeText(tr("One polling cycle will take about %1 s at %2 (now %3 s), "
                              "so every value is updated only that often.")
                             .arg(seconds(newMs), rate, seconds(nowMs)));
    box.button(QMessageBox::Yes)->setText(tr("Add"));
    box.setDefaultButton(QMessageBox::Yes);
    if (box.exec() != QMessageBox::Yes) {
      return 0;
    }
  }

  const int before = monitorModel_->rowCount();
  const int insertAt = row < 0 || row > before ? before : row;
  const int added = monitorModel_->addPaths(paths, insertAt);
  if (added > 0) {
    monitor_->selectionModel()->select(
      QItemSelection(monitorModel_->index(insertAt, 0),
                     monitorModel_->index(insertAt + added - 1, MonitorModel::ColumnCount - 1)),
      QItemSelectionModel::ClearAndSelect);
    monitor_->scrollTo(monitorModel_->index(insertAt + added - 1, 0));
  }
  return added;
}


void MainWindow::removeSelectedRows()
{
  std::vector<int> rows;
  for (const QModelIndex& i : monitor_->selectionModel()->selectedRows()) {
    rows.push_back(i.row());
  }
  monitorModel_->removeRowsList(rows);
}


void MainWindow::setSelectedFormat(core::DisplayFormat f)
{
  for (const QModelIndex& i : monitor_->selectionModel()->selectedRows()) {
    monitorModel_->setFormat(i.row(), f);
  }
}


void MainWindow::copySelectedValues()
{
  QStringList lines;
  for (const QModelIndex& i : monitor_->selectionModel()->selectedRows()) {
    const core::MonitorRow& r = list_.rows[static_cast<std::size_t>(i.row())];
    lines << r.path + QChar('\t') + r.valueText();
  }
  if (!lines.isEmpty()) {
    QApplication::clipboard()->setText(lines.join(QChar('\n')));
  }
}


void MainWindow::treeContextMenu(const QPoint& pos)
{
  const QModelIndex idx = tree_->indexAt(pos);
  if (!idx.isValid()) {
    return;
  }
  QMenu menu(this);
  menu.addAction(actAddToMonitor_);
  // a button needs a single writable value: a scalar or a char array, not a struct, an array or a bitfield
  const QString path = idx.data(SymbolTreeModel::PathRole).toString();
  bool writable = false;
  if (db_ && !path.isEmpty()) {
    const core::Location loc = db_->resolve(path);
    writable = loc.ok && loc.bitSize == 0U && (db_->isScalar(loc.type) || db_->isCharArray(loc.type));
  }
  QAction* asButton = menu.addAction(tr("Configure as &Button..."));
  asButton->setEnabled(writable);
  connect(asButton, &QAction::triggered, this, [this, path]() { configureAsButton(path, QString()); });
  QAction* copyPath = menu.addAction(tr("Copy Path"));
  connect(copyPath, &QAction::triggered, this, [idx]() {
    QApplication::clipboard()->setText(idx.data(SymbolTreeModel::PathRole).toString());
  });
  menu.exec(tree_->viewport()->mapToGlobal(pos));
}


void MainWindow::monitorContextMenu(const QPoint& pos)
{
  QMenu menu(this);
  const bool hasSelection = monitor_->selectionModel()->hasSelection();
  QMenu* fmt = menu.addMenu(tr("Format"));
  fmt->setEnabled(hasSelection);
  for (const QString& name : core::displayFormatNames()) {
    QAction* a = fmt->addAction(name);
    const core::DisplayFormat f = core::displayFormatFromName(name);
    connect(a, &QAction::triggered, this, [this, f]() { setSelectedFormat(f); });
  }
  menu.addAction(actCopyValue_);
  // a button for a single row, prefilled with its current value
  const QModelIndexList selected = monitor_->selectionModel()->selectedRows();
  const int row = selected.size() == 1 ? selected.first().row() : -1;
  QAction* asButton = menu.addAction(tr("Configure as &Button..."));
  asButton->setEnabled(false);
  if (row >= 0 && row < static_cast<int>(list_.rows.size())) {
    const core::MonitorRow& r = list_.rows[static_cast<std::size_t>(row)];
    asButton->setEnabled(r.loc.ok && r.spec.writable());
    const QString value = buttonValue(r);
    const QString path  = r.path;
    connect(asButton, &QAction::triggered, this, [this, path, value]() { configureAsButton(path, value); });
  }
  menu.addSeparator();
  menu.addAction(actReadOnce_);
  menu.addSeparator();
  menu.addAction(actRemoveRows_);
  actRemoveRows_->setEnabled(hasSelection);
  actCopyValue_->setEnabled(hasSelection);
  menu.exec(monitor_->viewport()->mapToGlobal(pos));
  actRemoveRows_->setEnabled(true);
  actCopyValue_->setEnabled(true);
}


// ---------------------------------------------------------------------------------------------
// state display

void MainWindow::updateActions()
{
  const bool connected = controller_->isConnected();
  const bool polling   = controller_->isPolling();
  actConnect_->setChecked(connected);
  actConnect_->setText(connected ? tr("Dis&connect") : tr("&Connect"));
  actStart_->setChecked(polling);
  actStart_->setText(polling ? tr("&Stop Polling") : tr("&Start Polling"));
  actReloadElf_->setEnabled(db_ != nullptr);
  portCombo_->setEnabled(!connected);
  monitorModel_->setWriteEnabled(connected);
  refreshActionBar();
}


QString MainWindow::portSummary() const
{
  const core::ConnectionSettings& c = controller_->connectionSettings();
  if (c.isCan()) {
    const QString rate = c.can.bitrate > 0 ? tr("%1 kbit/s").arg(c.can.bitrate / 1000) : tr("default bitrate");
    const QString ids  = c.can.idsValid() ? tr("%1 → %2").arg(core::CanSettings::idText(c.can.requestId),
                                                              core::CanSettings::idText(c.can.responseId))
                                          : tr("no IDs");
    return tr("%1 %2 %3").arg(c.can.port(), rate, ids);
  }
  const core::SerialSettings& s = c.serial;
  return tr("%1 %2 Bd %3-wire").arg(s.port.isEmpty() ? tr("(no port)") : s.port).arg(s.baud).arg(s.wires);
}


void MainWindow::updateStatus()
{
  lblPort_->setText(portSummary());
  // connection state: red = port closed, yellow = port open but the client does not answer,
  // green = the client answers. Shades readable on light and dark themes.
  const bool dark = QGuiApplication::palette().color(QPalette::Base).lightness() < 128;
  const bool connected = controller_->isConnected() || controller_->isPolling();
  QColor linkColor;
  if (!connected) {
    lblLink_->setText(tr("disconnected"));
    linkColor = dark ? QColor(0xEF5350) : QColor(0xC62828);
  }
  else if (!controller_->isClientResponding()) {
    lblLink_->setText(tr("no answer"));
    linkColor = dark ? QColor(0xFFCA28) : QColor(0xB28704);
  }
  else {
    lblLink_->setText(controller_->isPolling() ? tr("polling") : tr("connected"));
    linkColor = dark ? QColor(0x66BB6A) : QColor(0x2E7D32);
  }
  QPalette pal = lblLink_->palette();
  pal.setColor(QPalette::WindowText, linkColor);
  lblLink_->setPalette(pal);
  const qint64 cycle = controller_->lastCycleMs();
  lblCycle_->setText(cycle > 0 ? tr("cycle %1 s (%2 req)").arg(cycle / 1000.0, 0, 'f', 2).arg(controller_->blockCount())
                               : tr("%1 req/cycle").arg(controller_->blockCount()));
  const auto& st = controller_->stats();
  lblErrors_->setText(tr("crc %1 | timeouts %2 | echo %3 | sync %4")
                        .arg(st.crcErrors).arg(st.timeouts).arg(st.echoErrors).arg(st.syncErrors));
  if (db_) {
    lblElf_->setText(tr("%1, %2-bit %3-endian")
                       .arg(db_->machineName).arg(db_->elfClass)
                       .arg(db_->endian == util::Endian::Little ? tr("little") : tr("big")));
    lblElf_->setToolTip(QDir::toNativeSeparators(db_->path));
  }
  else {
    lblElf_->setText(tr("no ELF"));
    lblElf_->setToolTip({});
  }
}


void MainWindow::showMessage(const QString& text, int ms)
{
  statusBar()->showMessage(text, ms);
}

void MainWindow::fitAddressColumn()
{
  // width of the longest address text (bitfields add ".n") in the column font, plus the cell padding
  const int col = MonitorModel::ColAddress;
  QFont font = monitor_->font();
  int textWidth = 0;
  for (int r = 0; r < monitorModel_->rowCount(); ++r) {
    const QModelIndex idx = monitorModel_->index(r, col);
    const QVariant f = idx.data(Qt::FontRole);
    if (f.canConvert<QFont>()) {
      font = f.value<QFont>().resolve(monitor_->font());
    }
    textWidth = std::max(textWidth, QFontMetrics(font, monitor_).horizontalAdvance(idx.data(Qt::DisplayRole).toString()));
  }
  const int padding = 2 * (monitor_->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, monitor_) + 1) + 12;
  QHeaderView* h = monitor_->horizontalHeader();
  h->resizeSection(col, std::max(textWidth + padding, h->sectionSizeHint(col)));
}

} // namespace view
