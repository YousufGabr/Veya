#include "Paths.h"
#include "Branding.h"
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace wb {

Paths Paths::portableIn(const QString& programFolder) {
    const QString data = normalized(programFolder + QStringLiteral("/Data"));
    return {data + QStringLiteral("/settings.json"), data, data + QStringLiteral("/Boards"), true};
}

Paths Paths::detect(const QString& programFolder) {
    if (QFileInfo::exists(programFolder + QStringLiteral("/portable.ini"))) return portableIn(programFolder);
    Paths p;
    p.settingsFile = normalized(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)) + QStringLiteral("/settings.json");
    p.data = normalized(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    // Qt's test mode does not redirect the documents folder.
    if (QStandardPaths::isTestModeEnabled()) { p.defaultFolder = p.data + QStringLiteral("/Boards"); return p; }
    const QString documents = normalized(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    p.defaultFolder = documents + QStringLiteral("/" WB_FOLDER_NAME);
    p.oldFolder = documents + QStringLiteral("/" WB_OLD_FOLDER_NAME);
    return p;
}

QString Paths::toStored(const QString& path) const {
    if (!portable || path.isEmpty()) return path;
    const QString n = normalized(path);
    return n.startsWith(data + u'/', Qt::CaseInsensitive) ? QStringLiteral("./") + n.mid(data.size() + 1) : n;
}
QString Paths::fromStored(const QString& path) const {
    if (path.isEmpty()) return {};
    return normalized(portable && path.startsWith(QStringLiteral("./")) ? data + path.mid(1) : path);
}

QString cleanTitle(const QString& t) {
    QString s = t.simplified().left(200);
    if (!s.isEmpty() && s.back().isHighSurrogate()) s.chop(1);
    return s.trimmed();
}

QString fileNameFor(const QString& title, const QString& folder) {
    QString s;
    for (QChar c : title)
        s += c.unicode() < 32 || c.unicode() == 127 || QStringLiteral("<>:\"/\\|?*").contains(c) ? QChar(u' ') : c;
    s = s.simplified().left(std::clamp<qsizetype>(230 - folder.size(), 16, 100));   // paths have 260 characters
    if (!s.isEmpty() && s.back().isHighSurrogate()) s.chop(1);
    while (s.endsWith(u'.') || s.endsWith(u' ')) s.chop(1);
    const QString stem = s.section(u'.', 0, 0).trimmed().toUpper();
    static const QStringList reserved{QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"), QStringLiteral("NUL"),
                                      QStringLiteral("CONIN$"), QStringLiteral("CONOUT$")};
    const bool port = stem.size() == 4 && (stem.startsWith(QStringLiteral("COM")) || stem.startsWith(QStringLiteral("LPT")))
                      && QStringLiteral("0123456789\u00b9\u00b2\u00b3").contains(stem[3]);
    if (port || reserved.contains(stem)) s.prepend(u'_');
    return s.isEmpty() ? QStringLiteral("Board") : s;
}

QString unusedPath(const QString& folder, const QString& name, const QString& ignore) {
    for (int i = 1;; ++i) {
        const QString p = folder + u'/' + name + (i > 1 ? QStringLiteral(" (%1)").arg(i) : QString()) + QStringLiteral("." WB_FILE_EXTENSION);
        // A write-ahead log without its board must not attach itself to a new one.
        if (samePath(p, ignore) || (!QFileInfo::exists(p) && !QFileInfo::exists(p + QStringLiteral("-wal")))) return p;
    }
}

QString normalized(const QString& path) {
    return path.isEmpty() ? QString() : QDir::cleanPath(QDir(QDir::fromNativeSeparators(path)).absolutePath());
}
bool samePath(const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) == 0; }
bool isInside(const QString& path, const QString& folder) { return samePath(path.left(path.lastIndexOf(u'/')), folder); }

}  // namespace wb
