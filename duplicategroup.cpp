#include "duplicategroup.h"
#include <algorithm>

void DuplicateGroup::setReferenceFile(const QFileInfo &info)
{
    m_fileName = info.fileName();
    m_size = info.size();
    m_creationDate = info.birthTime();
    if (!m_creationDate.isValid())
        m_creationDate = info.metadataChangeTime();

    m_files.clear();
    DuplicateFile df;
    df.filePath = info.absoluteFilePath();
    df.fileName = info.fileName();
    df.size = info.size();
    df.creationDate = m_creationDate;
    m_files.append(df);
}

void DuplicateGroup::addDuplicate(const QFileInfo &info)
{
    DuplicateFile df;
    df.filePath = info.absoluteFilePath();
    df.fileName = info.fileName();
    df.size = info.size();
    QDateTime dt = info.birthTime();
    if (!dt.isValid())
        dt = info.metadataChangeTime();
    df.creationDate = dt;
    m_files.append(df);

    // Sort by creation date ascending (older first)
    std::sort(m_files.begin(), m_files.end(),
              [](const DuplicateFile &a, const DuplicateFile &b) {
                  return a.creationDate < b.creationDate;
              });
}