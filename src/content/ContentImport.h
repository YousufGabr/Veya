// Adds files to the open board. Reading and checking happen on worker threads.
#pragma once
#include "Content.h"
#include "PdfReader.h"
#include "Reading.h"
#include "StoreUse.h"
#include <QHash>
#include <QThreadPool>

namespace wb::content {

inline constexpr int MaxPdfPages = 500;
inline constexpr double Gap = 24;

class ContentImport final : public IContentImport {
    Q_OBJECT
public:
    ContentImport();
    ~ContentImport() override;
    void setContext(ToolContext*) override;
    void addFiles(const QStringList&, QPointF at) override;
    void addImage(const QImage&, QPointF at) override;
    void addPdf(const QString& path, QVector<int> pages, const QString& password, QPointF at) override;  // no pages = all

    ToolContext* context() const { return m_context; }
    // Where the file was dropped, for the dialog, which does not know it. Otherwise the middle of the view.
    QPointF placeFor(const QString& path) const;
    // For the dialog: answers with the number of pages, or a message.
    void unlock(const QString& path, const QString& password, std::function<void(int pages, QString error)> done);
    static QString pdfError(PdfProblem);
private:
    struct Loaded {
        QString path, error;
        ImageInfo info;
        AssetHash asset;
        int pdfPages = -1;             // 0 and more: a PDF file
        bool needsPassword = false;
    };
    static Loaded load(const QString& path, StoreUse&);
    static Loaded store(const QByteArray&, StoreUse&);
    template <class F, class D> void inBackground(F work, D done);
    void place(const QVector<Loaded>&, QPointF at);
    void report(const QVector<Loaded>& failures);
    bool ready();

    ToolContext* m_context = nullptr;
    std::shared_ptr<StoreUse> m_store;
    QHash<QString, QPointF> m_places;
    QThreadPool m_pool, m_waiting;
};

}  // namespace wb::content
