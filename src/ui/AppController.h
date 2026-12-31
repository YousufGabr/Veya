// "App" in QML: which screen shows, the list of boards, messages, and opening and closing.
#pragma once
#include "BoardController.h"
#include "BoardsModel.h"
#include <QPointer>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

namespace wb {
class AppController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString extension READ extension CONSTANT)
    Q_PROPERTY(QString screen READ screen NOTIFY screenChanged)        // "home", "board", "settings"
    Q_PROPERTY(int settingsPage READ settingsPage WRITE setSettingsPage NOTIFY settingsPageChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(bool dark READ dark NOTIFY darkChanged)                 // colors of the interface
    Q_PROPERTY(wb::BoardsModel* boards READ boards CONSTANT)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QRect windowPlace READ windowPlace CONSTANT)   // where the window opens
    Q_PROPERTY(double folderProgress READ folderProgress NOTIFY folderChanged)  // below 0: not moving
    Q_PROPERTY(int boardBackground READ boardBackground NOTIFY boardPresetsChanged)  // index of the preset that the open board
    Q_PROPERTY(int boardPens READ boardPens NOTIFY boardPresetsChanged)              // looks like, or -1
public:
    AppController(Services&, WindowEvents&, BoardController&);
    ~AppController() override;
    QString name() const;
    QString version() const;
    QString extension() const;
    QString screen() const { return m_screen; }
    int settingsPage() const { return m_settingsPage; }
    void setSettingsPage(int page);
    bool loading() const { return m_loading; }
    bool reducedMotion() const { return m_reducedMotion; }
    static bool dark();
    BoardsModel* boards() { return &m_boards; }
    QString folder() const;
    QRect windowPlace();
    double folderProgress() const { return m_folderProgress; }
    int boardBackground() const;
    int boardPens() const;

    Q_INVOKABLE void attachWindow(QQuickWindow*);   // also shows a message that came before the window
    Q_INVOKABLE void tintTitleBar(const QColor& back, const QColor& text);  // Windows 11; older ones keep their own
    Q_INVOKABLE void attachCanvas(QQuickItem*);     // by the board screen; opens the waiting board. Null: it goes away
    Q_INVOKABLE void showSettings();
    Q_INVOKABLE void showSettingsPage(int page);
    Q_INVOKABLE void showHome();                    // from a board: saves and closes it first
    Q_INVOKABLE void leaveAnyway();                 // after problem "notSaved"
    Q_INVOKABLE bool mayClose();                    // for the window; false: a question is shown

    Q_INVOKABLE void createBoard(int background = -1, int pens = -1);  // indexes of presets, -1 = the default one. Opens it
    Q_INVOKABLE void useBackgroundPreset(int index);   // for the open board; can be undone there
    Q_INVOKABLE void usePenPreset(int index);          // offers to bring back pens that are in no preset
    Q_INVOKABLE void openBoard(const QString& id);
    Q_INVOKABLE void openLocalBoard(const QString& id);  // also works when closing a cloud preview
    void openPreviewSession(std::shared_ptr<IBoardSession> session, const SharedBoard& meta);
    void openLiveSession(std::shared_ptr<ILiveSession> session);
    void openFile(const QString& path);
    Q_INVOKABLE void renameBoard(const QString& id, const QString& title);
    Q_INVOKABLE void removeBoard(const QString& id);   // at once; the home screen asks first
    Q_INVOKABLE void revealBoard(const QString& id);   // in File Explorer
    Q_INVOKABLE void restoreBackup(const QString& id);
    Q_INVOKABLE void setFolder(const QUrl&, bool moveBoards);
    Q_INVOKABLE void saveCopy(const QUrl&);
    Q_INVOKABLE QUrl suggestedCopy() const;

    Q_INVOKABLE void say(const QString& text, const QString& action = {}, std::function<void()> run = {});
    Q_INVOKABLE void messageAction();
    Q_INVOKABLE static bool exists(const QString& qrcUrl);
    Q_INVOKABLE static QString licence();
    Q_INVOKABLE static QString notices();
    Q_INVOKABLE static QStringList fontFamilies();
    Q_INVOKABLE static QString shortcut(const QString& id);
signals:
    void screenChanged();
    void settingsPageChanged();
    void loadingChanged();
    void reducedMotionChanged();
    void boardLeaves();                    // one frame before it is closed
    void darkChanged();
    void folderChanged();
    void boardPresetsChanged();
    void message(QString text, QString action);
    // kind: "damaged", "inUse", "failed", "notSaved". backup: time of the newest one, or empty
    void problem(QString kind, QString text, QString id, QString backup);
    void closeWindow();
private:
    void setScreen(const QString&);
    void windowMoved();
    void saveWindowPlace();
    void setLoading(bool);
    void readMotion();
    void applyTheme();
    void openPending();
    void finishLeaving();
    Services& m_services;
    WindowEvents& m_events;
    BoardController& m_board;
    BoardsModel m_boards;
    QString m_screen = QStringLiteral("home");
    int m_settingsPage = 0;
    QUuid m_pending;
    QUuid m_usedBackground, m_usedPens;     // presets chosen last, to tell equal ones apart
    std::shared_ptr<IBoardSession> m_pendingPreview;
    SharedBoard m_pendingPreviewMeta;
    std::shared_ptr<ILiveSession> m_pendingLive;
    QPointer<QQuickWindow> m_window;
    QTimer m_windowTimer;
    QRect m_place;                          // of the window when it is not maximized
    bool m_maximized = false;
    std::function<void()> m_action;
    QString m_early;
    double m_folderProgress = -1;
    bool m_loading = false, m_reducedMotion = false, m_leaving = false, m_closingWindow = false, m_force = false;
};
}  // namespace wb
