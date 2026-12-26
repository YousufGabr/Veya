#include "ExifStrip.h"
#include <QCryptographicHash>
#include <QHash>
#include <cstring>

namespace wb {
namespace {

quint16 readBe16(const unsigned char* p) {
    return static_cast<quint16>((static_cast<quint16>(p[0]) << 8) | p[1]);
}

quint32 readBe32(const unsigned char* p) {
    return (static_cast<quint32>(p[0]) << 24)
         | (static_cast<quint32>(p[1]) << 16)
         | (static_cast<quint32>(p[2]) << 8)
         | static_cast<quint32>(p[3]);
}

quint32 readLe32(const unsigned char* p) {
    return static_cast<quint32>(p[0])
         | (static_cast<quint32>(p[1]) << 8)
         | (static_cast<quint32>(p[2]) << 16)
         | (static_cast<quint32>(p[3]) << 24);
}

void writeLe32(char* p, quint32 v) {
    p[0] = static_cast<char>(v & 0xFFu);
    p[1] = static_cast<char>((v >> 8) & 0xFFu);
    p[2] = static_cast<char>((v >> 16) & 0xFFu);
    p[3] = static_cast<char>((v >> 24) & 0xFFu);
}

QByteArray stripJpeg(const QByteArray& data) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.constData());
    const qsizetype size = data.size();
    if (size < 4 || bytes[0] != 0xFF || bytes[1] != 0xD8) {
        return data;
    }

    QByteArray out;
    out.reserve(size);
    out.append(data.constData(), 2);  // SOI

    qsizetype pos = 2;
    while (pos < size) {
        // Expect 0xFF marker prefix (skip any fill 0xFF bytes)
        if (bytes[pos] != 0xFF) {
            return data;  // malformed structure
        }
        while (pos < size && bytes[pos] == 0xFF) {
            ++pos;
        }
        if (pos >= size) {
            return data;
        }
        const unsigned char marker = bytes[pos++];

        if (marker == 0xD9) {  // EOI
            out.append(static_cast<char>(0xFF));
            out.append(static_cast<char>(0xD9));
            return out;
        }
        if (marker == 0xDA) {  // SOS: copy marker + entropy scan + remainder verbatim
            out.append(static_cast<char>(0xFF));
            out.append(static_cast<char>(0xDA));
            out.append(data.constData() + pos, size - pos);
            return out;
        }
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            // Standalone marker without length
            out.append(static_cast<char>(0xFF));
            out.append(static_cast<char>(marker));
            continue;
        }

        if (pos + 2 > size) {
            return data;
        }
        const quint16 segLen = readBe16(bytes + pos);
        if (segLen < 2 || pos + segLen > size) {
            return data;
        }

        const unsigned char* payload = bytes + pos + 2;
        const qsizetype payloadLen = static_cast<qsizetype>(segLen) - 2;

        bool strip = false;
        if (marker == 0xFE) {
            // COM comment segment
            strip = true;
        } else if (marker == 0xE1) {
            // APP1: EXIF / GPS / XMP
            strip = true;
        } else if (marker == 0xE2) {
            // Keep ICC color profile in APP2; strip other APP2 payloads
            const bool isIcc = payloadLen >= 12
                && std::memcmp(payload, "ICC_PROFILE\0", 12) == 0;
            strip = !isIcc;
        } else if (marker == 0xEE) {
            // Keep Adobe color-transform APP14 marker when present; strip anything else
            const bool isAdobe = payloadLen >= 5
                && std::memcmp(payload, "Adobe", 5) == 0;
            strip = !isAdobe;
        } else if (marker >= 0xE3 && marker <= 0xEF) {
            // APP3..APP15 (IPTC, Photoshop IRB, etc.)
            strip = true;
        }

        if (!strip) {
            out.append(static_cast<char>(0xFF));
            out.append(static_cast<char>(marker));
            out.append(data.constData() + pos, segLen);
        }
        pos += segLen;
    }

    return data;  // never hit SOS/EOI; return original untouched
}

QByteArray stripPng(const QByteArray& data) {
    static constexpr unsigned char Sig[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.constData());
    const qsizetype size = data.size();
    if (size < 8 || std::memcmp(bytes, Sig, 8) != 0) {
        return data;
    }

    QByteArray out;
    out.reserve(size);
    out.append(data.constData(), 8);

    qsizetype pos = 8;
    bool sawIend = false;
    while (pos < size) {
        if (size - pos < 12) {
            return data;  // truncated chunk header/CRC
        }
        const quint64 chunkLen = readBe32(bytes + pos);
        const char* type = data.constData() + pos + 4;
        const quint64 totalChunk = 12ULL + chunkLen;
        if (totalChunk > static_cast<quint64>(size - pos)) {
            return data;
        }

        const bool isMeta = std::memcmp(type, "tEXt", 4) == 0
                         || std::memcmp(type, "zTXt", 4) == 0
                         || std::memcmp(type, "iTXt", 4) == 0
                         || std::memcmp(type, "eXIf", 4) == 0
                         || std::memcmp(type, "tIME", 4) == 0;

        if (!isMeta) {
            out.append(data.constData() + pos, static_cast<qsizetype>(totalChunk));
        }
        pos += static_cast<qsizetype>(totalChunk);

        if (std::memcmp(type, "IEND", 4) == 0) {
            sawIend = true;
            break;
        }
    }

    return sawIend ? out : data;
}

