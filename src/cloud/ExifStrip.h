// Strips EXIF/XMP/GPS/text metadata from image assets prior to cloud upload without re-encoding pixels.
#pragma once
#include "Storage.h"

namespace wb {

// Returns a metadata-stripped copy for JPEG, PNG, and WebP; returns input unchanged for other formats or malformed data.
QByteArray stripAssetMetadata(const QByteArray& data, const QString& mime);

// Produces upload copies of snapshot and assets with metadata stripped and object asset hashes remapped.
// Original local snapshot and assets are never modified.
void prepareUploadPayload(const BoardSnapshot& inSnap, const AssetMap& inAssets,
                          BoardSnapshot& outSnap, AssetMap& outAssets);

}  // namespace wb
