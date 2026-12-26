#include "desktop/backends.h"

#include "desktop/loop.h"

namespace kivi::desktop {

std::function<bool(int)> Clipboard::nextCopy() {
    struct Watch {
        ~Watch() { QObject::disconnect(connection); }
        bool seen = false;
        QMetaObject::Connection connection;
    };
    // A copy already made is not the one awaited.
    serveNow();
    auto watch = std::make_shared<Watch>();
    watch->connection = connect(this, &Clipboard::copied, this, [seen = &watch->seen] { *seen = true; });
    return [watch](int timeoutMs) { return waitUntil([&] { return watch->seen; }, timeoutMs); };
}

} // namespace kivi::desktop
