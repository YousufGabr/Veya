#include "ContentBackend.h"
#include "ContentSource.h"
#include "EmojiTool.h"
#include "Services.h"
#include <QImageReader>
#include <QQmlEngine>
#include <QThreadPool>

namespace wb {
void installContent(Services& s) {
    QImageReader::setAllocationLimit(int(content::MaxAllocationMb));
    s.content = s.make<content::ContentSource>();
    auto* import = s.make<content::ContentImport>();
    s.import = import;
    s.tools.insert(ToolId::Emoji, [] { return std::make_unique<content::EmojiTool>(); });
    auto* backend = s.make<content::ContentBackend>(*import, *s.settings);
    QQmlEngine::setObjectOwnership(backend, QQmlEngine::CppOwnership);
    QQmlEngine::setObjectOwnership(backend->emoji(), QQmlEngine::CppOwnership);
    QThreadPool::globalInstance()->start([] { content::EmojiSet::instance(); });   // ready before the picker opens
    qmlRegisterSingletonInstance("Whiteboard.Content", 1, 0, "Content", backend);
}
}  // namespace wb
