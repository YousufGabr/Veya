// "Board" in QML: the open board with its pens, tools, undo, saving, selection and view.
#pragma once
#include "PenList.h"
#include "Services.h"
#include "WindowEvents.h"
#include <QElapsedTimer>
#include <QQuickItem>
#include <QTimer>

namespace wb {
class BoardController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool isOpen READ isOpen NOTIFY openChanged)
    Q_PROPERTY(QString boardId READ boardId NOTIFY openChanged)
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY openChanged)
    Q_PROPERTY(bool isCloudPreview READ isCloudPreview NOTIFY openChanged)
    Q_PROPERTY(QVariantMap previewBoard READ previewBoard NOTIFY previewBoardChanged)
    Q_PROPERTY(bool isLiveRoom READ isLiveRoom NOTIFY liveChanged)
    Q_PROPERTY(bool isLiveHost READ isLiveHost NOTIFY liveChanged)
    Q_PROPERTY(QString liveRoomCode READ liveRoomCode NOTIFY liveChanged)
    Q_PROPERTY(bool liveReadOnly READ liveReadOnly NOTIFY liveChanged)
    Q_PROPERTY(bool liveLocked READ liveLocked NOTIFY liveChanged)
    Q_PROPERTY(bool liveEnded READ liveEnded NOTIFY liveChanged)
    Q_PROPERTY(QString liveStatus READ liveStatus NOTIFY liveChanged)
    Q_PROPERTY(QVariantList livePeers READ livePeers NOTIFY livePeersChanged)
    Q_PROPERTY(QVariantList liveCursors READ liveCursors NOTIFY liveCursorsChanged)
    Q_PROPERTY(QVariantList liveBanned READ liveBanned NOTIFY liveBannedChanged)
    Q_PROPERTY(QVariantList liveLocks READ liveLocks NOTIFY liveOverlaysChanged)
    Q_PROPERTY(bool liveCopying READ liveCopying NOTIFY liveChanged)
    Q_PROPERTY(QVariantList shareLinks READ shareLinks NOTIFY shareLinksChanged)
    Q_PROPERTY(bool hasUnpushedChanges READ hasUnpushedChanges NOTIFY shareLinksChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(bool isEmpty READ isEmpty NOTIFY historyChanged)
    Q_PROPERTY(QString saveState READ saveState NOTIFY saveStateChanged)   // "saved", "saving", "failing"
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveStateChanged)
    Q_PROPERTY(wb::PenList* pens READ pens CONSTANT)
    Q_PROPERTY(int penIndex READ penIndex NOTIFY penChanged)
    Q_PROPERTY(QString mouseTool READ mouseTool NOTIFY toolChanged)
    Q_PROPERTY(QString penTool READ penTool NOTIFY toolChanged)
    Q_PROPERTY(bool tabletSeen READ tabletSeen NOTIFY toolChanged)
    Q_PROPERTY(QString shapeKind READ shapeKind NOTIFY toolChanged)        // the last one chosen
    Q_PROPERTY(int lineStyle READ lineStyle NOTIFY toolChanged)            // of new shapes, see LineStyle
    Q_PROPERTY(QColor noteFill READ noteFill NOTIFY toolChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(QRectF selectionRect READ selectionRect NOTIFY viewChanged)  // on the canvas, pixels
    Q_PROPERTY(bool textActive READ textActive NOTIFY formatChanged)
    Q_PROPERTY(QVariantMap format READ format NOTIFY formatChanged)
    Q_PROPERTY(QVariantMap style READ style NOTIFY styleChanged)
public:
    BoardController(Services&, WindowEvents&);
    ~BoardController() override;

    // Life of the board, called by AppController.
    void setCanvas(QQuickItem*);
    ICanvas* canvas() const { return m_canvas; }
    void begin(std::shared_ptr<IBoardSession>);
    void beginPreview(std::shared_ptr<IBoardSession>, const SharedBoard&);
    void beginLive(std::shared_ptr<ILiveSession>);
    void updatePreviewLike(const QString& gid, const QString& bid, bool liked, int likeCount);
    void refreshShareLinks();
    bool finishAndFlush();                 // ends text and gestures, then writes everything
    void takeThumbnail(std::function<void()> done);  // only if the board changed
    // Draws the board as it is now and leaves the stored picture alone. Always answers, but with a null image if the
    // board is closed first or drawing takes too long.
    void drawThumbnail(std::function<void(QImage)> done);
    void end();
    IBoardSession* session() const { return m_session.get(); }

    bool isOpen() const { return bool(m_session); }
    QString boardId() const { return m_session ? m_session->boardId().toString(QUuid::WithoutBraces) : QString(); }
    bool readOnly() const { return m_session && m_session->readOnly(); }
    bool isCloudPreview() const { return m_session && m_isCloudPreview; }
    QVariantMap previewBoard() const;
    bool isLiveRoom() const { return m_live != nullptr; }
    bool isLiveHost() const { return m_live && m_live->isHost(); }
    QString liveRoomCode() const { return m_live ? m_live->roomInfo().code : QString(); }
    bool liveReadOnly() const { return m_live && m_live->roomInfo().readOnly; }
    bool liveLocked() const { return m_live && m_live->roomInfo().locked; }
    bool liveEnded() const { return m_live && m_live->isEnded(); }
    QString liveStatus() const;
    QVariantList livePeers() const;
    QVariantList liveCursors() const;
    QVariantList liveBanned() const;
    QVariantList liveLocks() const;
    bool liveCopying() const { return m_liveCopying; }
    QVariantList shareLinks() const { return m_shareLinks; }
    bool hasUnpushedChanges() const { return m_hasUnpushedChanges; }
    QString title() const { return m_session ? m_session->title() : QString(); }
    bool canUndo() const {
        if (!m_session || readOnly()) return false;
        return m_live ? m_live->canLiveUndo() : m_session->document().canUndo();
    }
    bool canRedo() const {
        if (!m_session || readOnly()) return false;
        return m_live ? m_live->canLiveRedo() : m_session->document().canRedo();
    }
    bool isEmpty() const { return !m_session || m_session->document().count() == 0; }
    QString saveState() const { return m_saveText; }
    QString saveError() const { return m_session ? m_session->saveError() : QString(); }
    PenList* pens() { return &m_pens; }
    int penIndex() const { return m_pen; }
    QString mouseTool() const;
    QString penTool() const;
    bool tabletSeen() const { return m_services.router->tabletSeen(); }
    QString shapeKind() const { return m_shape; }
    int lineStyle() const { return int(m_lineStyle); }
    QColor noteFill() const { return QColor(m_noteFill); }
    double zoom() const { return m_canvas && m_session ? m_canvas->view().zoom : 1; }
    QVariantMap selection() const { return m_selectionInfo; }
    QRectF selectionRect() const;
    bool textActive() const { return m_session && m_services.textEditing->active(); }
    QVariantMap format() const;
    QVariantMap style() const;

    Q_INVOKABLE void useTool(const QString& name, const QVariantMap& options = {});
    Q_INVOKABLE QString clickTool() const;              // the tool of the device that pressed the last button
    Q_INVOKABLE void useShape(const QString& kind);    // also "arrow" and "doubleArrow"
    Q_INVOKABLE void useLineStyle(int);                // for new shapes
    Q_INVOKABLE void setLineStyle(int);                // of the selection
    Q_INVOKABLE void useNote(const QColor& fill);
    Q_INVOKABLE void usePen(int index);
    Q_INVOKABLE void run(const QString& id);           // an entry of the shortcut table
    Q_INVOKABLE void zoomBy(double factor);
    Q_INVOKABLE void resetZoom();
    Q_INVOKABLE void fit();
    Q_INVOKABLE void rename(const QString&);
    Q_INVOKABLE void finishText();                     // what is being typed becomes part of the board
    Q_INVOKABLE void setStyle(const QVariantMap&);
    void setStyle(const BoardStyle&);
    Q_INVOKABLE void recolor(const QColor&);
    Q_INVOKABLE void setNoteFill(const QColor&);
    Q_INVOKABLE void applyFormat(const QVariantMap&);
    Q_INVOKABLE void insertFiles(const QList<QUrl>&);          // in the middle of the view
    Q_INVOKABLE void insertFilesAt(const QList<QUrl>&, QPointF canvasPos);
    Q_INVOKABLE void importWholePdf(const QString& path, int pages);  // if the import dialog is missing
    Q_INVOKABLE void setLiveReadOnly(bool readOnly);
    Q_INVOKABLE void setLiveLocked(bool locked);
    Q_INVOKABLE void setLivePeerReadOnly(const QString& userId, bool readOnly);
    Q_INVOKABLE void kickLivePeer(const QString& userId);
    Q_INVOKABLE void banLivePeer(const QString& userId);
    Q_INVOKABLE void unbanLiveUser(const QString& userId);
    Q_INVOKABLE void endLiveRoom();
    Q_INVOKABLE void jumpToPeer(const QString& userId);
    Q_INVOKABLE void copyLiveRoomToLocal();
    Q_INVOKABLE void copyLiveRoomToLocalResolved(bool replaceExisting, const QString& existingLocalId);
    bool key(QKeyEvent&);                  // from WindowEvents
signals:
    void openChanged();
    void previewBoardChanged();
    void liveChanged();
    void livePeersChanged();
    void liveOverlaysChanged();                        // includes the pointers
    void liveCursorsChanged();
    void liveBannedChanged();
    void liveNotice(QString message);
    void liveExited(QString message);
    void liveCopiedToLocal(QString localBoardId, bool replaced);
    void copyConflictDetected(QString existingLocalId, QString existingTitle);
    void shareLinksChanged();
    void titleChanged();
    void historyChanged();
    void saveStateChanged();
    void penChanged();
    void toolChanged();
    void viewChanged();
    void selectionChanged();
    void formatChanged();
    void styleChanged();
    void exportRequested();
    void pdfNeedsChoice(QString path, int pages, bool needsPassword);
private slots:
    void onView();
private:
    void beginSession(std::shared_ptr<IBoardSession>, bool isPreview, const SharedBoard& previewMeta);
    void performCopyLiveRoomToLocal(QUuid replaceLocalId);
    void setTool(Device, ToolId, const QVariantMap&);
    std::pair<ToolId, QVariantMap> shapeTool() const;  // for the shape and line style chosen last
    void run(const QByteArray& id, Device, std::optional<QPointF> pointer = {});  // pointer: on the board, for pasting
    bool plainKey(const QKeyEvent&);
    void applyPen();
    void recomputeContentHash();
    void updateSelection();
    void updateSave();
    void updatePens();
    Device keyboardDevice() const;
    Services& m_services;
    WindowEvents& m_events;
    std::shared_ptr<IBoardSession> m_session;
    ICanvas* m_canvas = nullptr;
    Selection m_selection;
    std::unique_ptr<ToolContext> m_context;
    PenList m_pens;
    int m_pen = 0;
    QUuid m_penId, m_lastInk, m_lastHighlighter;       // ids of pens
    QHash<QUuid, QUuid> m_penOfBoard;
    QString m_shape = QStringLiteral("rectangle"), m_saveText = QStringLiteral("saved");
    LineStyle m_lineStyle = LineStyle::Solid;
    QRgb m_noteFill = 0xfffff2a8;
    QVariantMap m_selectionInfo;
    QRectF m_selectionBounds;                          // board
    bool m_thumbnailOld = false;
    bool m_isCloudPreview = false;
    SharedBoard m_previewBoard;
    ILiveSession* m_live = nullptr;
    bool m_liveCopying = false;
    bool m_lastReadOnly = false;
    QVariantList m_shareLinks;
    bool m_hasUnpushedChanges = false;
    QByteArray m_objectsXor;
    QByteArray m_contentHash;
    QByteArray m_cleanHash;
    QTimer m_savingDelay;
    QElapsedTimer m_penChord;                          // running after Alt+W, waiting for a digit
};
}  // namespace wb
