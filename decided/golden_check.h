// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <string>

namespace decided {

struct GoldenResult {
    bool passed{false};
    double expected{0.0};
    double actual{0.0};
    std::string message;
};

class GoldenCheck {
public:
    static GoldenResult verify();
};

} // namespace decided
