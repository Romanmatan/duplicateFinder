#include "mainwindow.h"
#include "resultdialog.h"
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QFileDialog>
#include <QStorageInfo>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QCloseEvent>
#include <QDebug>
#include <QApplication>
#include <QScreen>
#include <QMenu>
#include <QAction>
#include <QStyleFactory>
#include <QPalette>
#include <QTimer>
#include <QThreadPool>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFutureWatcher>
#include <QFile>
#include <QProcess>

static QString settingsFilePath()
{
    return QCoreApplication::applicationDirPath() + "/settings.ini";
}

static QString resultsFilePath()
{
    return QCoreApplication::applicationDirPath() + "/lastresults.json";
}

struct GroupColorSet {
    QColor openedBg, openedFg;
    QColor markedBg, markedFg;
    QColor attentionBg, attentionFg;
    QColor defaultFg;
};

static GroupColorSet getGroupColors()
{
    QString theme = QSettings(settingsFilePath(), QSettings::IniFormat).value("theme/mode", "dark").toString();
    bool dark = (theme == "dark");
    GroupColorSet c;
    c.openedBg = dark ? QColor(30, 80, 30) : QColor(200, 230, 200);
    c.openedFg = dark ? QColor(180, 240, 180) : QColor(20, 60, 20);
    c.markedBg = dark ? QColor(80, 30, 90) : QColor(200, 180, 210);
    c.markedFg = dark ? QColor(220, 170, 240) : QColor(60, 10, 70);
    c.attentionBg = dark ? QColor(200, 150, 0) : QColor(255, 200, 50);
    c.attentionFg = dark ? QColor(255, 230, 100) : QColor(100, 70, 0);
    c.defaultFg = dark ? Qt::white : Qt::black;
    return c;
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_scannerThread(nullptr), m_scanner(nullptr), m_scanInProgress(false)
{
    setupUi();
    refreshDrives();

    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    int savedGroupCount = settings.value("results/groupCount", 0).toInt();
    if (savedGroupCount > 0) {
        m_loadLastBtn->setVisible(true);
    } else {
        m_loadLastBtn->setVisible(false);
    }

    QStringList savedDirs = settings.value("selection/directories").toStringList();
    QStringList savedDrives = settings.value("selection/drives").toStringList();
    m_lastSelectedBtn->setVisible(!savedDirs.isEmpty() || !savedDrives.isEmpty());
}

MainWindow::~MainWindow()
{
    if (m_scanner && m_scanner->isRunning()) {
        m_scanner->cancel();
    }
    if (m_scannerThread && m_scannerThread->isRunning()) {
        m_scannerThread->quit();
        m_scannerThread->wait(3000);
    }
    QThreadPool::globalInstance()->waitForDone();
}

void MainWindow::setupUi()
{
    setWindowTitle(tr("Duplicate File Finder"));
    resize(1024, 700);
    move(QApplication::screenAt(pos())->geometry().center() - rect().center());

    m_stackedWidget = new QStackedWidget(this);
    setCentralWidget(m_stackedWidget);

    setupPage1();
    setupPage2();

    m_stackedWidget->addWidget(m_page1);
    m_stackedWidget->addWidget(m_page2);
    m_stackedWidget->setCurrentIndex(0);
}

void MainWindow::setupPage1()
{
    m_page1 = new QWidget();
    QVBoxLayout *mainLayout = new QVBoxLayout(m_page1);

    QLabel *driveLabel = new QLabel(tr("System Drives:"), this);
    m_driveTable = new QTableWidget();
    m_driveTable->setColumnCount(4);
    m_driveTable->setHorizontalHeaderLabels({tr("Drive"), tr("Total Space"), tr("Free Space"), tr("Free %")});
    m_driveTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_driveTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_driveTable->setSelectionMode(QAbstractItemView::MultiSelection);
    m_driveTable->verticalHeader()->setVisible(false);
    m_driveTable->setAlternatingRowColors(true);
    m_driveTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_driveTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_driveTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_driveTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
    m_driveTable->horizontalHeader()->resizeSection(0, 280);
    m_driveTable->horizontalHeader()->resizeSection(1, 120);
    m_driveTable->horizontalHeader()->resizeSection(2, 120);
    m_driveTable->horizontalHeader()->resizeSection(3, 80);

    QLabel *dirLabel = new QLabel(tr("Selected Directories:"), this);
    m_dirTable = new QTableWidget();
    m_dirTable->setColumnCount(3);
    m_dirTable->setHorizontalHeaderLabels({tr("Directory"), tr("Created"), tr("Size")});
    m_dirTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_dirTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_dirTable->setSelectionMode(QAbstractItemView::MultiSelection);
    m_dirTable->verticalHeader()->setVisible(false);
    m_dirTable->setAlternatingRowColors(true);
    m_dirTable->horizontalHeader()->setStretchLastSection(true);

    m_refreshBtn = new QPushButton(tr("Refresh Drives"), this);
    m_browseBtn = new QPushButton(tr("Add Directory"), this);
    m_removeBtn = new QPushButton(tr("Remove from list"), this);
    m_clearDirsBtn = new QPushButton(tr("Clear"), this);
    m_lastSelectedBtn = new QPushButton(tr("Last Selected"), this);
    m_lastSelectedBtn->setVisible(false);
    m_loadLastBtn = new QPushButton(tr("Load Last Results"), this);
    m_loadLastBtn->setVisible(false);

    QHBoxLayout *btnLayout = new QHBoxLayout();
    btnLayout->addWidget(m_refreshBtn);
    btnLayout->addWidget(m_browseBtn);
    btnLayout->addWidget(m_removeBtn);
    btnLayout->addWidget(m_clearDirsBtn);
    btnLayout->addWidget(m_lastSelectedBtn);
    btnLayout->addWidget(m_loadLastBtn);
    btnLayout->addStretch();

    m_startBtn = new QPushButton(tr("Start Search"), this);
    m_startBtn->setEnabled(false);

    m_selectionLabel = new QLabel(tr("Selected: 0 directories"), this);

    mainLayout->addWidget(driveLabel);
    mainLayout->addWidget(m_driveTable);
    mainLayout->addWidget(dirLabel);
    mainLayout->addWidget(m_dirTable);
    mainLayout->addLayout(btnLayout);
    mainLayout->addWidget(m_selectionLabel);
    mainLayout->addWidget(m_startBtn);

    m_page1->setLayout(mainLayout);

    connect(m_refreshBtn, &QPushButton::clicked, this, &MainWindow::refreshDrives);
    connect(m_browseBtn, &QPushButton::clicked, this, &MainWindow::onBrowseDirectory);
    connect(m_removeBtn, &QPushButton::clicked, this, &MainWindow::onRemoveDirectory);
    connect(m_clearDirsBtn, &QPushButton::clicked, this, &MainWindow::onClearDirectories);
    connect(m_lastSelectedBtn, &QPushButton::clicked, this, &MainWindow::onLoadLastSelection);
    connect(m_loadLastBtn, &QPushButton::clicked, this, &MainWindow::loadLastResults);
    connect(m_startBtn, &QPushButton::clicked, this, &MainWindow::onStartSearch);
    connect(m_driveTable->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &MainWindow::onItemSelectionChanged);
    connect(m_dirTable->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &MainWindow::onItemSelectionChanged);

    m_page1->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_page1, &QWidget::customContextMenuRequested, this, &MainWindow::showPage1ContextMenu);
}

