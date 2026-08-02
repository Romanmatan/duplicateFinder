#include "filescanner.h"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHash>
#include <QThread>
#include <QElapsedTimer>
#include <QStorageInfo>
#include <QCryptographicHash>
#include <QtConcurrentRun>

static const qint64 QUICK_HASH_SIZE = 8192;
static const qint64 CHUNK_SIZE = 65536;

FileScanner::FileScanner(QObject *parent)
    : QObject(parent), m_cancelled(false), m_paused(false), m_running(false)
{
}

void FileScanner::setScanPaths(const QStringList &paths)
{
    m_paths = paths;
}

void FileScanner::setExclusionPaths(const QStringList &paths)
{
    m_exclusionPaths = paths;
}

QList<DuplicateGroup> FileScanner::results() const
{
    return m_results;
}

void FileScanner::startScan()
{
    m_cancelled.storeRelaxed(false);
    m_paused.storeRelaxed(false);
    m_running.storeRelaxed(true);
    m_totalFiles = 0;
    m_processedFiles = 0;

    collectFiles();
    if (m_cancelled.loadRelaxed()) {
        m_running.storeRelaxed(false);
        emit scanCancelled();
        return;
    }

    processDuplicates();

    m_running.storeRelaxed(false);
    if (m_cancelled.loadRelaxed()) {
        emit scanCancelled();
    } else {
        emit scanFinished();
    }
}

void FileScanner::pause()
{
    if (m_running.loadRelaxed() && !m_cancelled.loadRelaxed()) {
        m_paused.storeRelaxed(true);
        emit scanPaused();
    }
}

void FileScanner::resume()
{
    if (m_paused.loadRelaxed()) {
        m_paused.storeRelaxed(false);
        m_pauseCondition.wakeAll();
        emit scanResumed();
    }
}

void FileScanner::cancel()
{
    m_cancelled.storeRelaxed(true);
    m_paused.storeRelaxed(false);
    m_pauseCondition.wakeAll();
}

bool FileScanner::isSystemDirectory(const QString &path) const
{
    QString canonicalPath = QDir(path).canonicalPath();
    if (canonicalPath.isEmpty()) return true;

#ifdef Q_OS_WIN
    if (canonicalPath.length() == 3 && canonicalPath[2] == '/')
        return false;

    QStringList systemPatterns = {
        "/windows", "/program files", "/program files (x86)",
        "/$recycle.bin", "/system volume information",
        "/programdata", "/users/all users", "/users/default",
        "/inetpub", "/recovery"
    };
    QString lowerPath = canonicalPath.toLower();
    for (const QString &pattern : systemPatterns) {
        if (lowerPath.startsWith(pattern) || lowerPath.contains(pattern))
            return true;
    }
#else
    QStringList systemDirs = {
        "/bin", "/boot", "/dev", "/etc", "/lib", "/lib64",
        "/proc", "/root", "/run", "/sbin", "/sys", "/tmp",
        "/usr", "/var", "/snap", "/srv", "/opt", "/media"
    };
    for (const QString &sysDir : systemDirs) {
        if (canonicalPath.startsWith(sysDir))
            return true;
    }
#endif
    return false;
}

void FileScanner::waitIfPaused()
{
    if (m_paused.loadRelaxed()) {
        QMutexLocker locker(&m_pauseMutex);
        m_pauseCondition.wait(&m_pauseMutex);
    }
}

void FileScanner::collectFiles()
{
    m_filesBySize.clear();
    m_totalFiles = 0;

    QHash<QString, bool> systemDirCache;

    for (const QString &rootPath : m_paths) {
        if (m_cancelled.loadRelaxed()) return;

        bool excluded = false;
        for (const QString &excl : m_exclusionPaths) {
            if (rootPath == excl || rootPath.startsWith(excl + QDir::separator())) {
                excluded = true;
                break;
            }
        }
        if (excluded) continue;

        bool rootIsSystem = systemDirCache.value(rootPath, false);
        if (!systemDirCache.contains(rootPath)) {
            rootIsSystem = isSystemDirectory(rootPath);
            systemDirCache.insert(rootPath, rootIsSystem);
        }
        if (rootIsSystem) continue;

        QDirIterator it(rootPath,
                        QDir::Files | QDir::Hidden | QDir::NoSymLinks | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);

        while (it.hasNext()) {
            if (m_cancelled.loadRelaxed()) return;
            waitIfPaused();

            it.next();
            QFileInfo info = it.fileInfo();

            QString dirPath = info.absolutePath();
            bool dirIsSystem = systemDirCache.value(dirPath, false);
            if (!systemDirCache.contains(dirPath)) {
                dirIsSystem = isSystemDirectory(dirPath);
                systemDirCache.insert(dirPath, dirIsSystem);
            }
            if (dirIsSystem) continue;

            if (info.size() <= 0) continue;

            m_filesBySize[info.size()].append(info);
            m_totalFiles++;

            if (m_totalFiles % 500 == 0) {
                emit collectionProgress(m_totalFiles);
            }
        }

        emit pathFullyCollected(rootPath);
    }

    emit collectionProgress(m_totalFiles);
}

