// Planning, the worker thread, progress and cancelling, and writing the file safely.
#include "BoardPainter.h"
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QThread>
#include <QTimer>
#include <cmath>
#include <new>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace wb {
namespace exporting {

ExportPlan makePlan(const BoardSnapshot& b, const ExportOptions& o) {
    QRectF r;
    for (const auto& x : b.objects) r = r.isNull() ? drawnBounds(*x) : r.united(drawnBounds(*x));
    if (r.isNull()) return {{}, {}, false, Text::tr("The board is empty.")};
    const double margin = std::max(48.0, 0.05 * std::max(r.width(), r.height()));
    r.adjust(-margin, -margin, margin, margin);
    ExportPlan p;
    p.area = r;
    if (o.format == ExportFormat::Svg) return p;
    if (o.format == ExportFormat::Pdf || o.format == ExportFormat::Eps) {
        p.reduced = std::max(r.width(), r.height()) * 72 / UnitsPerInch > MaxPdfPoints;
        if (p.reduced) p.note = o.format == ExportFormat::Pdf
            ? Text::tr("The board is larger than a PDF page can be (200 inches). It is scaled down to fit and stays sharp.")
            : Text::tr("The board is larger than other programs can open as EPS (200 inches). It is scaled down to fit and stays sharp.");
        return p;
    }
    const double wanted = o.scale > 0 ? o.scale : 2;
    const double scale = std::min({wanted, MaxPixelsPerSide / r.width(), MaxPixelsPerSide / r.height(),
                                   std::sqrt(MaxPixels / r.width() / r.height())});
    p.pixels = QSize(int(r.width() * scale + 1e-6), int(r.height() * scale + 1e-6)).expandedTo({1, 1});
    p.reduced = scale < wanted;
    if (p.reduced) p.note = Text::tr("The board is too large for this scale. The picture is reduced to %1 x %2 pixels.")
                                .arg(p.pixels.width()).arg(p.pixels.height());
    return p;
}

namespace {

// Why an existing file cannot be replaced, or nothing.
QString blocked(const QString& path) {
    const QFileInfo info(path);
    if (info.isDir()) return Text::tr("There is a folder with this name: %1").arg(path);
    if (!info.exists()) return {};
#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(info.absoluteFilePath());
    const HANDLE h = CreateFileW(reinterpret_cast<const wchar_t*>(native.utf16()), GENERIC_WRITE | DELETE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); return {}; }
    const DWORD e = GetLastError();
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_USER_MAPPED_FILE)
        return Text::tr("%1 is open in another program. Close it there, or choose another name.").arg(info.fileName());
#endif
    return Text::tr("%1 is write-protected. Choose another name.").arg(info.fileName());
}

enum State { Running, Cancelled, Saving };

QString writeFile(Job& job, std::atomic<int>& state) try {
    QThread::currentThread()->setPriority(QThread::LowPriority);
    const QString& path = job.options.path;
    if (const QString e = blocked(path); !e.isEmpty()) return e;
    QSaveFile file(path);                     // a temporary name in the same folder; without commit() it is removed
    const auto failure = [&] { return Text::tr("The file could not be written: %1\n%2").arg(path, file.errorString()); };
    if (!file.open(QIODevice::WriteOnly)) return failure();
    const QString error = job.options.format == ExportFormat::Svg ? writeSvg(job, file)
                        : job.options.format == ExportFormat::Pdf ? writePdf(job, file)
                        : job.options.format == ExportFormat::Eps ? writeEps(job, file) : writeRaster(job, file);
    if (file.error() != QFileDevice::NoError) return failure();     // the cause, for example a full disk
    if (!error.isEmpty()) return error;
    int expected = Running;
    if (!state.compare_exchange_strong(expected, Saving)) return {};
    if (const QString e = blocked(path); !e.isEmpty()) return e;    // opened in the meantime
    return file.commit() ? QString() : failure();
} catch (const std::bad_alloc&) {
    return Text::tr("There is not enough memory for this export.");
}

class Exporter final : public IExporter {
public:
    explicit Exporter(Services& s) : m_services(s) {
        m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 12));
        m_pool.setThreadPriority(QThread::LowPriority);   // drawing goes on meanwhile
        m_main.setMaxThreadCount(1);
        m_timer.setInterval(100);
        connect(&m_timer, &QTimer::timeout, this, [this] { if (m_job) emit progress(m_job->fraction); });
        connect(&m_watcher, &QFutureWatcherBase::finished, this, [this] { finish(); });
    }
    ~Exporter() override { blockSignals(true); cancel(); }

    ExportPlan plan(const BoardSnapshot& b, const ExportOptions& o) const override { return makePlan(b, o); }

    void start(BoardSnapshot board, IAssetStore& assets, ExportOptions options) override {
        if (m_job) { emit failed(Text::tr("Another export is still running.")); return; }
        const ExportPlan p = makePlan(board, options);
        if (p.area.isEmpty()) { emit failed(p.note); return; }
        m_job.reset(new Job{m_services, assets, m_pool, std::move(board), std::move(options), p, {}, {}});
        // The content module gives emoji files only to the main thread.
        const ExportFormat format = m_job->options.format;
        if (format == ExportFormat::Pdf || format == ExportFormat::Eps) m_job->textEmoji = findTextEmoji(m_job->board.objects, *m_services.content);
        const auto load = [&](const QString& code) { if (!m_job->emojiSvg.contains(code)) m_job->emojiSvg.insert(code, m_services.content->emojiSvg(code)); };
        if (format == ExportFormat::Svg || format == ExportFormat::Pdf || format == ExportFormat::Eps)
            for (const auto& o : std::as_const(m_job->board.objects)) if (const auto* e = o->as<EmojiData>()) load(e->code);
        for (const auto& code : std::as_const(m_job->textEmoji)) load(code);
        m_state = Running;
        emit progress(0);
        m_timer.start();
        m_watcher.setFuture(QtConcurrent::run(&m_main, [this] { return writeFile(*m_job, m_state); }));
    }

    // Leaves no file and sends no signal, unless the finished file was just being put in place:
    // then the export has succeeded, and finished() is sent from here.
    void cancel() override {
        if (!m_job) return;
        int expected = Running;
        m_state.compare_exchange_strong(expected, Cancelled);
        if (m_state == Cancelled) m_job->cancelled = true;
        m_watcher.waitForFinished();
        finish();
    }
    bool busy() const override { return m_job != nullptr; }

private:
    void finish() {
        if (!m_job || !m_watcher.isFinished()) return;    // cancel() has already done it
        const QString error = m_watcher.future().result();
        const QString path = m_job->options.path;
        m_timer.stop();
        m_job.reset();
        if (m_state == Cancelled) return;
        if (!error.isEmpty()) { emit failed(error); return; }
        emit progress(1);
        emit finished(path);
    }

    Services& m_services;
    QThreadPool m_pool, m_main;
    QTimer m_timer;
    QFutureWatcher<QString> m_watcher;
    std::unique_ptr<Job> m_job;
    std::atomic<int> m_state{Running};
};

}  // namespace
}  // namespace exporting

void installExport(Services& s) { s.exporter = s.make<exporting::Exporter>(s); }

}  // namespace wb
