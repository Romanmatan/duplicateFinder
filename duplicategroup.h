#ifndef DUPLICATEGROUP_H
#define DUPLICATEGROUP_H

#include <QString>
#include <QDateTime>
#include <QList>
#include <QFileInfo>
#include <QDataStream>
#include <QTableWidgetItem>

struct DuplicateFile {
    QString filePath;
    QString fileName;
    qint64 size;
    QDateTime creationDate;
};
Q_DECLARE_METATYPE(DuplicateFile)

class DuplicateGroup
{
public:
    DuplicateGroup() : m_size(0), m_opened(false), m_marked(false), m_needsAttention(false) {}

    void setReferenceFile(const QFileInfo &info);
    void addDuplicate(const QFileInfo &info);

    qint64 size() const { return m_size; }
    int duplicateCount() const { return m_files.size(); }
    QString fileName() const { return m_fileName; }
    QDateTime creationDate() const { return m_creationDate; }
    QList<DuplicateFile> files() const { return m_files; }

    bool isOpened() const { return m_opened; }
    void setOpened(bool v) { m_opened = v; }
    bool isMarked() const { return m_marked; }
    void setMarked(bool v) { m_marked = v; }
    bool isNeedsAttention() const { return m_needsAttention; }
    void setNeedsAttention(bool v) { m_needsAttention = v; }

private:
    qint64 m_size;
    QString m_fileName;
    QDateTime m_creationDate;
    QList<DuplicateFile> m_files;
    bool m_opened;
    bool m_marked;
    bool m_needsAttention;
};

Q_DECLARE_METATYPE(DuplicateGroup)

class NumericTableWidgetItem : public QTableWidgetItem
{
public:
    explicit NumericTableWidgetItem(qint64 value, const QString &text)
        : QTableWidgetItem(text), m_value(value) {}

    bool operator<(const QTableWidgetItem &other) const override
    {
        const NumericTableWidgetItem *otherNum = dynamic_cast<const NumericTableWidgetItem *>(&other);
        if (otherNum)
            return m_value < otherNum->m_value;
        return QTableWidgetItem::operator<(other);
    }

private:
    qint64 m_value;
};

#endif // DUPLICATEGROUP_H