void MainWindow::setupPage2()
{
    m_page2 = new QWidget();
    QVBoxLayout *mainLayout = new QVBoxLayout(m_page2);

    m_duplicatesTable = new QTableWidget();
    m_duplicatesTable->setColumnCount(4);
    m_duplicatesTable->setHorizontalHeaderLabels({tr("File Name"), tr("Size (Bytes)"), tr("Created"), tr("Duplicates")});
    m_duplicatesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_duplicatesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_duplicatesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_duplicatesTable->setSortingEnabled(false);
    m_duplicatesTable->verticalHeader()->setVisible(false);
    m_duplicatesTable->setAlternatingRowColors(true);
    m_duplicatesTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_duplicatesTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_duplicatesTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_duplicatesTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
    m_duplicatesTable->horizontalHeader()->resizeSection(0, 300);
    m_duplicatesTable->horizontalHeader()->resizeSection(1, 130);
    m_duplicatesTable->horizontalHeader()->resizeSection(2, 160);
    m_duplicatesTable->horizontalHeader()->resizeSection(3, 90);
    m_duplicatesTable->horizontalHeader()->setStretchLastSection(true);

    m_pauseBtn = new QPushButton(tr("Pause"), this);
    m_pauseBtn->setEnabled(false);
    m_returnBtn = new QPushButton(tr("Return to Search"), this);
    m_saveSessionBtn = new QPushButton(tr("Save Session"), this);

    m_freedSpaceLabel = new QLabel(tr("Freed: 0.00 GB"), this);

    QHBoxLayout *controlLayout = new QHBoxLayout();
    controlLayout->addWidget(m_pauseBtn);
    controlLayout->addWidget(m_saveSessionBtn);
    controlLayout->addStretch();
    controlLayout->addWidget(m_freedSpaceLabel);
    controlLayout->addWidget(m_returnBtn);

    m_searchProgress = new QProgressBar(this);
    m_searchProgress->setRange(0, 100);
    m_searchProgress->setValue(0);
    m_searchProgress->setTextVisible(true);

    m_progressLabel = new QLabel(tr("Ready"), this);

    mainLayout->addWidget(m_duplicatesTable);
    mainLayout->addLayout(controlLayout);
    mainLayout->addWidget(m_searchProgress);
    mainLayout->addWidget(m_progressLabel);
    m_page2->setLayout(mainLayout);

    connect(m_pauseBtn, &QPushButton::clicked, this, &MainWindow::onPauseSearch);
    connect(m_returnBtn, &QPushButton::clicked, this, &MainWindow::onReturnToSearch);
    connect(m_saveSessionBtn, &QPushButton::clicked, this, &MainWindow::saveResultsToJson);
    connect(m_duplicatesTable, &QTableWidget::cellDoubleClicked, this, &MainWindow::onShowDuplicates);

    m_duplicatesTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_duplicatesTable, &QTableWidget::customContextMenuRequested, this, &MainWindow::showDuplicatesTableContextMenu);
}

void MainWindow::refreshDrives()
{
    m_driveTable->clearContents();
    m_driveTable->setRowCount(0);

    QList<QStorageInfo> drives = QStorageInfo::mountedVolumes();
    int row = m_driveTable->rowCount();
    for (const QStorageInfo &storage : drives) {
        if (!storage.isValid() || !storage.isReady()) continue;
        if (storage.bytesTotal() <= 0) continue;

        QString displayName;
#ifdef Q_OS_WIN
        displayName = storage.rootPath().left(2) + " (" + storage.displayName() + ")";
#else
        displayName = storage.rootPath() + " (" + storage.displayName() + ")";
#endif

        qint64 totalBytes = storage.bytesTotal();
        qint64 freeBytes = storage.bytesFree();
        double freePercent = totalBytes > 0 ? (freeBytes * 100.0 / totalBytes) : 0.0;

        QTableWidgetItem *nameItem = new QTableWidgetItem(displayName);
        QTableWidgetItem *totalItem = new QTableWidgetItem(tr("%1 GB").arg(totalBytes / (1024.0*1024*1024), 0, 'f', 2));
        QTableWidgetItem *freeItem = new QTableWidgetItem(tr("%1 GB").arg(freeBytes / (1024.0*1024*1024), 0, 'f', 2));
        QTableWidgetItem *percentItem = new QTableWidgetItem(tr("%1%").arg(freePercent, 0, 'f', 1));

        totalItem->setData(Qt::UserRole, totalBytes);
        freeItem->setData(Qt::UserRole, freeBytes);
        percentItem->setData(Qt::UserRole, freePercent);

        m_driveTable->insertRow(row);
        m_driveTable->setItem(row, 0, nameItem);
        m_driveTable->setItem(row, 1, totalItem);
        m_driveTable->setItem(row, 2, freeItem);
        m_driveTable->setItem(row, 3, percentItem);
        row++;
    }

    m_driveTable->horizontalHeader()->resizeSection(0, 280);
    m_driveTable->horizontalHeader()->resizeSection(1, 120);
    m_driveTable->horizontalHeader()->resizeSection(2, 120);
    m_driveTable->horizontalHeader()->resizeSection(3, 80);
}

void MainWindow::onBrowseDirectory()
{
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    QString lastDir = settings.value("fileDialog/lastDirectory", QDir::rootPath()).toString();

    QString dir = QFileDialog::getExistingDirectory(this, tr("Select Directory to Scan"), lastDir);
    if (dir.isEmpty()) return;

    settings.setValue("fileDialog/lastDirectory", dir);

    QDir dirInfo(dir);
    QFileInfo dirInfoFi(dir);

    for (int i = 0; i < m_dirTable->rowCount(); ++i) {
        if (m_dirTable->item(i, 0)->text() == dirInfoFi.absoluteFilePath()) {
            return;
        }
    }

    int row = m_dirTable->rowCount();
    m_dirTable->insertRow(row);

    QTableWidgetItem *pathItem = new QTableWidgetItem(dirInfoFi.absoluteFilePath());
    pathItem->setData(Qt::UserRole, dirInfoFi.absoluteFilePath());

    QDateTime createdDate = dirInfoFi.birthTime();
    if (!createdDate.isValid())
        createdDate = dirInfoFi.metadataChangeTime();
    QTableWidgetItem *dateItem = new QTableWidgetItem(createdDate.toString("yyyy-MM-dd hh:mm:ss"));

    QTableWidgetItem *sizeItem = new QTableWidgetItem(tr("Calculating..."));
    sizeItem->setForeground(Qt::gray);

    m_dirTable->setItem(row, 0, pathItem);
    m_dirTable->setItem(row, 1, dateItem);
    m_dirTable->setItem(row, 2, sizeItem);

    QtConcurrent::run([this, dir, row]() {
        qint64 size = 0;
        QDirIterator it(dir, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            size += it.fileInfo().size();
        }
        QMetaObject::invokeMethod(this, [this, size, row]() {
            if (row < m_dirTable->rowCount()) {
                m_dirTable->item(row, 2)->setText(tr("%1 MB").arg(size / (1024.0*1024), 0, 'f', 2));
                m_dirTable->item(row, 2)->setData(Qt::UserRole, size);
                m_dirTable->item(row, 2)->setForeground(Qt::black);
            }
        }, Qt::QueuedConnection);
    });

    onItemSelectionChanged();
}

