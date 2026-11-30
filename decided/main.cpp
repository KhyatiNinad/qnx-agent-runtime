// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "calibration.h"
#include "golden_check.h"
#include "scorer.h"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#ifdef __QNXNTO__
// QNX Neutrino scheduling / priority hooks would live here.
#endif

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    std::cout << "[decided] Decision Risk Scorer starting...\n";

    const auto golden = decided::GoldenCheck::verify();
    std::cout << "[decided] GoldenCheck: " << (golden.passed ? "PASS" : "FAIL")
              << " (" << golden.message << ", expected=" << std::setprecision(9)
              << golden.expected << ", actual=" << golden.actual << ")\n";
    if (!golden.passed) {
        return 1;
    }

    struct Sample {
        std::string label;
        std::vector<double> features;
    };

    const std::vector<Sample> samples = {
        {"nominal_low_risk", {0.1, 0.1, 0.0, 0.9}},
        {"uncertain_medium_risk", {0.5, 0.5, 0.5, 0.5}},
        {"anomalous_high_risk", {1.8, 1.5, 1.2, 0.0}}
    };

    const decided::Scorer scorer;
    constexpr double kPlattA = -1.2;
    constexpr double kPlattB = 0.1;

    // TIMING_CAVEAT: QEMU timing is relative only — not hardware-grade
    const auto t_start = std::chrono::steady_clock::now();

    for (const auto& s : samples) {
        const auto res = scorer.evaluate(s.features);
        const double prob = decided::Calibration::calibrate(res.raw_logit, kPlattA, kPlattB);
        std::cout << "[decided] sample=" << s.label
                  << std::fixed << std::setprecision(6)
                  << " raw_logit=" << res.raw_logit
                  << " score=" << res.score
                  << " calibrated_p=" << prob << "\n";
    }

    const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t_start).count();
    std::cout << "[decided] Completed 3 evaluations in " << elapsed_us << " us\n";

    return 0;
}
