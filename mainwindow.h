#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QStackedWidget>
#include <QTableWidget>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QLineEdit>
#include <QThread>
#include <QSettings>
#include <QSet>
#include <QElapsedTimer>
#include "filescanner.h"
#include "duplicategroup.h"

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    QTableWidget* duplicatesTable() const;
    bool isScanInProgress() const;
    void addScanDirectory(const QString &path);
    void triggerStartSearch();
    void setIntermediateInterval(int ms) { m_intermediateInterval = ms; }
    FileScanner* scanner() const { return m_scanner; }

signals:
    void intermediateResultsDelivered(int groupCount);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void refreshDrives();
    void onBrowseDirectory();
    void onRemoveDirectory();
    void onStartSearch();
    void onItemSelectionChanged();
    void loadLastResults();

    void onScanProgress(int percent, qint64 processed, qint64 total);
    void onScanFinished();
    void onScanCancelled();
    void onScanError(const QString &error);
    void onIntermediateResult(const DuplicateGroup &group);
    void onIntermediateFinished(const QList<DuplicateGroup> &groups);
    void onCollectionProgress(qint64 filesFound);

    void onPauseSearch();
    void onResumeSearch();
    void onShowDuplicates();
    void onReturnToSearch();
    void onMarkGroup();
    void onResultDialogClosing(int groupIndex);
    void onPathFullyCollected(const QString &path);
    void onLoadLastSelection();
    void onClearDirectories();

private:
    void setupUi();
    void setupPage1();
    void setupPage2();
    void saveResultsToJson();
    void clearResults();
    void updateProgressLabel(int percent, qint64 processed, qint64 total);
    void applyGroupColors();
    void applyGroupColor(int groupIndex);
    void applyTheme(const QString &theme);
    void switchLanguage(const QString &lang);
    void showDuplicatesTableContextMenu(const QPoint &pos);
    void showPage1ContextMenu(const QPoint &pos);
    void updateFreedSpaceLabel();

    QWidget *m_page1;
    QTableWidget *m_driveTable;
    QTableWidget *m_dirTable;
    QPushButton *m_refreshBtn;
    QPushButton *m_browseBtn;
    QPushButton *m_removeBtn;
    QPushButton *m_startBtn;
    QPushButton *m_loadLastBtn;
    QPushButton *m_lastSelectedBtn;
    QPushButton *m_clearDirsBtn;
    QLabel *m_selectionLabel;

    QWidget *m_page2;
    QTableWidget *m_duplicatesTable;
    QPushButton *m_pauseBtn;
    QPushButton *m_returnBtn;
    QPushButton *m_saveSessionBtn;
    QProgressBar *m_searchProgress;
    QLabel *m_progressLabel;
    QLabel *m_freedSpaceLabel;

    QStackedWidget *m_stackedWidget;

    QThread *m_scannerThread;
    FileScanner *m_scanner;
    QList<DuplicateGroup> m_allDuplicateGroups;
    bool m_scanInProgress;
    int m_intermediateInterval = 0;

    QSet<int> m_openedGroups;
    QSet<int> m_markedGroups;
    QSet<int> m_needsAttentionGroups;

    qint64 m_freedDiskSpace = 0;
    QStringList m_fullyScannedPaths;
    QStringList m_scanPaths;
    bool m_lastScanComplete = false;
    QSet<QString> m_knownFilePaths;

    QElapsedTimer m_progressThrottleTimer;
    int m_pendingPercent = 0;
    qint64 m_pendingProcessed = 0;
    qint64 m_pendingTotal = 0;
    bool m_pendingProgress = false;
};

#endif // MAINWINDOW_H