void MainWindow::onItemSelectionChanged()
{
    int driveCount = m_driveTable->selectionModel()->selectedRows().size();
    int dirTableCount = m_dirTable->rowCount();

    m_startBtn->setEnabled(driveCount > 0 || dirTableCount > 0);

    if (driveCount == 0 && dirTableCount == 0) {
        m_selectionLabel->setText(tr("Selected: 0 drives, 0 directories"));
    } else {
        m_selectionLabel->setText(tr("Selected: %1 drives, %2 directories (all will be scanned)")
                                 .arg(driveCount).arg(dirTableCount));
    }
}

void MainWindow::onRemoveDirectory()
{
    QModelIndexList selected = m_dirTable->selectionModel()->selectedRows();
    if (selected.isEmpty()) {
        QMessageBox::information(this, tr("No Selection"), tr("Please select a directory to remove."));
        return;
    }

    QList<int> rows;
    for (const QModelIndex &idx : selected) {
        rows.append(idx.row());
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>());

    for (int row : rows) {
        m_dirTable->removeRow(row);
    }

    onItemSelectionChanged();
}

void MainWindow::onStartSearch()
{
    QStringList searchPaths;

    QModelIndexList driveSelections = m_driveTable->selectionModel()->selectedRows();
    for (const QModelIndex &idx : driveSelections) {
        int row = idx.row();
        QString driveName = m_driveTable->item(row, 0)->text();
#ifdef Q_OS_WIN
        QString path = driveName.left(2) + "/";
#else
        QString path = driveName.split("(").first().trimmed();
#endif
        if (!path.isEmpty()) {
            searchPaths.append(path);
        }
    }

    for (int row = 0; row < m_dirTable->rowCount(); ++row) {
        QString path = m_dirTable->item(row, 0)->data(Qt::UserRole).toString();
        if (!path.isEmpty()) {
            searchPaths.append(path);
        }
    }

    if (searchPaths.isEmpty()) {
        QMessageBox::warning(this, tr("No Selection"), tr("Please select at least one drive or directory."));
        return;
    }

    if (searchPaths.size() > 3) {
        QMessageBox::StandardButton reply = QMessageBox::question(this, tr("Large Scan"),
            tr("You are about to scan %1 locations. This may take a while.\nContinue?").arg(searchPaths.size()),
            QMessageBox::Yes | QMessageBox::No);
        if (reply != QMessageBox::Yes) return;
    }

    // Save current selection before clearing (for "Last Selected" feature)
    {
        QSettings selSettings(settingsFilePath(), QSettings::IniFormat);
        QStringList selDrives;
        for (const QModelIndex &idx : m_driveTable->selectionModel()->selectedRows()) {
            selDrives.append(m_driveTable->item(idx.row(), 0)->text());
        }
        selSettings.setValue("selection/drives", selDrives);

        QStringList selDirs;
        for (int row = 0; row < m_dirTable->rowCount(); ++row) {
            selDirs.append(m_dirTable->item(row, 0)->data(Qt::UserRole).toString());
        }
        selSettings.setValue("selection/directories", selDirs);
        m_lastSelectedBtn->setVisible(!selDirs.isEmpty() || !selDrives.isEmpty());
    }

    m_scanPaths = searchPaths;
    m_allDuplicateGroups.clear();
    m_openedGroups.clear();
    m_markedGroups.clear();
    m_needsAttentionGroups.clear();
    m_knownFilePaths.clear();
    m_freedDiskSpace = 0;
    m_fullyScannedPaths.clear();
    m_lastScanComplete = false;
    m_duplicatesTable->clearContents();
    m_duplicatesTable->setRowCount(0);
    updateFreedSpaceLabel();

    // Clean up previous scan resources before creating new ones
    if (m_scannerThread) {
        if (m_scannerThread->isRunning()) {
            if (m_scanner) m_scanner->cancel();
            m_scannerThread->quit();
            m_scannerThread->wait(3000);
        }
        m_scannerThread->deleteLater();
        m_scannerThread = nullptr;
    }
    if (m_scanner) {
        m_scanner->deleteLater();
        m_scanner = nullptr;
    }

    m_scannerThread = new QThread(this);
    m_scanner = new FileScanner(); // no parent — will be moved to thread

    // Connect intermediateResult BEFORE moveToThread so both objects are on the
    // main thread. Qt will auto-adjust to QueuedConnection after the move.
    connect(m_scanner, &FileScanner::intermediateResult, this, &MainWindow::onIntermediateResult);

    m_scanner->moveToThread(m_scannerThread);
    m_scanner->setIntermediateInterval(m_intermediateInterval);

    connect(m_scannerThread, &QThread::started, m_scanner, &FileScanner::startScan);
    connect(m_scanner, &FileScanner::progressChanged, this, &MainWindow::onScanProgress);
    connect(m_scanner, &FileScanner::scanFinished, this, &MainWindow::onScanFinished);
    connect(m_scanner, &FileScanner::scanCancelled, this, &MainWindow::onScanCancelled);
    connect(m_scanner, &FileScanner::scanError, this, &MainWindow::onScanError);
    connect(m_scanner, &FileScanner::collectionProgress, this, &MainWindow::onCollectionProgress);
    connect(m_scanner, &FileScanner::pathFullyCollected, this, &MainWindow::onPathFullyCollected);

    m_scanInProgress = true;
    m_pauseBtn->setEnabled(true);
    m_returnBtn->setEnabled(false);
    m_pauseBtn->setText(tr("Pause"));

    m_searchProgress->setRange(0, 0);
    m_searchProgress->setValue(0);
    m_progressLabel->setText(tr("Collecting files..."));

    m_scanner->setScanPaths(searchPaths);
    if (!m_fullyScannedPaths.isEmpty()) {
        m_scanner->setExclusionPaths(m_fullyScannedPaths);
    }
    m_scannerThread->start();

    m_stackedWidget->setCurrentIndex(1);
}

