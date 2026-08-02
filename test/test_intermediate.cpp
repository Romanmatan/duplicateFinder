#include <QApplication>
#include <QMetaType>
#include <QEventLoop>
#include <QTimer>
#include <QThread>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <cstdio>
#include <algorithm>
#include "filescanner.h"
#include "duplicategroup.h"
#include "mainwindow.h"

static void log(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fprintf(stderr, "\n");
    fflush(stderr);
}

static bool writeTestFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(content);
    file.close();
    return true;
}

// Create a large dataset: numGroups groups, each with dupCount identical files
// of unique sizes, plus some unique (non-duplicate) files.
static void createLargeDataset(const QString &dir, int numGroups, int dupCount, int uniqueCount)
{
    QDir().mkpath(dir);

    for (int g = 0; g < numGroups; ++g) {
        // Create content that is unique per group (different size per group)
        QByteArray content;
        // Vary size by padding. Each group gets a distinct size.
        // Group 0 has ~100 bytes, group 1 ~200, etc.
        int contentSize = 100 + g * 100;
        content = QByteArray("GROUP_" + QByteArray::number(g) + "_CONTENT_");
        while (content.size() < contentSize) {
            content += QByteArray::number(g) + "_PAD_";
        }
        content.truncate(contentSize);

        // Create dupCount copies in subdirectories
        for (int d = 0; d < dupCount; ++d) {
            QString subdir = dir + "/group" + QByteArray::number(g) + "_sub" + QByteArray::number(d);
            QDir().mkpath(subdir);
            QString filename = subdir + "/file_" + QByteArray::number(d) + ".dat";
            writeTestFile(filename, content);
        }
    }

    // Create unique files (no duplicates)
    for (int u = 0; u < uniqueCount; ++u) {
        QByteArray content = "UNIQUE_" + QByteArray::number(u) + "_DATA_";
        // Make each unique file have a distinct size
        int pad = 50 + u * 73;
        while (content.size() < pad) {
            content += QByteArray::number(u) + "_X_";
        }
        content.truncate(pad);
        QString filename = dir + "/unique_" + QByteArray::number(u) + ".dat";
        writeTestFile(filename, content);
    }
}

