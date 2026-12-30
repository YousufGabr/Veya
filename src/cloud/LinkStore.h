// Persists multi-group share links (localBoardId -> BoardShareLink[]) atomically in cloud-links.json.
#pragma once
#include "Cloud.h"
#include <QHash>
#include <QSet>

namespace wb {

class LinkStore {
public:
    explicit LinkStore(QString filePath = {});

    static QString defaultFilePath();

    QString filePath() const { return m_filePath; }
    QVector<BoardShareLink> linksForBoard(QUuid localBoardId) const;

    QSet<QString> sharedBoardsOfGroup(const QString& groupId) const;

    void upsert(const BoardShareLink& link);
    QVector<QUuid> removeBySharedBoardId(const QString& sharedBoardId);
    QVector<QUuid> removeByGroupId(const QString& groupId);
    QVector<QUuid> clear();

    QUuid copiedBoardId(const QString& sourceKey) const;
    void setCopiedBoardId(const QString& sourceKey, QUuid localBoardId);
    void removeCopiedSource(const QString& sourceKey);

private:
    void load();
    bool save() const;

    QString m_filePath;
    QHash<QUuid, QVector<BoardShareLink>> m_links;
    QHash<QString, QUuid> m_copies;  // sourceKey ("shared:<bid>" or "live:<code>") -> localBoardId
};

}  // namespace wb