void MainWindow::onScanProgress(int percent, qint64 processed, qint64 total)
{
    m_searchProgress->setRange(0, 100);
    m_searchProgress->setValue(percent);

    // Throttle progress label updates to 2 Hz (every 500ms) to prevent UI jitter
    if (!m_progressThrottleTimer.isValid()) {
        m_progressThrottleTimer.start();
        updateProgressLabel(percent, processed, total);
        return;
    }

    if (m_progressThrottleTimer.elapsed() < 500) {
        // Store pending values and skip update this time
        m_pendingPercent = percent;
        m_pendingProcessed = processed;
        m_pendingTotal = total;
        m_pendingProgress = true;
    } else {
        // Time to update - flush any pending values
        updateProgressLabel(percent, processed, total);
        m_progressThrottleTimer.restart();
        m_pendingProgress = false;
    }
}

void MainWindow::onCollectionProgress(qint64 filesFound)
{
    m_progressLabel->setText(tr("Collecting files... %1 files found").arg(filesFound));
}

void MainWindow::onIntermediateResult(const DuplicateGroup &group)
{
    // Check if any file in the group is already known (prevent duplicate groups)
    for (const DuplicateFile &df : group.files()) {
        if (m_knownFilePaths.contains(df.filePath)) {
            return;
        }
    }
    // Register all file paths
    for (const DuplicateFile &df : group.files()) {
        m_knownFilePaths.insert(df.filePath);
    }

    // Store group in the master list so it's accessible for double-click during scan
    int groupIndex = m_allDuplicateGroups.size();
    m_allDuplicateGroups.append(group);

    // Append one row for the newly discovered group
    int row = m_duplicatesTable->rowCount();
    m_duplicatesTable->setSortingEnabled(false);
    m_duplicatesTable->setRowCount(row + 1);

    QTableWidgetItem *nameItem = new QTableWidgetItem(group.fileName());
    nameItem->setData(Qt::UserRole, groupIndex);

    NumericTableWidgetItem *sizeItem = new NumericTableWidgetItem(group.size(), QString::number(group.size()));

    QTableWidgetItem *dateItem = new QTableWidgetItem(group.creationDate().toString("yyyy-MM-dd hh:mm:ss"));
    QTableWidgetItem *dupCountItem = new QTableWidgetItem(QString::number(group.duplicateCount()));

    m_duplicatesTable->setItem(row, 0, nameItem);
    m_duplicatesTable->setItem(row, 1, sizeItem);
    m_duplicatesTable->setItem(row, 2, dateItem);
    m_duplicatesTable->setItem(row, 3, dupCountItem);

    m_progressLabel->setText(tr("Processing... Found %1 duplicate groups").arg(row + 1));

    m_duplicatesTable->viewport()->update();

    emit intermediateResultsDelivered(row + 1);
}

void MainWindow::onIntermediateFinished(const QList<DuplicateGroup> &groups)
{
    // Called once at scan finish: groups are already in m_allDuplicateGroups
    // from onIntermediateResult() calls. Only update if the scanner has a
    // different final set (e.g. loaded from settings).
    if (m_allDuplicateGroups.size() != groups.size()) {
        m_allDuplicateGroups = groups;
    }
    m_duplicatesTable->setSortingEnabled(true);
    m_duplicatesTable->sortByColumn(1, Qt::DescendingOrder);
    applyGroupColors();
    m_duplicatesTable->viewport()->update();
}

void MainWindow::onScanFinished()
{
    m_scanInProgress = false;
    m_pauseBtn->setEnabled(false);
    m_returnBtn->setEnabled(true);
    m_lastScanComplete = true;

    // Flush any pending progress update before showing final label
    if (m_pendingProgress) {
        updateProgressLabel(m_pendingPercent, m_pendingProcessed, m_pendingTotal);
        m_pendingProgress = false;
    }

    // Groups are already in m_allDuplicateGroups from onIntermediateResult() calls
    onIntermediateFinished(m_allDuplicateGroups);

    m_searchProgress->setValue(100);
    m_progressLabel->setText(tr("Scan complete! Found %1 duplicate groups.").arg(m_allDuplicateGroups.size()));

    saveResultsToJson();
    m_loadLastBtn->setVisible(true);

    // Blocking dialogs crash on the offscreen platform (headless tests/CI),
    // so only show the completion notification on a real display.
    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
        QMessageBox::information(this, tr("Search Finished"),
            tr("Search finished! Found %1 duplicate groups.").arg(m_allDuplicateGroups.size()));
    }
}

void MainWindow::onScanCancelled()
{
    m_scanInProgress = false;
    m_pauseBtn->setEnabled(false);
    m_returnBtn->setEnabled(true);
    m_lastScanComplete = false;

    // Flush any pending progress update before showing final label
    if (m_pendingProgress) {
        updateProgressLabel(m_pendingPercent, m_pendingProcessed, m_pendingTotal);
        m_pendingProgress = false;
    }

    // Always save whatever results we have (including partial/incomplete results)
    saveResultsToJson();
    m_loadLastBtn->setVisible(true);

    if (m_allDuplicateGroups.isEmpty()) {
        m_progressLabel->setText(tr("Scan cancelled. No duplicates found."));
    } else {
        m_pauseBtn->setVisible(true);
        m_pauseBtn->setText(tr("Resume"));
        m_progressLabel->setText(tr("Scan cancelled. Found %1 duplicate groups (partial results saved).")
                                .arg(m_allDuplicateGroups.size()));
    }
}

void MainWindow::onScanError(const QString &error)
{
    m_scanInProgress = false;
    m_pauseBtn->setEnabled(false);
    m_returnBtn->setEnabled(true);

    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
        QMessageBox::critical(this, tr("Scan Error"), error);
    }
}

void MainWindow::onPauseSearch()
{
    if (m_scanner && m_scanner->isRunning()) {
        // Currently running scan — pause or unpause
        if (m_scanner->isPaused()) {
            m_scanner->resume();
            m_pauseBtn->setText(tr("Pause"));
            m_returnBtn->setEnabled(false);
        } else {
            m_scanner->pause();
            m_pauseBtn->setText(tr("Resume"));
            m_returnBtn->setEnabled(true);
        }
    } else {
        // No active scan — resume from saved results
        onResumeSearch();
    }
}

