#include "LinkStore.h"
#include "CredentialStore.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

namespace wb {

QString LinkStore::defaultFilePath() {
    if (CredentialStore::detectPortableMode()) {
        const QString appDir = QCoreApplication::applicationDirPath();
        return QDir::cleanPath(appDir + QStringLiteral("/Data/cloud-links.json"));
    }
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir::cleanPath(dataDir + QStringLiteral("/cloud-links.json"));
}

LinkStore::LinkStore(QString filePath)
    : m_filePath(filePath.isEmpty() ? defaultFilePath() : std::move(filePath)) {
    load();
}

QVector<BoardShareLink> LinkStore::linksForBoard(QUuid localBoardId) const {
    return m_links.value(localBoardId);
}

void LinkStore::upsert(const BoardShareLink& link) {
    if (link.localBoardId.isNull() || link.groupId.isEmpty() || link.sharedBoardId.isEmpty()) {
        return;
    }
    auto& list = m_links[link.localBoardId];
    bool updated = false;
    for (auto& existing : list) {
        if (existing.groupId == link.groupId && existing.sharedBoardId == link.sharedBoardId) {
            existing = link;
            updated = true;
            break;
        }
    }
    if (!updated) {
        list.append(link);
    }
    save();
}

QSet<QString> LinkStore::sharedBoardsOfGroup(const QString& groupId) const {
    QSet<QString> out;
    for (const auto& list : m_links) {
        for (const BoardShareLink& l : list) if (l.groupId == groupId) out.insert(l.sharedBoardId);
    }
    return out;
}

QVector<QUuid> LinkStore::removeBySharedBoardId(const QString& sharedBoardId) {
    QVector<QUuid> changed;
    for (auto it = m_links.begin(); it != m_links.end();) {
        auto& list = it.value();
        const auto oldSize = list.size();
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const BoardShareLink& l) { return l.sharedBoardId == sharedBoardId; }),
                   list.end());
        if (list.size() != oldSize) {
            changed.append(it.key());
        }
        if (list.isEmpty()) {
            it = m_links.erase(it);
        } else {
            ++it;
        }
    }
    bool dirty = !changed.isEmpty();
    if (m_copies.remove(QStringLiteral("shared:%1").arg(sharedBoardId))) {
        dirty = true;
    }
    if (dirty) {
        save();
    }
    return changed;
}

QVector<QUuid> LinkStore::removeByGroupId(const QString& groupId) {
    QVector<QUuid> changed;
    for (auto it = m_links.begin(); it != m_links.end();) {
        auto& list = it.value();
        const auto oldSize = list.size();
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const BoardShareLink& l) { return l.groupId == groupId; }),
                   list.end());
        if (list.size() != oldSize) {
            changed.append(it.key());
        }
        if (list.isEmpty()) {
            it = m_links.erase(it);
        } else {
            ++it;
        }
    }
    if (!changed.isEmpty()) {
        save();
    }
    return changed;
}

QVector<QUuid> LinkStore::clear() {
    QVector<QUuid> changed = m_links.keys();
    const bool hadCopies = !m_copies.isEmpty();
    m_links.clear();
    m_copies.clear();
    if (!changed.isEmpty() || hadCopies || QFileInfo::exists(m_filePath)) {
        save();
    }
    return changed;
}

QUuid LinkStore::copiedBoardId(const QString& sourceKey) const {
    return m_copies.value(sourceKey);
}

void LinkStore::setCopiedBoardId(const QString& sourceKey, QUuid localBoardId) {
    if (sourceKey.isEmpty()) return;
    if (localBoardId.isNull()) {
        removeCopiedSource(sourceKey);
        return;
    }
    if (m_copies.value(sourceKey) == localBoardId) return;
    m_copies.insert(sourceKey, localBoardId);
    save();
}

void LinkStore::removeCopiedSource(const QString& sourceKey) {
    if (m_copies.remove(sourceKey)) {
        save();
    }
}

void LinkStore::load() {
    m_links.clear();
    m_copies.clear();
    QFile f(m_filePath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        return;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return;
    }
    const QJsonObject root = doc.object();
    const QJsonObject boards = root.value(QStringLiteral("boards")).toObject();
    for (auto it = boards.constBegin(); it != boards.constEnd(); ++it) {
        const QUuid localId = QUuid::fromString(it.key());
        if (localId.isNull() || !it.value().isArray()) {
            continue;
        }
        QVector<BoardShareLink> list;
        const QJsonArray arr = it.value().toArray();
        for (const QJsonValue& val : arr) {
            if (!val.isObject()) continue;
            const QJsonObject obj = val.toObject();
            BoardShareLink link;
            link.localBoardId = localId;
            link.groupId = obj.value(QStringLiteral("groupId")).toString();
            link.groupName = obj.value(QStringLiteral("groupName")).toString();
            link.sharedBoardId = obj.value(QStringLiteral("sharedBoardId")).toString();
            link.version = obj.value(QStringLiteral("version")).toInt(1);
            link.uploadedModified = static_cast<qint64>(obj.value(QStringLiteral("uploadedModified")).toDouble(0));
            link.uploadedTitle = obj.value(QStringLiteral("uploadedTitle")).toString();
            const QByteArray hash = QByteArray::fromHex(
                obj.value(QStringLiteral("uploadedHash")).toString().toLatin1());
            if (hash.size() == 32) {
                link.uploadedHash = hash;
            }
            if (!link.groupId.isEmpty() && !link.sharedBoardId.isEmpty()) {
                list.append(link);
            }
        }
        if (!list.isEmpty()) {
            m_links.insert(localId, std::move(list));
        }
    }
    const QJsonObject copies = root.value(QStringLiteral("copies")).toObject();
    for (auto it = copies.constBegin(); it != copies.constEnd(); ++it) {
        if (it.key().isEmpty() || !it.value().isString()) continue;
        const QUuid localId = QUuid::fromString(it.value().toString());
        if (!localId.isNull()) {
            m_copies.insert(it.key(), localId);
        }
    }
}

bool LinkStore::save() const {
    const QFileInfo fi(m_filePath);
    if (!QDir().mkpath(fi.absolutePath())) {
        return false;
    }

    QJsonObject boards;
    for (auto it = m_links.constBegin(); it != m_links.constEnd(); ++it) {
        QJsonArray arr;
        for (const BoardShareLink& link : it.value()) {
            QJsonObject obj;
            obj.insert(QStringLiteral("groupId"), link.groupId);
            obj.insert(QStringLiteral("groupName"), link.groupName);
            obj.insert(QStringLiteral("sharedBoardId"), link.sharedBoardId);
            obj.insert(QStringLiteral("version"), link.version);
            obj.insert(QStringLiteral("uploadedModified"), static_cast<double>(link.uploadedModified));
            obj.insert(QStringLiteral("uploadedTitle"), link.uploadedTitle);
            if (!link.uploadedHash.isEmpty()) {
                obj.insert(QStringLiteral("uploadedHash"), QString::fromLatin1(link.uploadedHash.toHex()));
            }
            arr.append(obj);
        }
        boards.insert(it.key().toString(QUuid::WithoutBraces), arr);
    }

    QJsonObject copies;
    for (auto it = m_copies.constBegin(); it != m_copies.constEnd(); ++it) {
        copies.insert(it.key(), it.value().toString(QUuid::WithoutBraces));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("boards"), boards);
    root.insert(QStringLiteral("copies"), copies);

    QSaveFile out(m_filePath);
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (out.write(payload) != payload.size()) {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

}  // namespace wb
