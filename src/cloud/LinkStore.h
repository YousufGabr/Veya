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

private:
    void load();
    bool save() const;

    QString m_filePath;
    QHash<QUuid, QVector<BoardShareLink>> m_links;
};

}  // namespace wb