void MainWindow::onShowDuplicates()
{
    int currentRow = m_duplicatesTable->currentRow();
    if (currentRow < 0) return;

    QTableWidgetItem *nameItem = m_duplicatesTable->item(currentRow, 0);
    if (!nameItem) return;

    int groupIndex = nameItem->data(Qt::UserRole).toInt();
    if (groupIndex < 0 || groupIndex >= m_allDuplicateGroups.size()) return;

    DuplicateGroup &group = m_allDuplicateGroups[groupIndex];
    group.setOpened(true);
    m_openedGroups.insert(groupIndex);

    ResultDialog *dlg = new ResultDialog(group, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    connect(dlg, &ResultDialog::aboutToClose, this, [this, groupIndex]() {
        onResultDialogClosing(groupIndex);
    });
    dlg->open();

    applyGroupColor(groupIndex);
}

void MainWindow::onMarkGroup()
{
    int currentRow = m_duplicatesTable->currentRow();
    if (currentRow < 0) return;

    QTableWidgetItem *nameItem = m_duplicatesTable->item(currentRow, 0);
    if (!nameItem) return;

    int groupIndex = nameItem->data(Qt::UserRole).toInt();
    if (groupIndex < 0 || groupIndex >= m_allDuplicateGroups.size()) return;

    if (m_markedGroups.contains(groupIndex)) {
        m_markedGroups.remove(groupIndex);
        m_allDuplicateGroups[groupIndex].setMarked(false);
    } else {
        m_markedGroups.insert(groupIndex);
        m_allDuplicateGroups[groupIndex].setMarked(true);
    }

    applyGroupColor(groupIndex);
}

void MainWindow::onResultDialogClosing(int groupIndex)
{
    if (groupIndex < 0 || groupIndex >= m_allDuplicateGroups.size()) return;

    DuplicateGroup &group = m_allDuplicateGroups[groupIndex];
    qint64 freedSpace = 0;
    int existingCount = 0;

    for (const DuplicateFile &df : group.files()) {
        if (QFileInfo::exists(df.filePath)) {
            existingCount++;
        } else {
            freedSpace += df.size;
        }
    }

    m_freedDiskSpace += freedSpace;
    updateFreedSpaceLabel();

    if (existingCount <= 1) {
        m_needsAttentionGroups.remove(groupIndex);
    } else {
        m_openedGroups.remove(groupIndex);
        m_needsAttentionGroups.insert(groupIndex);
        m_allDuplicateGroups[groupIndex].setNeedsAttention(true);
    }

    applyGroupColor(groupIndex);
}

void MainWindow::onPathFullyCollected(const QString &path)
{
    QStringList parts = path.split(QDir::separator());
    if (parts.size() > 3) {
        parts = parts.mid(0, 3);
    }
    QString truncated = parts.join(QDir::separator());
    if (!m_fullyScannedPaths.contains(truncated)) {
        m_fullyScannedPaths.append(truncated);
    }
}

void MainWindow::onResumeSearch()
{
    if (m_scanInProgress) return;

    QStringList searchPaths = m_scanPaths;
    QStringList exclusionPaths = m_fullyScannedPaths;

    if (searchPaths.isEmpty()) {
        QMessageBox::information(this, tr("No Paths"), tr("No previous scan paths found."));
        return;
    }

    // Clean up previous scanner resources
    if (m_scannerThread) {
        if (m_scannerThread->isRunning()) {
            if (m_scanner) m_scanner->cancel();
            m_scannerThread->quit();
            m_scannerThread->wait(3000);
        }
        m_scannerThread->deleteLater();
        m_scannerThread = nullptr;
    }
    if (m_scanner) {
        m_scanner->deleteLater();
        m_scanner = nullptr;
    }

    m_scannerThread = new QThread(this);
    m_scanner = new FileScanner();

    connect(m_scanner, &FileScanner::intermediateResult, this, &MainWindow::onIntermediateResult);

    m_scanner->moveToThread(m_scannerThread);
    m_scanner->setIntermediateInterval(m_intermediateInterval);
    m_scanner->setExclusionPaths(exclusionPaths);

    connect(m_scannerThread, &QThread::started, m_scanner, &FileScanner::startScan);
    connect(m_scanner, &FileScanner::progressChanged, this, &MainWindow::onScanProgress);
    connect(m_scanner, &FileScanner::scanFinished, this, &MainWindow::onScanFinished);
    connect(m_scanner, &FileScanner::scanCancelled, this, &MainWindow::onScanCancelled);
    connect(m_scanner, &FileScanner::scanError, this, &MainWindow::onScanError);
    connect(m_scanner, &FileScanner::collectionProgress, this, &MainWindow::onCollectionProgress);
    connect(m_scanner, &FileScanner::pathFullyCollected, this, &MainWindow::onPathFullyCollected);

    m_scanInProgress = true;
    m_pauseBtn->setEnabled(true);
    m_returnBtn->setEnabled(false);
    m_pauseBtn->setText(tr("Pause"));

    m_searchProgress->setRange(0, 0);
    m_searchProgress->setValue(0);
    m_progressLabel->setText(tr("Resuming scan..."));

    m_scanner->setScanPaths(searchPaths);
    m_scannerThread->start();

    m_stackedWidget->setCurrentIndex(1);
}

void MainWindow::updateFreedSpaceLabel()
{
    double gb = m_freedDiskSpace / (1024.0 * 1024 * 1024);
    m_freedSpaceLabel->setText(tr("Freed: %1 GB").arg(gb, 0, 'f', 2));
}

void MainWindow::onReturnToSearch()
{
    m_loadLastBtn->setVisible(true);
    m_pauseBtn->setVisible(false);

    m_duplicatesTable->clearContents();
    m_duplicatesTable->setRowCount(0);
    m_searchProgress->setRange(0, 100);
    m_searchProgress->setValue(0);
    m_progressLabel->setText(tr("Ready"));
    m_selectionLabel->setText(tr("Selected: 0 directories"));
    m_startBtn->setEnabled(false);

    m_driveTable->clearSelection();
    m_dirTable->clearSelection();

    m_allDuplicateGroups.clear();
    m_knownFilePaths.clear();

    m_stackedWidget->setCurrentIndex(0);
}

struct LoadResult {
    QList<DuplicateGroup> groups;
    QSet<int> openedGroups;
    QSet<int> markedGroups;
    QSet<int> needsAttentionGroups;
    qint64 freedDiskSpace = 0;
    bool lastScanComplete = false;
    QStringList scanPaths;
    QStringList fullyScannedPaths;
};

void MainWindow::loadLastResults()
{
    QString filePath = resultsFilePath();
    if (!QFile::exists(filePath)) {
        QMessageBox::information(this, tr("No Results"), tr("No previous results found."));
        return;
    }

    m_stackedWidget->setCurrentIndex(1);
    m_searchProgress->setRange(0, 100);
    m_searchProgress->setValue(0);
    m_progressLabel->setText(tr("Loading results..."));
    m_returnBtn->setEnabled(true);

    QFuture<LoadResult> future = QtConcurrent::run([this, path = resultsFilePath()]() -> LoadResult {
        LoadResult result;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return result;

        QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        file.close();

        if (!doc.isObject()) return result;
        QJsonObject root = doc.object();

        QJsonArray groupsArray = root["groups"].toArray();
        int total = groupsArray.size();
        int lastPercent = -1;

        for (int i = 0; i < total; ++i) {
            QJsonObject groupObj = groupsArray[i].toObject();
            bool opened = groupObj["opened"].toBool();
            bool marked = groupObj["marked"].toBool();
            bool needsAttention = groupObj["needsAttention"].toBool();

            QJsonArray filesArray = groupObj["files"].toArray();
            if (!filesArray.isEmpty()) {
                DuplicateGroup group;
                QFileInfo info(filesArray[0].toObject()["path"].toString());
                group.setReferenceFile(info);
                for (int j = 1; j < filesArray.size(); ++j) {
                    QFileInfo fi(filesArray[j].toObject()["path"].toString());
                    group.addDuplicate(fi);
                }
                group.setOpened(opened);
                group.setMarked(marked);
                group.setNeedsAttention(needsAttention);

                if (group.duplicateCount() >= 2) {
                    int newIndex = result.groups.size();
                    result.groups.append(group);
                    if (opened) result.openedGroups.insert(newIndex);
                    if (marked) result.markedGroups.insert(newIndex);
                    if (needsAttention) result.needsAttentionGroups.insert(newIndex);
                }
            }

            int percent = (i + 1) * 100 / qMax(1, total);
            if (percent != lastPercent && (percent % 2 == 0 || i == total - 1)) {
                lastPercent = percent;
                QMetaObject::invokeMethod(this, [this, percent]() {
                    m_searchProgress->setValue(percent);
                }, Qt::QueuedConnection);
            }
        }

        result.freedDiskSpace = root["freedDiskSpace"].toVariant().toLongLong();
        result.lastScanComplete = root["lastScanComplete"].toBool();

        QJsonArray scanPathsArray = root["scanPaths"].toArray();
        for (const QJsonValue &v : scanPathsArray) {
            result.scanPaths.append(v.toString());
        }

        QJsonArray fullyScannedArray = root["fullyScannedPaths"].toArray();
        for (const QJsonValue &v : fullyScannedArray) {
            result.fullyScannedPaths.append(v.toString());
        }

        return result;
    });

    auto *watcher = new QFutureWatcher<LoadResult>(this);
    connect(watcher, &QFutureWatcher<LoadResult>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        LoadResult r = watcher->result();

        m_allDuplicateGroups = r.groups;
        m_openedGroups = r.openedGroups;
        m_markedGroups = r.markedGroups;
        m_needsAttentionGroups = r.needsAttentionGroups;
        m_freedDiskSpace = r.freedDiskSpace;
        m_lastScanComplete = r.lastScanComplete;
        m_scanPaths = r.scanPaths;
        m_fullyScannedPaths = r.fullyScannedPaths;

        m_knownFilePaths.clear();
        for (const DuplicateGroup &group : m_allDuplicateGroups) {
            for (const DuplicateFile &df : group.files()) {
                m_knownFilePaths.insert(df.filePath);
            }
        }

        m_searchProgress->setValue(100);
        m_progressLabel->setText(tr("Loaded %1 duplicate groups from last session.").arg(m_allDuplicateGroups.size()));

        m_duplicatesTable->setSortingEnabled(false);
        m_duplicatesTable->clearContents();
        m_duplicatesTable->setRowCount(m_allDuplicateGroups.size());

        for (int row = 0; row < m_allDuplicateGroups.size(); ++row) {
            DuplicateGroup &group = m_allDuplicateGroups[row];

            QTableWidgetItem *nameItem = new QTableWidgetItem(group.fileName());
            nameItem->setData(Qt::UserRole, row);

            NumericTableWidgetItem *sizeItem = new NumericTableWidgetItem(group.size(), QString::number(group.size()));

            QTableWidgetItem *dateItem = new QTableWidgetItem(group.creationDate().toString("yyyy-MM-dd hh:mm:ss"));
            QTableWidgetItem *dupCountItem = new QTableWidgetItem(QString::number(group.duplicateCount()));

            m_duplicatesTable->setItem(row, 0, nameItem);
            m_duplicatesTable->setItem(row, 1, sizeItem);
            m_duplicatesTable->setItem(row, 2, dateItem);
            m_duplicatesTable->setItem(row, 3, dupCountItem);
        }
        m_duplicatesTable->setSortingEnabled(true);
        m_duplicatesTable->sortByColumn(1, Qt::DescendingOrder);

        applyGroupColors();
        bool canResume = !m_lastScanComplete && !m_allDuplicateGroups.isEmpty();
        m_pauseBtn->setVisible(canResume);
        m_pauseBtn->setEnabled(canResume);
        if (canResume) m_pauseBtn->setText(tr("Resume"));
        updateFreedSpaceLabel();
    });
    watcher->setFuture(future);
}

