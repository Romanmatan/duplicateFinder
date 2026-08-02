#ifndef FILESCANNER_H
#define FILESCANNER_H

#include <QObject>
#include <QStringList>
#include <QList>
#include <QMap>
#include <QMutex>
#include <QWaitCondition>
#include <QCryptographicHash>
#include <QAtomicInt>
#include <QtConcurrentRun>
#include <QFuture>
#include "duplicategroup.h"

class FileScanner : public QObject
{
    Q_OBJECT

public:
    explicit FileScanner(QObject *parent = nullptr);

    void setScanPaths(const QStringList &paths);
    void setExclusionPaths(const QStringList &paths);
    void setIntermediateInterval(int ms) { m_intermediateInterval = ms; }
    QList<DuplicateGroup> results() const;
    bool isPaused() const { return m_paused.loadRelaxed(); }
    bool isRunning() const { return m_running.loadRelaxed(); }
    qint64 totalFiles() const { return m_totalFiles; }

public slots:
    void startScan();
    void pause();
    void resume();
    void cancel();

signals:
    void progressChanged(int percent, qint64 processedFiles, qint64 totalFiles);
    void scanFinished();
    void scanPaused();
    void scanResumed();
    void scanCancelled();
    void scanError(const QString &error);
    void intermediateResult(const DuplicateGroup &group);
    void collectionProgress(qint64 filesFound);
    void pathFullyCollected(const QString &path);

private:
    void collectFiles();
    void processDuplicates();
    bool isSystemDirectory(const QString &path) const;
    void waitIfPaused();

    QString computeQuickHash(const QString &filePath);
    QString computeFullHash(const QString &filePath);

    QStringList m_paths;
    QStringList m_exclusionPaths;
    QList<DuplicateGroup> m_results;

    QMap<qint64, QList<QFileInfo>> m_filesBySize;

    qint64 m_totalFiles = 0;
    qint64 m_processedFiles = 0;
    QAtomicInt m_cancelled;
    QAtomicInt m_paused;
    QAtomicInt m_running;
    QWaitCondition m_pauseCondition;
    QMutex m_mutex;
    QMutex m_pauseMutex;
    int m_intermediateInterval = 0;
};

#endif // FILESCANNER_H
