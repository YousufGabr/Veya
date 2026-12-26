// .wbshare bundle codec and asset verification, shared by src/cloud and src/fakes/cloud.
#pragma once
#include "Cloud.h"

namespace wb {

inline constexpr qsizetype ShareMagicSize = 8;
inline constexpr quint8 ShareFormatVersion = 1;
inline constexpr qsizetype MaxShareUncompressedBytes = 32 * 1024 * 1024;  // 32 MiB
inline constexpr qint64 MaxShareAssetBytes = 15 * 1024 * 1024;           // 15 MiB
inline constexpr qsizetype MaxShareTitleChars = 120;
inline constexpr qsizetype MaxShareObjects = 200'000;
inline constexpr qsizetype MaxShareAssets = 10'000;

bool isAllowedShareMime(const QString& mime);
bool verifyAssetBytes(const QByteArray& data, const AssetHash& expectedHash, const QString& mime,
                      qint64 maxBytes = MaxShareAssetBytes);

Result<QByteArray> encodeShareBundle(const BoardSnapshot& snapshot, const AssetMap& assets);
Result<ShareBundle> decodeShareBundle(const QByteArray& bytes);

// Canonical content hashes ignoring timestamps and revision counters so undo/redo cancels out cleanly.
QByteArray objectContentHash(const Object& o);
QByteArray boardContentHash(const QString& title, const BoardStyle& style, const QByteArray& objectsXor);
QByteArray shareContentHash(const BoardSnapshot& snap);

}  // namespace wb
