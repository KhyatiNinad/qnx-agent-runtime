// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "ood_detector.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace runtime_assurance {

OodDetector::OodDetector(std::vector<double> mean,
                         std::vector<double> stddev,
                         double max_l2_threshold,
                         double max_z_threshold)
    : max_l2_threshold_(
          (std::isfinite(max_l2_threshold) && max_l2_threshold > 0.0) ? max_l2_threshold : 3.5),
      max_z_threshold_(
          (std::isfinite(max_z_threshold) && max_z_threshold > 0.0) ? max_z_threshold : 3.0) {
    (void)set_baseline(std::move(mean), std::move(stddev));
}

bool OodDetector::set_baseline(std::vector<double> mean, std::vector<double> stddev) {
    if (mean.empty() || mean.size() != stddev.size()) {
        return false;
    }
    for (std::size_t i = 0; i < mean.size(); ++i) {
        if (!std::isfinite(mean[i]) || !std::isfinite(stddev[i])) {
            return false;
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    mean_ = std::move(mean);
    stddev_ = std::move(stddev);
    return true;
}

bool OodDetector::set_thresholds(double max_l2_threshold, double max_z_threshold) {
    if (!std::isfinite(max_l2_threshold) || max_l2_threshold <= 0.0 ||
        !std::isfinite(max_z_threshold) || max_z_threshold <= 0.0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    max_l2_threshold_ = max_l2_threshold;
    max_z_threshold_ = max_z_threshold;
    return true;
}

OodResult OodDetector::evaluate(const std::vector<double>& features) const {
    std::vector<double> mean_copy;
    std::vector<double> stddev_copy;
    double l2_thresh = 3.5;
    double z_thresh = 3.0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        mean_copy = mean_;
        stddev_copy = stddev_;
        l2_thresh = max_l2_threshold_;
        z_thresh = max_z_threshold_;
    }

    if (mean_copy.empty() || mean_copy.size() != stddev_copy.size() || features.size() != mean_copy.size()) {
        return {true,
                std::numeric_limits<double>::infinity(),
                std::numeric_limits<double>::infinity()};
    }

    double sum_sq_z = 0.0;
    double max_z = 0.0;
    constexpr double kMinStddev = 1e-6;

    for (std::size_t i = 0; i < features.size(); ++i) {
        if (!std::isfinite(features[i])) {
            return {true,
                    std::numeric_limits<double>::infinity(),
                    std::numeric_limits<double>::infinity()};
        }
        const double sigma = std::max(std::abs(stddev_copy[i]), kMinStddev);
        const double z = std::abs(features[i] - mean_copy[i]) / sigma;
        sum_sq_z += z * z;
        if (z > max_z) {
            max_z = z;
        }
    }

    const double l2 = std::sqrt(sum_sq_z);
    const bool ood = (l2 > l2_thresh) || (max_z > z_thresh);
    return {ood, l2, max_z};
}

} // namespace runtime_assurance