void MainWindow::onLoadLastSelection()
{
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    QStringList savedDirs = settings.value("selection/directories").toStringList();
    QStringList savedDrives = settings.value("selection/drives").toStringList();

    // Restore directories
    for (const QString &dirPath : savedDirs) {
        QFileInfo fi(dirPath);
        if (fi.exists() && fi.isDir()) {
            addScanDirectory(dirPath);
        }
    }

    // Restore drive selections
    for (int row = 0; row < m_driveTable->rowCount(); ++row) {
        QString driveText = m_driveTable->item(row, 0)->text();
        bool shouldSelect = false;
        for (const QString &savedDrive : savedDrives) {
            if (driveText.startsWith(savedDrive)) {
                shouldSelect = true;
                break;
            }
        }
        if (shouldSelect) {
            m_driveTable->selectRow(row);
        }
    }

    onItemSelectionChanged();
}

void MainWindow::onClearDirectories()
{
    m_dirTable->clearContents();
    m_dirTable->setRowCount(0);
    onItemSelectionChanged();
}

void MainWindow::saveResultsToJson()
{
    QList<DuplicateGroup> groups = m_allDuplicateGroups;
    QSet<int> openedGroups = m_openedGroups;
    QSet<int> markedGroups = m_markedGroups;
    QSet<int> needsAttentionGroups = m_needsAttentionGroups;
    qint64 freedDiskSpace = m_freedDiskSpace;
    bool lastScanComplete = m_lastScanComplete;
    QStringList scanPaths = m_scanPaths;
    QStringList fullyScannedPaths = m_fullyScannedPaths;
    QString path = resultsFilePath();

    m_searchProgress->setRange(0, 100);
    m_searchProgress->setValue(0);
    m_progressLabel->setText(tr("Saving results..."));

    QtConcurrent::run([this, groups, openedGroups, markedGroups, needsAttentionGroups,
                       freedDiskSpace, lastScanComplete, scanPaths, fullyScannedPaths, path]() {
        QJsonObject root;
        QJsonArray groupsArray;
        int total = groups.size();
        int lastPercent = -1;

        for (int i = 0; i < total; ++i) {
            const DuplicateGroup &group = groups[i];
            QJsonObject groupObj;
            groupObj["name"] = group.fileName();
            groupObj["size"] = static_cast<qint64>(group.size());
            groupObj["creationDate"] = group.creationDate().toString(Qt::ISODate);
            groupObj["dupCount"] = group.duplicateCount();
            groupObj["opened"] = group.isOpened();
            groupObj["marked"] = group.isMarked();
            groupObj["needsAttention"] = group.isNeedsAttention();

            QJsonArray filesArray;
            for (const DuplicateFile &df : group.files()) {
                QJsonObject fileObj;
                fileObj["path"] = df.filePath;
                fileObj["name"] = df.fileName;
                fileObj["size"] = static_cast<qint64>(df.size);
                fileObj["date"] = df.creationDate.toString(Qt::ISODate);
                filesArray.append(fileObj);
            }
            groupObj["files"] = filesArray;
            groupsArray.append(groupObj);

            int percent = (i + 1) * 100 / qMax(1, total);
            if (percent != lastPercent && (percent % 2 == 0 || i == total - 1)) {
                lastPercent = percent;
                QMetaObject::invokeMethod(this, [this, percent]() {
                    m_searchProgress->setValue(percent);
                }, Qt::QueuedConnection);
            }
        }
        root["groups"] = groupsArray;

        QJsonArray openedArray;
        for (int idx : openedGroups) openedArray.append(idx);
        root["openedGroups"] = openedArray;

        QJsonArray markedArray;
        for (int idx : markedGroups) markedArray.append(idx);
        root["markedGroups"] = markedArray;

        QJsonArray attentionArray;
        for (int idx : needsAttentionGroups) attentionArray.append(idx);
        root["needsAttentionGroups"] = attentionArray;

        root["freedDiskSpace"] = static_cast<qint64>(freedDiskSpace);
        root["lastScanComplete"] = lastScanComplete;

        QJsonArray scanPathsArray;
        for (const QString &p : scanPaths) scanPathsArray.append(p);
        root["scanPaths"] = scanPathsArray;

        QJsonArray fullyScannedArray;
        for (const QString &p : fullyScannedPaths) fullyScannedArray.append(p);
        root["fullyScannedPaths"] = fullyScannedArray;

        QJsonDocument doc(root);
        QByteArray data = doc.toJson(QJsonDocument::Compact);

        QFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(data);
            file.close();
        }

        QMetaObject::invokeMethod(this, [this]() {
            m_searchProgress->setValue(100);
            m_progressLabel->setText(tr("Results saved."));
        }, Qt::QueuedConnection);
    });
}

