// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "golden_check.h"
#include "calibration.h"
#include "scorer.h"

#include <cmath>
#include <sstream>
#include <vector>

namespace decided {

GoldenResult GoldenCheck::verify() {
    const Scorer scorer;
    const std::vector<double> golden_features = {0.5, 0.5, 0.5, 0.5};
    const ScoreResult res = scorer.evaluate(golden_features);

    // Expected raw_logit = 0.5*(0.8 + 1.2 + 0.5 - 0.4) - 1.0 = 0.05
    // Expected calibrated(-1.2, 0.1) = 1 / (1 + exp(-1.2 * 0.05 + 0.1)) = 1 / (1 + exp(0.04))
    constexpr double kExpectedLogit = 0.05;
    constexpr double kExpectedCalibrated = 0.4900013332906684;
    constexpr double kEps = 1e-9;

    const double calibrated = Calibration::calibrate(res.raw_logit, -1.2, 0.1);
    const double logit_err = std::abs(res.raw_logit - kExpectedLogit);
    const double cal_err = std::abs(calibrated - kExpectedCalibrated);

    if (logit_err > kEps || cal_err > kEps) {
        std::ostringstream oss;
        oss << "Golden vector mismatch: logit_err=" << logit_err
            << " cal_err=" << cal_err;
        return {false, kExpectedCalibrated, calibrated, oss.str()};
    }

    return {true, kExpectedCalibrated, calibrated, "Golden vector verified within 1e-9"};
}

} // namespace decided
