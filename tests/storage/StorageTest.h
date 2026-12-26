// A library with private folders, and a second process.
#pragma once
#include "BoardFactory.h"
#include "Library.h"
#include "TestMain.h"
#include <QDirIterator>
#include <QElapsedTimer>
#include <QProcess>
#include <QSignalSpy>

namespace wbtest {
struct Place {                              // everything below one temporary folder
    QTemporaryDir dir;
    wb::Paths paths = wb::Paths::portableIn(dir.path());
    QString boards() const { return paths.defaultFolder; }
    QString file(const QString& name) const { return paths.defaultFolder + u'/' + name + QStringLiteral(".wboard"); }
    QStringList files(const QString& folder) const { return QDir(folder).entryList(QDir::Files | QDir::Hidden, QDir::Name); }
};
struct App {                                // one run of the app
    wb::Settings settings;
    wb::Library library;
    QStringList messages, trashed;
    explicit App(const Place& p) : App(p.paths) {}
    explicit App(const wb::Paths& p) : settings(p), library(p, settings) {
        QObject::connect(&library, &wb::IBoardLibrary::failed, &library, [this](const QString& m) { messages << m; });
        library.trash = [this](const QString& f) { trashed << f; return QFile::remove(f); };   // not the user's recycle bin
    }
    QUuid add(const wb::BoardSnapshot& s = {}, const wb::AssetMap& a = {}) {
        const auto r = library.add(s, a);
        if (!r) qFatal("add: %s", qPrintable(r.error));
        return *r.value;
    }
    QUuid create(const QString& title) {
        const auto r = library.create(title, settings.backgroundPresets().first().style, settings.penPresets().first().pens);
        if (!r) qFatal("create: %s", qPrintable(r.error));
        return *r.value;
    }
    std::shared_ptr<wb::BoardSession> open(QUuid id) {
        const auto r = library.open(id);
        if (!r.session) qWarning("open: %s", qPrintable(r.error));
        return std::dynamic_pointer_cast<wb::BoardSession>(r.session);
    }
    wb::BoardInfo info(QUuid id) {
        for (const auto& b : library.boards()) if (b.id == id) return b;
        return {};
    }
};
inline void addStroke(wb::Document& d, double x) { d.apply({QStringLiteral("add"), {{nullptr, stroke({x, 0}, {x + 50, 30})}}, {}, {}}); }
inline QVector<QByteArray> content(const wb::Document& d) {
    QVector<QByteArray> v;
    for (const auto& o : d.inOrder()) v << wb::encodeObject(*o);
    return v;
}
inline QByteArray bytes(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
inline bool setBytes(const QString& path, const QByteArray& b) { QFile f(path); return f.open(QIODevice::WriteOnly) && f.write(b) == b.size(); }

struct Helper : QProcess {
    explicit Helper(const QStringList& args, const QString& program = QCoreApplication::applicationDirPath() + QStringLiteral("/storage_helper.exe")) {
        setProcessChannelMode(QProcess::ForwardedErrorChannel);
        start(program, args);
        if (!waitForStarted()) qFatal("helper does not start: %s", qPrintable(errorString()));
    }
    ~Helper() override { if (state() != NotRunning) { kill(); waitForFinished(); } }
    // Waits for a line that starts with this text; returns the rest of it.
    std::optional<QByteArray> line(const QByteArray& start, int timeoutMs = 20000) {
        QElapsedTimer t; t.start();
        while (t.elapsed() < timeoutMs) {
            while (canReadLine()) { const QByteArray l = readLine().trimmed(); if (l.startsWith(start)) return l.mid(start.size()).trimmed(); }
            if (!waitForReadyRead(200) && state() == NotRunning && !canReadLine()) return {};
        }
        return {};
    }
};
}  // namespace wbtest