void MainWindow::updateProgressLabel(int percent, qint64 processed, qint64 total)
{
    // Calculate field widths for consistent label length to prevent jitter
    int totalWidth = QString::number(total).length();
    int groupsWidth = QString::number(m_allDuplicateGroups.size()).length();

    // Format with fixed-width fields to prevent text width changes
    m_progressLabel->setText(tr("Processing files: %1 / %2 (%3%) - Found %4 groups")
                           .arg(processed, totalWidth, 10, QChar(' '))
                           .arg(total, totalWidth, 10, QChar(' '))
                           .arg(percent, 3, 10, QChar(' '))
                           .arg(m_allDuplicateGroups.size(), groupsWidth, 10, QChar(' ')));
}

void MainWindow::clearResults()
{
    m_allDuplicateGroups.clear();
    m_openedGroups.clear();
    m_markedGroups.clear();
    m_needsAttentionGroups.clear();
    m_knownFilePaths.clear();
    m_freedDiskSpace = 0;
    m_fullyScannedPaths.clear();
    m_scanPaths.clear();
    m_lastScanComplete = false;
    m_duplicatesTable->clearContents();
    m_duplicatesTable->setRowCount(0);
    m_searchProgress->setRange(0, 100);
    m_searchProgress->setValue(0);
    m_progressLabel->setText(tr("Ready"));
    updateFreedSpaceLabel();
}

static void paintTableRow(QTableWidget *table, int row,
    const QColor &bgColor, const QColor &fgColor)
{
    for (int col = 0; col < table->columnCount(); ++col) {
        QTableWidgetItem *item = table->item(row, col);
        if (item) {
            if (bgColor.isValid())
                item->setBackground(bgColor);
            else
                item->setBackground(QBrush());
            item->setForeground(fgColor);
        }
    }
}

void MainWindow::applyGroupColors()
{
    if (m_openedGroups.isEmpty() && m_markedGroups.isEmpty() && m_needsAttentionGroups.isEmpty())
        return;

    GroupColorSet colors = getGroupColors();

    for (int row = 0; row < m_duplicatesTable->rowCount(); ++row) {
        QTableWidgetItem *nameItem = m_duplicatesTable->item(row, 0);
        if (!nameItem) continue;

        int groupIndex = nameItem->data(Qt::UserRole).toInt();
        QColor bgColor, fgColor;

        if (m_markedGroups.contains(groupIndex)) {
            bgColor = colors.markedBg;
            fgColor = colors.markedFg;
        } else if (m_needsAttentionGroups.contains(groupIndex)) {
            bgColor = colors.attentionBg;
            fgColor = colors.attentionFg;
        } else if (m_openedGroups.contains(groupIndex)) {
            bgColor = colors.openedBg;
            fgColor = colors.openedFg;
        } else {
            fgColor = colors.defaultFg;
        }

        paintTableRow(m_duplicatesTable, row, bgColor, fgColor);
    }
}

void MainWindow::applyGroupColor(int groupIndex)
{
    if (m_openedGroups.isEmpty() && m_markedGroups.isEmpty() && m_needsAttentionGroups.isEmpty())
        return;

    GroupColorSet colors = getGroupColors();
    QColor bgColor, fgColor;

    if (m_markedGroups.contains(groupIndex)) {
        bgColor = colors.markedBg;
        fgColor = colors.markedFg;
    } else if (m_needsAttentionGroups.contains(groupIndex)) {
        bgColor = colors.attentionBg;
        fgColor = colors.attentionFg;
    } else if (m_openedGroups.contains(groupIndex)) {
        bgColor = colors.openedBg;
        fgColor = colors.openedFg;
    } else {
        fgColor = colors.defaultFg;
    }

    for (int row = 0; row < m_duplicatesTable->rowCount(); ++row) {
        QTableWidgetItem *nameItem = m_duplicatesTable->item(row, 0);
        if (!nameItem) continue;
        if (nameItem->data(Qt::UserRole).toInt() != groupIndex) continue;

        paintTableRow(m_duplicatesTable, row, bgColor, fgColor);
        return;
    }
}

