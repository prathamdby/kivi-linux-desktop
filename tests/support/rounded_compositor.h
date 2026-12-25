#pragma once

#include "desktop/compositor/compositor.h"

namespace support {

// A desktop that rounds its windows, for screens that must not follow it.
class RoundedCompositor : public kivi::desktop::Compositor {
public:
    QString focusedOutput() override { return {}; }
    int cornerRadius() override { return 14; }
};

} // namespace support
