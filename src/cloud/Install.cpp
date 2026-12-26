#include "CloudService.h"
#include "Services.h"

namespace wb {

void installCloud(Services& s) {
    s.cloud = s.make<CloudService>();
}

}  // namespace wb