void MainWindow::showDuplicatesTableContextMenu(const QPoint &pos)
{
    int currentRow = m_duplicatesTable->currentRow();
    if (currentRow < 0) return;

    QTableWidgetItem *nameItem = m_duplicatesTable->item(currentRow, 0);
    if (!nameItem) return;

    int groupIndex = nameItem->data(Qt::UserRole).toInt();
    if (groupIndex < 0 || groupIndex >= m_allDuplicateGroups.size()) return;

    QMenu menu(this);
    if (m_markedGroups.contains(groupIndex)) {
        QAction *unmarkAction = menu.addAction(tr("Unmark Group"));
        connect(unmarkAction, &QAction::triggered, this, &MainWindow::onMarkGroup);
    } else {
        QAction *markAction = menu.addAction(tr("Mark Group"));
        connect(markAction, &QAction::triggered, this, &MainWindow::onMarkGroup);
    }
    menu.exec(m_duplicatesTable->mapToGlobal(pos));
}

void MainWindow::showPage1ContextMenu(const QPoint &pos)
{
    QMenu menu(this);
    QMenu *themeMenu = menu.addMenu(tr("Theme"));

    QAction *darkAction = themeMenu->addAction(tr("Dark"));
    QAction *lightAction = themeMenu->addAction(tr("Light"));

    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    QString currentTheme = settings.value("theme/mode", "dark").toString();

    if (currentTheme == "dark") {
        darkAction->setCheckable(true);
        darkAction->setChecked(true);
    } else {
        lightAction->setCheckable(true);
        lightAction->setChecked(true);
    }

    connect(darkAction, &QAction::triggered, this, [this]() { applyTheme("dark"); });
    connect(lightAction, &QAction::triggered, this, [this]() { applyTheme("light"); });

    QMenu *langMenu = menu.addMenu(tr("Language"));
    QAction *enAction = langMenu->addAction("English");
    QAction *ruAction = langMenu->addAction(QString::fromUtf16(u"\u0420\u0443\u0441\u0441\u043a\u0438\u0439"));

    QString currentLang = settings.value("locale/language", "en").toString();
    enAction->setCheckable(true);
    enAction->setChecked(currentLang == "en");
    ruAction->setCheckable(true);
    ruAction->setChecked(currentLang == "ru");

    connect(enAction, &QAction::triggered, this, [this]() { switchLanguage("en"); });
    connect(ruAction, &QAction::triggered, this, [this]() { switchLanguage("ru"); });

    menu.exec(m_page1->mapToGlobal(pos));
}

void MainWindow::applyTheme(const QString &theme)
{
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    settings.setValue("theme/mode", theme);

    if (theme == "dark") {
        QPalette p;
        p.setColor(QPalette::Window, QColor(45, 45, 48));
        p.setColor(QPalette::WindowText, Qt::white);
        p.setColor(QPalette::Base, QColor(30, 30, 30));
        p.setColor(QPalette::AlternateBase, QColor(45, 45, 48));
        p.setColor(QPalette::ToolTipBase, QColor(53, 53, 53));
        p.setColor(QPalette::ToolTipText, Qt::white);
        p.setColor(QPalette::Text, Qt::white);
        p.setColor(QPalette::Button, QColor(53, 53, 53));
        p.setColor(QPalette::ButtonText, Qt::white);
        p.setColor(QPalette::BrightText, Qt::red);
        p.setColor(QPalette::Link, QColor(42, 130, 218));
        p.setColor(QPalette::Highlight, QColor(42, 130, 218));
        p.setColor(QPalette::HighlightedText, Qt::black);
        p.setColor(QPalette::Disabled, QPalette::Text, QColor(127, 127, 127));
        p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(127, 127, 127));
        qApp->setPalette(p);
    } else {
        QPalette p;
        p.setColor(QPalette::Window, QColor(240, 240, 240));
        p.setColor(QPalette::WindowText, Qt::black);
        p.setColor(QPalette::Base, Qt::white);
        p.setColor(QPalette::AlternateBase, QColor(233, 233, 233));
        p.setColor(QPalette::ToolTipBase, QColor(255, 255, 220));
        p.setColor(QPalette::ToolTipText, Qt::black);
        p.setColor(QPalette::Text, Qt::black);
        p.setColor(QPalette::Button, QColor(240, 240, 240));
        p.setColor(QPalette::ButtonText, Qt::black);
        p.setColor(QPalette::BrightText, Qt::red);
        p.setColor(QPalette::Link, QColor(0, 0, 255));
        p.setColor(QPalette::Highlight, QColor(0, 120, 215));
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::Disabled, QPalette::Text, QColor(160, 160, 160));
        p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(160, 160, 160));
        qApp->setPalette(p);
    }
}

void MainWindow::switchLanguage(const QString &lang)
{
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    QString currentLang = settings.value("locale/language", "en").toString();
    if (currentLang == lang) return;

    auto reply = QMessageBox::question(this, tr("Change Language"),
        tr("Do you agree to restart the app to change the language?"),
        QMessageBox::Yes | QMessageBox::No);
    if (reply != QMessageBox::Yes) return;

    settings.setValue("locale/language", lang);
    QProcess::startDetached(QCoreApplication::applicationFilePath(),
                            QCoreApplication::arguments().mid(1));
    QCoreApplication::quit();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_scanner && m_scanner->isRunning()) {
        if (!m_scanner->isPaused()) {
            QMessageBox::StandardButton reply = QMessageBox::question(this, tr("Confirm Exit"),
                tr("A scan is in progress. Do you want to stop it and exit?"),
                QMessageBox::Yes | QMessageBox::No);
            if (reply != QMessageBox::Yes) {
                event->ignore();
                return;
            }
        }
        m_scanner->cancel();
    }

    event->accept();
}

QTableWidget* MainWindow::duplicatesTable() const
{
    return m_duplicatesTable;
}

bool MainWindow::isScanInProgress() const
{
    return m_scanInProgress;
}

void MainWindow::addScanDirectory(const QString &path)
{
    QDir dirInfo(path);
    QFileInfo fi(path);

    for (int i = 0; i < m_dirTable->rowCount(); ++i) {
        if (m_dirTable->item(i, 0)->text() == fi.absoluteFilePath()) {
            return;
        }
    }

    int row = m_dirTable->rowCount();
    m_dirTable->insertRow(row);

    QTableWidgetItem *pathItem = new QTableWidgetItem(fi.absoluteFilePath());
    pathItem->setData(Qt::UserRole, fi.absoluteFilePath());

    QDateTime createdDate = fi.birthTime();
    if (!createdDate.isValid())
        createdDate = fi.metadataChangeTime();
    QTableWidgetItem *dateItem = new QTableWidgetItem(createdDate.toString("yyyy-MM-dd hh:mm:ss"));

    QTableWidgetItem *sizeItem = new QTableWidgetItem(tr("N/A"));

    m_dirTable->setItem(row, 0, pathItem);
    m_dirTable->setItem(row, 1, dateItem);
    m_dirTable->setItem(row, 2, sizeItem);

    onItemSelectionChanged();
}

void MainWindow::triggerStartSearch()
{
    onStartSearch();
}