static int runIntermediateTest(const QString &testDir, int expectedMinGroups, int *finalGroupCount = nullptr, int intervalMs = 0)
{
    log("=== Intermediate Results Test ===");
    log("Scanning directory: %s", testDir.toLocal8Bit().constData());
    log("Emission interval: %dms", intervalMs);

    FileScanner scanner;
    QThread thread;
    scanner.moveToThread(&thread);
    scanner.setIntermediateInterval(intervalMs);

    QStringList paths;
    paths << testDir;
    scanner.setScanPaths(paths);

    // Track intermediate results
    QList<QPair<qint64, int>> intermediateLog; // (elapsed_ms, group_count)
    QList<qint64> intermediateCounts;
    QElapsedTimer timer;
    bool scanFinished = false;
    bool scanError = false;
    QString errorMsg;
    QList<DuplicateGroup> finalResults;

    QObject::connect(&thread, &QThread::started, &scanner, &FileScanner::startScan);

    QObject::connect(&scanner, &FileScanner::intermediateResult,
                     [&intermediateLog, &intermediateCounts, &timer](const DuplicateGroup &group) {
        qint64 elapsed = timer.elapsed();
        int count = intermediateCounts.isEmpty() ? 1 : intermediateCounts.last() + 1;
        intermediateLog.append(qMakePair(elapsed, count));
        intermediateCounts.append(count);
        log("  [intermediateResult] t=%lldms, groups=%d", elapsed, count);
    });

    QObject::connect(&scanner, &FileScanner::scanFinished,
                     [&scanFinished, &finalResults, &scanner]() {
        scanFinished = true;
        finalResults = scanner.results();
        log("  [scanFinished] final groups=%d", finalResults.size());
    });

    QObject::connect(&scanner, &FileScanner::scanCancelled,
                     [&scanFinished]() {
        scanFinished = true;
        log("  [scanCancelled]");
    });

    QObject::connect(&scanner, &FileScanner::scanError,
                     [&scanError, &errorMsg](const QString &err) {
        scanError = true;
        errorMsg = err;
        log("  [scanError] %s", err.toLocal8Bit().constData());
    });

    QObject::connect(&scanner, &FileScanner::progressChanged,
                     [](int percent, qint64 processed, qint64 total) {
        log("  [progressChanged] percent=%d processed=%lld total=%lld", percent, processed, total);
    });

    // Safety timeout
    QEventLoop loop;
    QTimer::singleShot(60000, &loop, &QEventLoop::quit); // 60s max
    QObject::connect(&scanner, &FileScanner::scanFinished, &loop, &QEventLoop::quit);
    QObject::connect(&scanner, &FileScanner::scanCancelled, &loop, &QEventLoop::quit);
    QObject::connect(&scanner, &FileScanner::scanError, &loop, &QEventLoop::quit);

    timer.start();
    thread.start();
    loop.exec();
    thread.quit();
    thread.wait(5000);
    qint64 totalScanTimeMs = timer.elapsed();

    log("");
    log("--- Results ---");
    log("Total scan time: %lldms", totalScanTimeMs);

    if (scanError) {
        log("FAIL: Scan error: %s", errorMsg.toLocal8Bit().constData());
        return 1;
    }

    if (!scanFinished) {
        log("FAIL: Scan did not finish (timeout)");
        return 1;
    }

    log("Total intermediate signals received: %d", intermediateLog.size());
    log("Final group count: %d", finalResults.size());

    for (int i = 0; i < intermediateLog.size(); ++i) {
        log("  Signal %d: t=%lldms, count=%d", i, intermediateLog[i].first, intermediateLog[i].second);
    }

    // Check 1: intermediateResult was emitted at least once BEFORE scanFinished
    if (intermediateLog.isEmpty()) {
        log("FAIL: No intermediateResult signals received!");
        return 1;
    }

    // Check 2: Final result count matches last intermediate count
    int lastIntermediateCount = intermediateLog.last().second;
    if (lastIntermediateCount != finalResults.size()) {
        log("WARN: Last intermediate count (%d) != final count (%d)",
            lastIntermediateCount, finalResults.size());
    }

    // Check 3: We found enough groups
    if (finalResults.size() < expectedMinGroups) {
        log("FAIL: Expected at least %d groups, found %d", expectedMinGroups, finalResults.size());
        return 1;
    }

    // Check 4: Verify incremental delivery (counts should be non-decreasing)
    bool monotonic = true;
    for (int i = 1; i < intermediateCounts.size(); ++i) {
        if (intermediateCounts[i] < intermediateCounts[i-1]) {
            monotonic = false;
            break;
        }
    }
    if (!monotonic) {
        log("FAIL: Intermediate counts are not monotonically non-decreasing!");
        return 1;
    }

    // Check 5: We should have received MORE than 1 intermediate signal
    // (this is the key test - if we only get 1 signal, all groups arrived at once)
    log("");
    if (intervalMs > 0) {
        qint64 minExpectedTime = 5 * intervalMs;
        log("Scan time check: %lldms (need > %lldms = 5 x %dms interval)",
            totalScanTimeMs, minExpectedTime, intervalMs);
        if (totalScanTimeMs < minExpectedTime) {
            log("FAIL: Scan time too short for meaningful intermediate delivery test");
            return 1;
        }
    }
    if (intermediateLog.size() <= 1) {
        if (intervalMs > 0) {
            log("FAIL: Only %d intermediate signal(s) received (expected multiple with %dms interval)",
                intermediateLog.size(), intervalMs);
            return 1;
        } else {
            log("RESULT: Only 1 intermediate signal received (all groups in one batch)");
            log("This means intermediate results appear but only as a single batch.");
        }
    } else {
        log("RESULT: %d intermediate signals received (incremental delivery confirmed)",
            intermediateLog.size());
    }

    if (finalGroupCount) *finalGroupCount = finalResults.size();

    log("=== INTERMEDIATE TEST PASSED ===");
    return 0;
}