QByteArray stripWebp(const QByteArray& data) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.constData());
    const qsizetype size = data.size();
    if (size < 12
        || std::memcmp(bytes, "RIFF", 4) != 0
        || std::memcmp(bytes + 8, "WEBP", 4) != 0) {
        return data;
    }

    QByteArray out;
    out.reserve(size);
    out.append(data.constData(), 12);

    qsizetype pos = 12;
    qsizetype vp8xFlagsOffset = -1;
    bool strippedExif = false;
    bool strippedXmp = false;

    while (pos < size) {
        if (size - pos < 8) {
            return data;
        }
        const char* fourcc = data.constData() + pos;
        const quint64 chunkSize = readLe32(bytes + pos + 4);
        const quint64 paddedSize = chunkSize + (chunkSize & 1ULL);
        if (8ULL + paddedSize > static_cast<quint64>(size - pos)) {
            return data;
        }

        if (std::memcmp(fourcc, "EXIF", 4) == 0) {
            strippedExif = true;
        } else if (std::memcmp(fourcc, "XMP ", 4) == 0) {
            strippedXmp = true;
        } else {
            if (std::memcmp(fourcc, "VP8X", 4) == 0 && chunkSize >= 10) {
                vp8xFlagsOffset = out.size() + 8;
            }
            out.append(data.constData() + pos, static_cast<qsizetype>(8ULL + paddedSize));
        }

        pos += static_cast<qsizetype>(8ULL + paddedSize);
    }

    if (!strippedExif && !strippedXmp) {
        return data;
    }

    if (vp8xFlagsOffset >= 0 && vp8xFlagsOffset < out.size()) {
        unsigned char flags = static_cast<unsigned char>(out[vp8xFlagsOffset]);
        if (strippedExif) flags &= static_cast<unsigned char>(~0x08u);
        if (strippedXmp) flags &= static_cast<unsigned char>(~0x04u);
        out[vp8xFlagsOffset] = static_cast<char>(flags);
    }

    const quint32 riffPayloadSize = static_cast<quint32>(out.size() - 8);
    writeLe32(out.data() + 4, riffPayloadSize);
    return out;
}

}  // namespace

QByteArray stripAssetMetadata(const QByteArray& data, const QString& mime) {
    if (mime == QLatin1String("image/jpeg")) {
        return stripJpeg(data);
    }
    if (mime == QLatin1String("image/png")) {
        return stripPng(data);
    }
    if (mime == QLatin1String("image/webp")) {
        return stripWebp(data);
    }
    return data;
}

void prepareUploadPayload(const BoardSnapshot& inSnap, const AssetMap& inAssets,
                          BoardSnapshot& outSnap, AssetMap& outAssets) {
    outSnap = inSnap;
    outAssets.clear();

    QHash<AssetHash, AssetHash> hashRemap;
    for (auto it = inAssets.constBegin(); it != inAssets.constEnd(); ++it) {
        const QByteArray stripped = stripAssetMetadata(it->first, it->second);
        const AssetHash newHash = (stripped == it->first)
            ? it.key()
            : QCryptographicHash::hash(stripped, QCryptographicHash::Sha256);
        outAssets.insert(newHash, {stripped, it->second});
        if (newHash != it.key()) {
            hashRemap.insert(it.key(), newHash);
        }
    }

    if (hashRemap.isEmpty()) {
        return;
    }

    for (auto& objPtr : outSnap.objects) {
        if (!objPtr) continue;
        if (const auto* img = objPtr->as<ImageData>()) {
            if (const auto it = hashRemap.constFind(img->asset); it != hashRemap.constEnd()) {
                auto copy = std::make_shared<Object>(*objPtr);
                std::get<ImageData>(copy->data).asset = it.value();
                objPtr = std::move(copy);
            }
        } else if (const auto* pdf = objPtr->as<PdfPageData>()) {
            if (const auto it = hashRemap.constFind(pdf->asset); it != hashRemap.constEnd()) {
                auto copy = std::make_shared<Object>(*objPtr);
                std::get<PdfPageData>(copy->data).asset = it.value();
                objPtr = std::move(copy);
            }
        }
    }
}

}  // namespace wb
