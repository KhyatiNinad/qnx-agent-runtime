// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#include "scorer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace decided {

Scorer::Scorer()
    : weights_{0.8, 1.2, 0.5, -0.4},
      bias_(-1.0) {}

Scorer::Scorer(std::vector<double> weights, double bias)
    : weights_(std::move(weights)),
      bias_(bias) {}

double Scorer::sigmoid(double x) {
    if (!std::isfinite(x)) {
        return 1.0; // Fail-closed high risk
    }
    if (x >= 40.0) {
        return 1.0;
    }
    if (x <= -40.0) {
        return 0.0;
    }
    const double s = 1.0 / (1.0 + std::exp(-x));
    return std::isfinite(s) ? std::clamp(s, 0.0, 1.0) : 1.0;
}

ScoreResult Scorer::evaluate(const std::vector<double>& features) const {
    if (features.size() != weights_.size() || !std::isfinite(bias_)) {
        return {std::numeric_limits<double>::infinity(), 1.0};
    }
    double logit = bias_;
    for (std::size_t i = 0; i < features.size(); ++i) {
        if (!std::isfinite(features[i]) || !std::isfinite(weights_[i])) {
            return {std::numeric_limits<double>::infinity(), 1.0};
        }
        logit += features[i] * weights_[i];
    }
    return {logit, sigmoid(logit)};
}

} // namespace decided
