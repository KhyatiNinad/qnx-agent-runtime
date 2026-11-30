// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <mutex>
#include <vector>

namespace runtime_assurance {

struct OodResult {
    bool is_ood{false};
    double l2_distance{0.0};
    double max_z_score{0.0};
};

class OodDetector {
public:
    OodDetector() = default;
    OodDetector(std::vector<double> mean,
                std::vector<double> stddev,
                double max_l2_threshold = 3.5,
                double max_z_threshold = 3.0);

    bool set_baseline(std::vector<double> mean, std::vector<double> stddev);
    bool set_thresholds(double max_l2_threshold, double max_z_threshold);

    OodResult evaluate(const std::vector<double>& features) const;

private:
    mutable std::mutex mutex_;
    std::vector<double> mean_;
    std::vector<double> stddev_;
    double max_l2_threshold_{3.5};
    double max_z_threshold_{3.0};
};

} // namespace runtime_assurance
