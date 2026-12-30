#include "ExportController.h"
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>
#include <array>

namespace wb {
namespace {
constexpr std::array<const char*, 5> names{"png", "jpg", "svg", "pdf", "eps"};   // in the order of ExportFormat
}
QString safeFileName(const QString& title) {
    static const QRegularExpression bad(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]"));
    static const QRegularExpression reserved(QStringLiteral("^(con|prn|aux|nul|com\\d|lpt\\d)$"), QRegularExpression::CaseInsensitiveOption);
    QString s = title;
    s = s.replace(bad, QStringLiteral(" ")).simplified().left(100);
    while (s.endsWith(u'.')) s.chop(1);
    if (s.isEmpty() || reserved.match(s).hasMatch()) s = QCoreApplication::translate("Export", "Board");
    return s;
}

ExportController::ExportController(Services& s, BoardController& b) : m_services(s), m_board(b) {
    connect(s.exporter, &IExporter::progress, this, [this](double f) { m_progress = std::clamp(f, 0.0, 1.0); emit progressChanged(); });
    connect(s.exporter, &IExporter::finished, this, [this](const QString& path) { if (m_state == u"busy") setState(QStringLiteral("done"), path); });
    connect(s.exporter, &IExporter::failed, this, [this](const QString& why) { if (m_state == u"busy") setState(QStringLiteral("failed"), why); });
}
void ExportController::setState(const QString& s, const QString& result) {
    m_state = s;
    m_result = result;
    emit changed();
}
QString ExportController::format() const { return QLatin1StringView(names[size_t(m_options.format)]); }
void ExportController::setFormat(const QString& f) {
    for (size_t i = 0; i < names.size(); ++i) if (f == QLatin1StringView(names[i])) m_options.format = ExportFormat(i);
    plan();
}
void ExportController::setScale(int s) { m_options.scale = std::clamp(s, 1, 4); plan(); }
void ExportController::setPattern(bool p) { m_options.pattern = p; plan(); }
void ExportController::plan() {
    m_plan = m_board.session() ? m_services.exporter->plan(m_snapshot, m_options) : ExportPlan();
    if (m_state != u"busy") { m_state = QStringLiteral("ready"); m_result.clear(); }
    emit changed();
}
QString ExportController::sizeText() const {
    if (!possible()) return {};
    const QLocale l = QLocale::system();
    const bool picture = m_options.format == ExportFormat::Png || m_options.format == ExportFormat::Jpg;
    const QSize s = picture ? m_plan.pixels : m_plan.area.size().toSize();
    return (picture ? tr("%1 × %2 pixels") : tr("%1 × %2 units, sharp at any size")).arg(l.toString(s.width()), l.toString(s.height()));
}
void ExportController::prepare() {
    if (!m_board.session() || m_state == u"busy") return;
    if (m_services.textEditing->active()) m_services.textEditing->commit();
    m_snapshot = m_board.session()->snapshot();
    m_options.pattern = m_services.settings->exportPattern();
    plan();
}
QUrl ExportController::suggestedFile() const {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QUrl::fromLocalFile(QDir(dir).filePath(safeFileName(m_board.title()) + u'.' + format()));
}
QString ExportController::filter() const {
    switch (m_options.format) {
    case ExportFormat::Png: return tr("PNG picture (*.png)");
    case ExportFormat::Jpg: return tr("JPG picture (*.jpg)");
    case ExportFormat::Svg: return tr("SVG drawing (*.svg)");
    case ExportFormat::Pdf: return tr("PDF document (*.pdf)");
    case ExportFormat::Eps: return tr("EPS drawing (*.eps)");
    }
    return {};
}
void ExportController::start(const QUrl& file) {
    if (!m_board.session() || !possible() || m_state == u"busy" || !file.isLocalFile()) return;
    m_options.path = file.toLocalFile();
    if (!m_options.path.endsWith(u'.' + format(), Qt::CaseInsensitive) &&
        !(m_options.format == ExportFormat::Jpg && m_options.path.endsWith(u".jpeg", Qt::CaseInsensitive)))
        m_options.path += u'.' + format();
    m_progress = 0;
    emit progressChanged();
    setState(QStringLiteral("busy"));
    if (auto* live = dynamic_cast<ILiveSession*>(m_board.session())) {
        const QPointer<ExportController> self(this);
        const QPointer<IBoardSession> sess(m_board.session());
        live->ensureAllAssetsLoaded([self, sess](CloudError err) {
            if (!self || self->m_state != u"busy") return;
            if (err) {
                self->setState(QStringLiteral("failed"),
                               err.message.isEmpty() ? tr("Failed to download room assets for export.") : err.message);
                return;
            }
            if (!sess) {
                self->setState(QStringLiteral("failed"), tr("The board was closed before export started."));
                return;
            }
            self->m_snapshot = sess->snapshot();
            self->m_services.exporter->start(self->m_snapshot, sess->assets(), self->m_options);
        });
        return;
    }
    m_services.exporter->start(m_snapshot, m_board.session()->assets(), m_options);
}
void ExportController::cancel() {
    if (m_state != u"busy") return;
    m_services.exporter->cancel();         // reports "finished" if the file was already being put in place
    if (m_state == u"busy") setState(QStringLiteral("ready"));
}
void ExportController::showInFolder() const {
    if (m_state == u"done") showInExplorer(m_result);
}
void showInExplorer(const QString& path) {
    QProcess p;                                    // Explorer needs its own way of quoting
    p.setProgram(QStringLiteral("explorer.exe"));
    p.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(path)));
    p.startDetached();
}
}  // namespace wb
