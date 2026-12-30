// One running export. The writers run on worker threads; only the two atomics are shared with the main thread.
#pragma once
#include "Services.h"
#include "TextEmoji.h"
#include <QCoreApplication>
#include <QIODevice>
#include <QThreadPool>
#include <QtConcurrent>
#include <algorithm>
#include <atomic>
#include <numeric>
#include <vector>

namespace wb::exporting {

inline constexpr double UnitsPerInch = 96;            // one board unit is 0.75 points
inline constexpr int MaxPixelsPerSide = 16384;
inline constexpr double MaxPixels = 1e8;
inline constexpr double MaxPdfPoints = 14400;         // 200 inches, the limit of Acrobat; Illustrator has nearly the same
inline constexpr qsizetype GrainPoints = 3'000'000;   // pencil grain per file

struct Job {
    const Services& services;
    IAssetStore& assets;
    QThreadPool& pool;
    BoardSnapshot board;
    ExportOptions options;
    ExportPlan plan;
    EmojiTable textEmoji;                 // emojis typed inside text
    QHash<QString, QByteArray> emojiSvg;  // the files of all emojis needed, by code. For SVG, PDF and EPS
    std::atomic<bool> cancelled{false};
    std::atomic<double> fraction{0};

    bool go(double f) { fraction = f; return !cancelled; }
};

struct Text { Q_DECLARE_TR_FUNCTIONS(Export) };

ExportPlan makePlan(const BoardSnapshot&, const ExportOptions&);
// Each writes the whole file and returns an error text, or nothing. When cancelled, they return early.
QString writeRaster(Job&, QIODevice&);
QString writeSvg(Job&, QIODevice&);
QString writePdf(Job&, QIODevice&);
QString writeEps(Job&, QIODevice&);

inline QByteArray num(double v, int decimals = 3) {    // without needless zeros
    QByteArray s = QByteArray::number(v, 'f', decimals);
    if (s.contains('.')) {
        while (s.endsWith('0')) s.chop(1);
        if (s.endsWith('.')) s.chop(1);
    }
    return s == "-0" ? QByteArray("0") : s;
}

// Calls f(0) to f(n - 1) on the job's threads and waits.
template <class F> void parallel(Job& job, qsizetype n, F f) {
    std::vector<qsizetype> index(static_cast<size_t>(n));
    std::iota(index.begin(), index.end(), qsizetype(0));
    QtConcurrent::blockingMap(&job.pool, index, [&](const qsizetype& i) { if (!job.cancelled) f(i); });
}

// Makes values on several threads and uses them one after the other, in order, holding only a few in memory.
template <class T, class Make, class Use>
void inOrder(Job& job, qsizetype n, double from, double to, Make make, Use use) {
    const qsizetype step = 24 * job.pool.maxThreadCount();
    for (qsizetype start = 0; start < n; start += step) {
        std::vector<T> part(static_cast<size_t>(std::min(step, n - start)));
        parallel(job, qsizetype(part.size()), [&](qsizetype i) { part[size_t(i)] = make(start + i); });
        for (size_t i = 0; i < part.size(); ++i) {
            if (!job.go(from + (to - from) * double(start + qsizetype(i)) / double(n))) return;
            use(start + qsizetype(i), part[i]);
            part[i] = T();
        }
    }
}

// Passes everything on, and stops the writer when the export is cancelled.
class Output final : public QIODevice {
public:
    Output(Job& job, QIODevice& target, std::function<void(qint64)> written = {})
        : m_job(job), m_target(target), m_written(std::move(written)) { open(WriteOnly | Unbuffered); }
    bool isSequential() const override { return true; }
protected:
    qint64 readData(char*, qint64) override { return -1; }
    qint64 writeData(const char* d, qint64 n) override {
        if (m_job.cancelled) return -1;
        const qint64 r = m_target.write(d, n);
        m_total += std::max<qint64>(r, 0);
        if (m_written) m_written(m_total);
        return r;
    }
private:
    Job& m_job;
    QIODevice& m_target;
    std::function<void(qint64)> m_written;
    qint64 m_total = 0;
};

}  // namespace wb::exporting