QString FileScanner::computeQuickHash(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return QString();

    QByteArray data = file.read(QUICK_HASH_SIZE);
    file.close();
    return QString(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

QString FileScanner::computeFullHash(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return QString();

    QCryptographicHash hash(QCryptographicHash::Sha256);
    char buffer[CHUNK_SIZE];
    while (!file.atEnd()) {
        if (m_cancelled.loadRelaxed()) return QString();
        waitIfPaused();

        qint64 bytesRead = file.read(buffer, CHUNK_SIZE);
        if (bytesRead > 0) {
            hash.addData(buffer, bytesRead);
        }
    }
    file.close();
    return QString(hash.result().toHex());
}

void FileScanner::processDuplicates()
{
    m_results.clear();
    m_processedFiles = 0;

    QElapsedTimer emitTimer;
    emitTimer.start();

    qint64 totalWork = 0;
    for (auto sizeIt = m_filesBySize.begin(); sizeIt != m_filesBySize.end(); ++sizeIt) {
        totalWork += sizeIt.value().size();
    }
    qint64 workDone = 0;

    // Process largest files first so they appear naturally at top of table
    for (auto sizeIt = m_filesBySize.constEnd(); sizeIt != m_filesBySize.constBegin(); ) {
        --sizeIt;
        if (m_cancelled.loadRelaxed()) return;
        waitIfPaused();

        const QList<QFileInfo> &files = sizeIt.value();
        if (files.size() < 2) {
            workDone += files.size();
            int percent = totalWork > 0 ? static_cast<int>((workDone * 100) / totalWork) : 0;
            emit progressChanged(percent, workDone, totalWork);
            continue;
        }

        // Phase 2: Compute quick hashes in parallel
        QList<QPair<QString, QFileInfo>> quickHashResults;
        QList<QFuture<QString>> futures;
        futures.reserve(files.size());
        for (const QFileInfo &info : files) {
            futures.append(QtConcurrent::run([this, info]() {
                return computeQuickHash(info.absoluteFilePath());
            }));
        }
        for (int i = 0; i < futures.size(); ++i) {
            futures[i].waitForFinished();
            if (m_cancelled.loadRelaxed()) return;
            QString qh = futures[i].result();
            if (!qh.isEmpty()) {
                quickHashResults.append(qMakePair(qh, files[i]));
            }
            workDone++;
        }
        int percent = totalWork > 0 ? static_cast<int>((workDone * 100) / totalWork) : 0;
        emit progressChanged(percent, workDone, totalWork);

        // Group by quick hash
        QMap<QString, QList<QFileInfo>> quickHashMap;
        for (const auto &pair : quickHashResults) {
            quickHashMap[pair.first].append(pair.second);
        }

        // Phase 3: For files with same quick hash, verify with full hash in parallel
        for (auto qhIt = quickHashMap.begin(); qhIt != quickHashMap.end(); ++qhIt) {
            if (m_cancelled.loadRelaxed()) return;
            waitIfPaused();

            const QList<QFileInfo> &potentialDupes = qhIt.value();
            if (potentialDupes.size() < 2) continue;

            QList<QFuture<QString>> fullFutures;
            fullFutures.reserve(potentialDupes.size());
            for (const QFileInfo &info : potentialDupes) {
                fullFutures.append(QtConcurrent::run([this, info]() {
                    return computeFullHash(info.absoluteFilePath());
                }));
            }

            QMap<QString, QList<QFileInfo>> fullHashMap;
            for (int i = 0; i < fullFutures.size(); ++i) {
                fullFutures[i].waitForFinished();
                if (m_cancelled.loadRelaxed()) return;
                QString fh = fullFutures[i].result();
                if (!fh.isEmpty()) {
                    fullHashMap[fh].append(potentialDupes[i]);
                }
                workDone++;
            }
            int percent2 = totalWork > 0 ? static_cast<int>((workDone * 100) / totalWork) : 0;
            emit progressChanged(percent2, workDone, totalWork);

            // Create DuplicateGroups
            for (auto fhIt = fullHashMap.begin(); fhIt != fullHashMap.end(); ++fhIt) {
                const QList<QFileInfo> &confirmedDupes = fhIt.value();
                if (confirmedDupes.size() >= 2) {
                    DuplicateGroup group;
                    group.setReferenceFile(confirmedDupes.first());
                    for (int i = 1; i < confirmedDupes.size(); ++i) {
                        group.addDuplicate(confirmedDupes[i]);
                    }
                    m_results.append(group);
                    if (m_intermediateInterval > 0) {
                        qint64 elapsed = emitTimer.elapsed();
                        if (elapsed < m_intermediateInterval) {
                            QThread::msleep(m_intermediateInterval - elapsed);
                        }
                    }
                    emitTimer.restart();
                    emit intermediateResult(group);
                }
            }
        }
    }

    // Free the large file-info map to reclaim memory
    m_filesBySize.clear();

    // Final throttling delay (all groups already emitted individually above)
    if (m_intermediateInterval > 0 && !m_results.isEmpty()) {
        qint64 elapsed = emitTimer.elapsed();
        if (elapsed < m_intermediateInterval) {
            QThread::msleep(m_intermediateInterval - elapsed);
        }
    }
    // No final emit needed — each group was already emitted during creation
}