static int runUserDirectoryTest()
{
    QString userDir = "F:/workspace/duplicate test";
    if (!QDir(userDir).exists()) {
        log("Skipping user directory test: %s does not exist", userDir.toLocal8Bit().constData());
        return 0;
    }
    log("\n=== Testing with user directory ===");
    return runIntermediateTest(userDir, 1);
}

static int runGuiTableTest(const QString &testDir, int expectedMinGroups, int *finalGroupCount = nullptr, int intervalMs = 0)
{
    log("\n=== GUI Table Test ===");
    log("Scanning directory: %s", testDir.toLocal8Bit().constData());
    log("Emission interval: %dms", intervalMs);

    MainWindow window;
    window.hide();
    window.addScanDirectory(testDir);

    QList<int> signalGroupCounts;
    QList<int> tableRowCounts;

    window.setIntermediateInterval(intervalMs);

    QElapsedTimer scanTimer;
    scanTimer.start();

    // Connect to intermediateResultsDelivered, which is emitted AFTER
    // onIntermediateResults finishes populating the table on the main thread.
    // This ensures tableRowCount matches groupCount at each delivery.
    QObject::connect(&window, &MainWindow::intermediateResultsDelivered,
                     [&](int groupCount) {
        int tableRows = window.duplicatesTable()->rowCount();
        signalGroupCounts.append(groupCount);
        tableRowCounts.append(tableRows);
        log("  [intermediateResultsDelivered] groupCount=%d, tableRowCount=%d, match=%s",
            groupCount, tableRows, groupCount == tableRows ? "YES" : "NO");
    });

    window.triggerStartSearch();

    // Use scanFinished from window's scanner to quit the loop.
    // The main window emits scanFinished from the main thread via QueuedConnection,
    // so we connect to it with a receiver context to keep it queued.
    FileScanner *scanner = window.scanner();
    QEventLoop loop;
    QTimer::singleShot(120000, &loop, &QEventLoop::quit);
    QObject::connect(scanner, &FileScanner::scanFinished, &loop,
                     [&loop]() {
        log("  [scanner::scanFinished] quitting loop");
        loop.quit();
    });
    loop.exec();

    // Drain all remaining queued events so onScanFinished (and its final
    // onIntermediateResults call) are fully processed.
    for (int i = 0; i < 10; ++i) {
        QApplication::processEvents(QEventLoop::AllEvents, 100);
    }

    qint64 totalScanTimeMs = scanTimer.elapsed();
    int finalRowCount = window.duplicatesTable()->rowCount();

    log("");
    log("--- GUI Table Results ---");
    log("Total scan time: %lldms", totalScanTimeMs);
    log("Signal-based deliveries observed: %d", signalGroupCounts.size());
    log("Final table rowCount: %d", finalRowCount);

    for (int i = 0; i < signalGroupCounts.size(); ++i) {
        log("  Signal %d: groupCount=%d, tableRowCount=%d, match=%s",
            i, signalGroupCounts[i], tableRowCounts[i],
            signalGroupCounts[i] == tableRowCounts[i] ? "YES" : "NO");
    }

    if (signalGroupCounts.size() < 1) {
        log("FAIL: No intermediate deliveries observed via signal");
        return 1;
    }

    if (intervalMs > 0) {
        qint64 minExpectedTime = 5 * intervalMs;
        log("Scan time check: %lldms (need > %lldms = 5 x %dms interval)",
            totalScanTimeMs, minExpectedTime, intervalMs);
        if (totalScanTimeMs < minExpectedTime) {
            log("FAIL: Scan time too short for meaningful intermediate delivery test");
            return 1;
        }
        if (signalGroupCounts.size() <= 1) {
            log("FAIL: Only %d delivery batch(es) observed via signal (expected multiple with %dms interval)",
                signalGroupCounts.size(), intervalMs);
            return 1;
        }
        log("Multiple deliveries confirmed: %d batches with %dms interval",
            signalGroupCounts.size(), intervalMs);
    } else {
        log("NOTE: %d delivery batch(es) observed via signal. Use interval > 0 to enforce multiple deliveries.",
            signalGroupCounts.size());
    }

    bool allMatch = true;
    for (int i = 0; i < signalGroupCounts.size(); ++i) {
        if (signalGroupCounts[i] != tableRowCounts[i]) {
            log("FAIL: Delivery %d mismatch — groupCount=%d, tableRowCount=%d",
                i, signalGroupCounts[i], tableRowCounts[i]);
            allMatch = false;
        }
    }
    if (!allMatch) {
        return 1;
    }

    bool monotonic = true;
    for (int i = 1; i < tableRowCounts.size(); ++i) {
        if (tableRowCounts[i] < tableRowCounts[i - 1]) {
            monotonic = false;
            break;
        }
    }
    if (!monotonic) {
        log("FAIL: Table row counts are not monotonically non-decreasing");
        return 1;
    }

    if (finalRowCount < expectedMinGroups) {
        log("FAIL: Expected at least %d groups in table, found %d", expectedMinGroups, finalRowCount);
        return 1;
    }

    if (finalGroupCount) *finalGroupCount = finalRowCount;

    log("=== GUI TABLE TEST PASSED ===");
    return 0;
}

