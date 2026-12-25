// PDFium is not thread-safe: every call to it must run here.
#pragma once
#include <QFuture>
#include <QPromise>
#include <functional>
#include <memory>
#include <type_traits>

namespace wb {

class PdfiumThread {
public:
    static PdfiumThread& instance();   // starts the thread and PDFium on first use
    static void shutdown();            // finishes queued work; call before the app ends
    void post(std::function<void()>);
    bool isCurrent() const;

    template <class F> auto run(F f) -> QFuture<std::invoke_result_t<F>> {
        using R = std::invoke_result_t<F>;
        auto p = std::make_shared<QPromise<R>>();
        auto future = p->future();
        p->start();
        post([p, f = std::move(f)]() mutable {
            if constexpr (std::is_void_v<R>) f(); else p->addResult(f());
            p->finish();
        });
        return future;
    }

private:
    PdfiumThread();
    ~PdfiumThread();
    struct Private;
    std::unique_ptr<Private> d;
};

}  // namespace wb
