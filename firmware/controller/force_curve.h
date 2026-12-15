#pragma once
#include <math.h>
namespace forcecurve {
// Signed counts/N from the 1.5 kg reference used for the original lab readings.
constexpr double smallFactor=-4564.419722, largeFactor=-402.026516;
constexpr double reference=1.5*9.80665;
struct Curve {
  double slope, intercept, first;
  double apply(double x) const {
    if (x<=reference) return x;
    if (x>=first) return slope*x+intercept;
    // Below the first compression point, interpolate from the known small mass.
    return reference+(x-reference)*(slope*first+intercept-reference)/(first-reference);
  }
};
constexpr Curve small{1.0321933743122564,-4.699547913857373,204.2};
constexpr Curve large{1.1366737713413535,-44.27618752559465,329.3};
inline double newtons(double net,double factor,const Curve* curve) {
  const double x=fabs(net/factor);
  return curve ? curve->apply(x) : x;
}
}
