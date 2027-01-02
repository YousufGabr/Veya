// Implemented by module "storage" (P01).
#pragma once
#include "Document.h"
#include <QHash>
#include <QImage>
#include <QPair>
#include <QStringList>

namespace wb {

class IAssetStore {            // thread-safe
public:
    virtual ~IAssetStore() = default;
    virtual AssetHash put(const QByteArray& data, const QString& mime) = 0;
    virtual QByteArray get(const AssetHash&) const = 0;  // empty if unknown
    virtual QString mime(const AssetHash&) const = 0;
    virtual bool pending(const AssetHash&) const { return false; }  // not here yet, but still expected
};

enum class SaveState { Saved, Saving, Failing };

class IBoardSession : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual QUuid boardId() const = 0;
    virtual bool readOnly() const = 0;
    virtual Document& document() = 0;
    virtual IAssetStore& assets() = 0;
    virtual QString title() const = 0;                 // change it with IBoardLibrary::rename
    virtual QVector<PenProfile> pens() const = 0;
    virtual void setPens(QVector<PenProfile>) = 0;     // 1 to MaxPens, otherwise ignored
    virtual Viewport viewport() const = 0;
    virtual void setViewport(Viewport) = 0;
    virtual void setThumbnail(const QImage&) = 0;
    virtual BoardSnapshot snapshot() const = 0;        // document plus current title, pens, view
    virtual SaveState saveState() const = 0;
    virtual QString saveError() const = 0;
    virtual bool saveCopyTo(const QString& path) = 0;
    virtual bool flush(int timeoutMs) = 0;             // true when everything is on disk
signals:
    void saveStateChanged();
    void titleChanged();
    void pensChanged();
};

struct BoardInfo {
    QUuid id;
    QString title, path;
    qint64 modified = 0;
    QByteArray thumbnail;      // PNG, so that long lists of boards stay small in memory; empty if there is none
    bool readOnly = false;
};
enum class OpenProblem { None, Missing, Damaged, InUse, Failed };
struct OpenResult {
    std::shared_ptr<IBoardSession> session;  // releasing the last pointer closes the board
    OpenProblem problem = OpenProblem::None;
    QString error;
};
using AssetMap = QHash<AssetHash, QPair<QByteArray, QString>>;  // hash -> data, mime

class IBoardLibrary : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual QString folder() const = 0;
    virtual QVector<BoardInfo> boards() const = 0;     // newest first
    virtual Result<QUuid> create(const QString& title, const BoardStyle&, const QVector<PenProfile>& pens) = 0;
    // Keeps the board id if it is set and unused, otherwise makes a new one. No pens: those of the default pen preset.
    virtual Result<QUuid> add(const BoardSnapshot&, const AssetMap&, const QByteArray& thumbnail = {}) = 0;
    // Replaces an existing closed board's file contents in place, keeping its board id.
    virtual Result<QUuid> replace(QUuid existingId, const BoardSnapshot&, const AssetMap&, const QByteArray& thumbnail = {}) = 0;
    virtual OpenResult open(QUuid) = 0;
    // The id of the board in this file, for open(). A file from outside the folder is copied into it, unless the
    // same board is there already and not older.
    virtual Result<QUuid> openFile(const QString& path) = 0;
    virtual bool rename(QUuid, const QString&) = 0;    // also for an open board
    virtual void remove(QUuid) = 0;                    // recycle bin, after a short delay
    virtual void undoRemove(QUuid) = 0;
    virtual void setFolder(const QString&, bool moveBoards) = 0;
    virtual std::optional<qint64> newestBackup(QUuid) const = 0;  // time, ms since 1970
    virtual Result<QUuid> restoreBackup(QUuid) = 0;    // the damaged file is kept beside it
    virtual void shutdown() = 0;                       // finish pending removals and writes
signals:
    void changed();
    void folderProgress(int done, int total);
    void failed(QString message);
};

class ISettings : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
#define WB_SETTING(Type, name, Name) \
    virtual Type name() const = 0;   \
    virtual void set##Name(Type) = 0;
    WB_SETTING(QString, storageFolder, StorageFolder)
    WB_SETTING(ToolId, mouseTool, MouseTool)                       // default Select
    WB_SETTING(ToolId, tabletTool, TabletTool)                     // default Draw
    WB_SETTING(bool, scribbleToErase, ScribbleToErase)             // default true
    WB_SETTING(ScribbleSensitivity, scribbleSensitivity, ScribbleSensitivity)  // default Normal
    WB_SETTING(bool, exportPattern, ExportPattern)                 // default false
    WB_SETTING(ThicknessPolicy, thicknessPolicy, ThicknessPolicy)  // default HandwritingOnly
    WB_SETTING(EraseMode, eraseMode, EraseMode)                    // default Normal
    WB_SETTING(float, eraserSizePx, EraserSizePx)                  // default 24 (diameter), 4 to 200
    WB_SETTING(bool, adaptiveEraser, AdaptiveEraser)               // default true
    WB_SETTING(TabletInput, tabletInput, TabletInput)              // default Automatic
    WB_SETTING(PenAction, penButton1, PenButton1)                  // default Select
    WB_SETTING(PenAction, penButton2, PenButton2)                  // default Select
    WB_SETTING(ThemeMode, theme, Theme)                            // default System
    WB_SETTING(bool, startupAnimation, StartupAnimation)           // default true
    WB_SETTING(QVector<QRgb>, recentColors, RecentColors)          // newest first, at most 8
    WB_SETTING(QStringList, recentEmoji, RecentEmoji)              // newest first, at most 24
    WB_SETTING(TextRun, textFormat, TextFormat)                    // last used in text boxes; without text and color
    WB_SETTING(TextRun, noteFormat, NoteFormat)                    // the same for sticky notes
    WB_SETTING(QString, windowPlace, WindowPlace)                  // only the interface knows its meaning
    WB_SETTING(QVector<BackgroundPreset>, backgroundPresets, BackgroundPresets)  // never empty
    WB_SETTING(QUuid, defaultBackgroundPreset, DefaultBackgroundPreset)          // always one of them
    WB_SETTING(QVector<PenPreset>, penPresets, PenPresets)                       // never empty
    WB_SETTING(QUuid, defaultPenPreset, DefaultPenPreset)                        // always one of them
    WB_SETTING(qint64, lastUpdateCheckMs, LastUpdateCheckMs)                     // ms since epoch; 0 = never
    WB_SETTING(QString, skippedUpdateVersion, SkippedUpdateVersion)              // e.g. "1.2.0"
#undef WB_SETTING
signals:
    void changed(QString key);  // the getter's name, e.g. "eraseMode"
};

}  // namespace wb
