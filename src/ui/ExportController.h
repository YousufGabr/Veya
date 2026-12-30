// "Exports" in QML: the state of the export dialog.
#pragma once
#include "BoardController.h"
#include <QUrl>

namespace wb {
class ExportController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString format READ format WRITE setFormat NOTIFY changed)  // "png", "jpg", "svg", "pdf", "eps"
    Q_PROPERTY(int scale READ scale WRITE setScale NOTIFY changed)
    Q_PROPERTY(bool pattern READ pattern WRITE setPattern NOTIFY changed)
    Q_PROPERTY(bool possible READ possible NOTIFY changed)
    Q_PROPERTY(QString sizeText READ sizeText NOTIFY changed)
    Q_PROPERTY(QString note READ note NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)                    // "ready", "busy", "done", "failed"
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString result READ result NOTIFY changed)                  // path or error
public:
    ExportController(Services&, BoardController&);
    QString format() const;
    void setFormat(const QString&);
    int scale() const { return int(m_options.scale); }
    void setScale(int);
    bool pattern() const { return m_options.pattern; }
    void setPattern(bool);
    bool possible() const { return !m_plan.area.isEmpty(); }
    QString sizeText() const;
    QString note() const { return m_plan.note; }
    QString state() const { return m_state; }
    double progress() const { return m_progress; }
    QString result() const { return m_result; }
    Q_INVOKABLE void prepare();                    // when the dialog opens
    Q_INVOKABLE QUrl suggestedFile() const;
    Q_INVOKABLE QString filter() const;
    Q_INVOKABLE void start(const QUrl& file);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void showInFolder() const;
signals:
    void changed();
    void progressChanged();
private:
    void plan();
    void setState(const QString&, const QString& result = {});
    Services& m_services;
    BoardController& m_board;
    ExportOptions m_options;
    ExportPlan m_plan;
    BoardSnapshot m_snapshot;
    QString m_state = QStringLiteral("ready"), m_result;
    double m_progress = 0;
};
QString safeFileName(const QString& title);
void showInExplorer(const QString& path);   // opens its folder with the file selected
}  // namespace wb
