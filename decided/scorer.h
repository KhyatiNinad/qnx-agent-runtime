// QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
#pragma once

#include <vector>

namespace decided {

struct ScoreResult {
    double raw_logit{0.0};
    double score{0.0};
};

class Scorer {
public:
    Scorer();
    Scorer(std::vector<double> weights, double bias);

    ScoreResult evaluate(const std::vector<double>& features) const;

    const std::vector<double>& weights() const { return weights_; }
    double bias() const { return bias_; }

private:
    static double sigmoid(double x);

    std::vector<double> weights_;
    double bias_{0.0};
};

} // namespace decided
