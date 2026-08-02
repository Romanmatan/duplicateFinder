#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QTemporaryDir>
#include <cstdio>
#include "filescanner.h"
#include "duplicategroup.h"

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

static int runTest(const QString &testDir)
{
    log("=== Duplicate Finder Test ===");
    log("Scanning directory: %s", testDir.toLocal8Bit().constData());

    FileScanner scanner;
    QThread thread;
    scanner.moveToThread(&thread);

    QStringList paths;
    paths << testDir;
    scanner.setScanPaths(paths);

    QList<DuplicateGroup> finalResults;
    bool scanError = false;
    QString errorMsg;

    QObject::connect(&thread, &QThread::started, &scanner, &FileScanner::startScan);

    // Intermediate results not used by this test — final results come from scanFinished
    QObject::connect(&scanner, &FileScanner::intermediateResult,
                     [](const DuplicateGroup &) {
        // Not used in this test
    });

    QObject::connect(&scanner, &FileScanner::scanFinished,
                     [&finalResults, &scanner]() {
        finalResults = scanner.results();
    });

    QObject::connect(&scanner, &FileScanner::scanError,
                     [&scanError, &errorMsg](const QString &err) {
        scanError = true;
        errorMsg = err;
    });

    QEventLoop loop;
    QObject::connect(&scanner, &FileScanner::scanFinished, &loop, &QEventLoop::quit);
    QObject::connect(&scanner, &FileScanner::scanCancelled, &loop, &QEventLoop::quit);
    QObject::connect(&scanner, &FileScanner::scanError, &loop, &QEventLoop::quit);

    thread.start();
    loop.exec();
    thread.quit();
    thread.wait(5000);

    if (scanError) {
        log("FAIL: Scan error: %s", errorMsg.toLocal8Bit().constData());
        return 1;
    }

    log("Found %d duplicate group(s)", finalResults.size());

    for (int i = 0; i < finalResults.size(); ++i) {
        const DuplicateGroup &group = finalResults[i];
        log("  Group %d: %s size=%lld duplicates=%d",
            i + 1,
            group.fileName().toLocal8Bit().constData(),
            group.size(),
            group.duplicateCount());
        for (const DuplicateFile &df : group.files()) {
            log("    - %s", df.filePath.toLocal8Bit().constData());
        }
    }

    if (finalResults.isEmpty()) {
        log("FAIL: No duplicate groups found!");
        return 1;
    }

    bool foundFourDuplicates = false;
    for (const DuplicateGroup &group : finalResults) {
        if (group.duplicateCount() == 4 && group.size() > 0) {
            foundFourDuplicates = true;
            log("PASS: Found group with 4 duplicates, size=%lld", group.size());
            break;
        }
    }

    if (!foundFourDuplicates) {
        log("FAIL: Expected a group with 4 duplicates. Got %d groups:", finalResults.size());
        for (const DuplicateGroup &group : finalResults) {
            log("  - %s size=%lld count=%d",
                group.fileName().toLocal8Bit().constData(),
                group.size(),
                group.duplicateCount());
        }
        return 1;
    }

    log("=== ALL TESTS PASSED ===");
    return 0;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    if (argc > 1) {
        QString customPath = QString::fromLocal8Bit(argv[1]);
        if (QDir(customPath).exists()) {
            return runTest(customPath);
        } else {
            log("ERROR: Directory does not exist: %s", argv[1]);
            return 1;
        }
    }

    QTemporaryDir tempDir(QDir::currentPath() + "/df_test_XXXXXX");
    if (!tempDir.isValid()) {
        log("ERROR: Could not create temporary directory");
        return 1;
    }

    QString testDir = tempDir.path();
    log("Created temp test directory: %s", testDir.toLocal8Bit().constData());

    QByteArray identicalContent("This is test content for duplicate detection.\n"
                                "Line 2 of the test file.\n"
                                "Line 3 with some unique data: 12345.\n");

    QDir().mkpath(testDir + "/subdir1");
    QDir().mkpath(testDir + "/subdir2/nested");

    writeTestFile(testDir + "/file_a.txt", identicalContent);
    writeTestFile(testDir + "/subdir1/file_b.txt", identicalContent);
    writeTestFile(testDir + "/subdir2/file_c.txt", identicalContent);
    writeTestFile(testDir + "/subdir2/nested/file_d.txt", identicalContent);

    writeTestFile(testDir + "/unique.txt", "This file has unique content.\n");

    QByteArray secondContent("Second group of duplicate files.\n"
                             "Different content from first group.\n");
    writeTestFile(testDir + "/second_a.txt", secondContent);
    writeTestFile(testDir + "/subdir1/second_b.txt", secondContent);

    log("Created test files: 4 identical + 1 unique + 2 identical (second group)");
    log("Expected: 2 duplicate groups (one with 4 files, one with 2 files)");

    int result = runTest(testDir);

    QString userTestDir = "F:/workspace/duplicate test";
    if (QDir(userTestDir).exists()) {
        log("\n=== Also testing with user directory ===");
        int userResult = runTest(userTestDir);
        if (userResult != 0) result = userResult;
    }

    return result;
}