int main(int argc, char *argv[])
{
    qRegisterMetaType<QList<DuplicateGroup>>("QList<DuplicateGroup>");

    QApplication app(argc, argv);

    int result = 0;
    const int emitIntervalMs = 50;

    // Test 1: Large synthetic dataset
    {
        QTemporaryDir tempDir(QDir::currentPath() + "/df_test_XXXXXX");
        if (!tempDir.isValid()) {
            log("ERROR: Could not create temporary directory");
            return 1;
        }
        log("Created temp test directory: %s", tempDir.path().toLocal8Bit().constData());

        // 10 groups, each with 5 identical files, plus 20 unique files
        // Total: 70 files, 10 groups expected
        createLargeDataset(tempDir.path(), 10, 5, 20);

        int r = runIntermediateTest(tempDir.path(), 10, nullptr, emitIntervalMs);
        if (r != 0) result = r;
    }

    // Test 2: Same-folder comparison — both scanner and GUI table on Documents
    {
        QString dir = "C:/Users/Roman/Documents";
        if (QDir(dir).exists()) {
            int scannerCount = 0;
            int tableCount = 0;

            log("\n=== Same-folder comparison: %s ===", dir.toLocal8Bit().constData());

            log("\n--- Phase A: Raw FileScanner (signal-based) ---");
            int r1 = runIntermediateTest(dir, 10, &scannerCount, emitIntervalMs);
            if (r1 != 0) result = r1;

            log("\n--- Phase B: GUI table (onIntermediateResults) ---");
            int r2 = runGuiTableTest(dir, 10, &tableCount, emitIntervalMs);
            if (r2 != 0) result = r2;

            log("\n--- Comparison ---");
            log("Scanner final group count: %d", scannerCount);
            log("Table  final group count:  %d", tableCount);
            if (scannerCount == tableCount) {
                log("MATCH: Scanner and table report the same group count");
            } else {
                log("MISMATCH: Scanner=%d, Table=%d", scannerCount, tableCount);
                result = 1;
            }
        } else {
            log("Skipping same-folder comparison: %s does not exist", dir.toLocal8Bit().constData());
        }
    }

    return result;
}
