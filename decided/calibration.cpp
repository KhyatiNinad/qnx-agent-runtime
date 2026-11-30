// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "calibration.h"

#include <algorithm>
#include <cmath>

namespace decided {

double Calibration::calibrate(double raw_logit, double a, double b) {
    if (!std::isfinite(raw_logit) || !std::isfinite(a) || !std::isfinite(b)) {
        return 1.0; // Fail-closed high risk
    }
    const double z = a * raw_logit + b;
    if (!std::isfinite(z)) {
        return 1.0;
    }
    if (z >= 40.0) {
        return 0.0;
    }
    if (z <= -40.0) {
        return 1.0;
    }
    const double p = 1.0 / (1.0 + std::exp(z));
    return std::isfinite(p) ? std::clamp(p, 0.0, 1.0) : 1.0;
}

} // namespace decided
