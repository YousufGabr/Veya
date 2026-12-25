#include "PdfiumThread.h"
#include <QMutex>
#include <QThread>
#include <QWaitCondition>
#include <deque>
#include <fpdfview.h>

namespace wb {

struct PdfiumThread::Private : QThread {
    QMutex mutex;
    QWaitCondition wake;
    std::deque<std::function<void()>> jobs;
    bool stop = false;
    void run() override {
        FPDF_LIBRARY_CONFIG config{};
        config.version = 2;
        FPDF_InitLibraryWithConfig(&config);
        for (;;) {
            std::function<void()> job;
            {
                const QMutexLocker lock(&mutex);
                while (jobs.empty() && !stop) wake.wait(&mutex);
                if (jobs.empty()) break;
                job = std::move(jobs.front());
                jobs.pop_front();
            }
            job();
        }
        FPDF_DestroyLibrary();
    }
};

namespace {
QMutex instanceMutex;
PdfiumThread* theInstance = nullptr;
}

PdfiumThread::PdfiumThread() : d(std::make_unique<Private>()) {
    d->setObjectName(QStringLiteral("pdfium"));
    d->start();
}
PdfiumThread::~PdfiumThread() {
    { const QMutexLocker lock(&d->mutex); d->stop = true; }
    d->wake.wakeAll();
    d->wait();
}
PdfiumThread& PdfiumThread::instance() {
    const QMutexLocker lock(&instanceMutex);
    if (!theInstance) theInstance = new PdfiumThread;
    return *theInstance;
}
void PdfiumThread::shutdown() {
    PdfiumThread* p;
    { const QMutexLocker lock(&instanceMutex); p = std::exchange(theInstance, nullptr); }
    delete p;
}
void PdfiumThread::post(std::function<void()> f) {
    { const QMutexLocker lock(&d->mutex); d->jobs.push_back(std::move(f)); }
    d->wake.wakeOne();
}
bool PdfiumThread::isCurrent() const { return QThread::currentThread() == d.get(); }

}  // namespace wb
