// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

namespace decided {

class Calibration {
public:
    // Platt scaling: P(y=1|f) = 1 / (1 + exp(a * raw_logit + b))
    static double calibrate(double raw_logit, double a, double b);
};

} // namespace decided
