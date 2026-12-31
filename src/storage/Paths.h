// Where the app keeps its files, and file names for boards.
#pragma once
#include <QString>

namespace wb {

struct Paths {
    QString settingsFile;    // roaming app data, or Data\ in a portable copy
    QString data;            // backups, rescued boards, index: local app data, or Data\ in a portable copy
    QString defaultFolder;   // boards, unless the user chose another folder
    bool portable = false;
    QString oldFolder;       // the default folder of earlier versions; its boards move to the present one

    static Paths detect(const QString& programFolder);   // creates nothing
    static Paths portableIn(const QString& programFolder);
    QString backups() const { return data + QStringLiteral("/Backups"); }
    QString rescued() const { return data + QStringLiteral("/Rescued"); }
    QString temp() const { return data + QStringLiteral("/Temp"); }
    QString indexFile() const { return data + QStringLiteral("/library.json"); }
    QString moveFile() const { return data + QStringLiteral("/move.json"); }
    // A portable copy gets another drive letter on another computer, so paths inside Data\ are stored relative.
    QString toStored(const QString& path) const;
    QString fromStored(const QString& path) const;
};

QString cleanTitle(const QString&);                               // one line, trimmed, at most 200 characters
QString fileNameFor(const QString& title, const QString& folder); // valid on Windows, without extension
QString unusedPath(const QString& folder, const QString& name, const QString& ignore = {});  // adds " (2)" when taken
QString normalized(const QString& path);                          // absolute, with forward slashes
bool samePath(const QString&, const QString&);
bool isInside(const QString& path, const QString& folder);        // directly inside

}  // namespace wb
