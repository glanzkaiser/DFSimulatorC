// MathTypes.cpp
#include "dfsimulatorc++/MathTypes.h"
#include <algorithm>

namespace dfsim {

Vec3d Vec3d::normalized() const {
    double n = norm();
    if (n <= 1e-18) return {0.0, 0.0, 0.0};
    return (*this) / n;
}

double clampDouble(double val, double minVal, double maxVal) {
    return std::max(minVal, std::min(val, maxVal));
}

double degToRad(double deg) {
    return deg * (Constants::PI / 180.0);
}

double radToDeg(double rad) {
    return rad * (180.0 / Constants::PI);
}

double factorialLog(int n) {
    if (n <= 1) return 0.0;
    return std::lgamma(static_cast<double>(n + 1));
}

} // namespace dfsim
