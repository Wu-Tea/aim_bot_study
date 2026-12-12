#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace runtime_app::orbit {

constexpr int width = 128, height = 64;
constexpr double turn = 6.283185307179586;
using Frame = std::array<unsigned char, width * height>;

inline double focal_pixels(double span, double fov_degrees) {
    return span / (2 * std::tan(fov_degrees * turn / 720));
}

// Compare two strips of scenery away from the reticle. Each strip must
// independently agree on a unique horizontal translation.
inline std::optional<double> displacement(const Frame& from, const Frame& to) {
    double offsets[2]{};
    for (int band = 0; band < 2; ++band) {
        // A pan carries detail across the centre. Match strips centred on
        // opposite sides of it, using both halves of the same 768 px ROI.
        constexpr int radius = 88;
        std::array<double, 2 * radius + 1> scores{};
        double best = -1;
        int best_index = 0;
        for (int dx = -radius; dx <= radius; ++dx) {
            double a=0, b=0, aa=0, bb=0, ab=0;
            constexpr int samples = 16 * 5;
            for (int y = 0; y < 5; ++y) {
                const int row = (12 + band*28 + y*2)*width;
                for (int x = 48; x < 80; x += 2) {
                    const int p=from[row+x-dx/2], q=to[row+x-dx/2+dx];
                    a+=p; b+=q; aa+=p*p; bb+=q*q; ab+=p*q;
                }
            }
            const double va=aa-a*a/samples, vb=bb-b*b/samples;
            const double score = std::min(va,vb) > 16*samples
                ? (ab-a*b/samples)/std::sqrt(va*vb) : -1;
            const int i = dx + radius;
            scores[i] = score;
            if (score > best) { best = score; best_index = i; }
        }
        if (best < .78 || best_index == 0 || best_index == 2*radius) return {};
        for (int i=0; i<=2*radius; ++i)
            if (std::abs(i-best_index)>3 && scores[i]>best-.07) return {};
        // Interpolate the correlation peak so a slow turn at high frame rates
        // does not accumulate whole-sample rounding over an entire revolution.
        const double left=scores[best_index-1], right=scores[best_index+1];
        const double curvature=2*best-left-right;
        offsets[band] = best_index-radius + (curvature>0
            ? std::clamp((right-left)/(2*curvature),-.5,.5) : 0.);
    }
    if (std::abs(offsets[0]-offsets[1]) > 2) return {};
    return .5 * (offsets[0]+offsets[1]);
}

struct Result { double seconds, horizontal, vertical; };

class Measurement {
public:
    Measurement(double focal, double pixels_per_sample, double vertical_ratio)
        : focal_(focal), sample_(pixels_per_sample), ratio_(vertical_ratio) {}

    std::optional<Result> observe(const Frame& frame, double time) {
        if (!started_) {
            reference_=previous_=frame;
            started_=true;
            last_time_=crossing_=time;
            travel_=period_=unmatched_time_=positive_time_=0;
            return {};
        }
        if (time <= last_time_) return {};
        const double dt=time-last_time_;
        const auto shift=displacement(previous_,frame);
        previous_=frame;
        last_time_=time;
        if (shift && dt < .15) travel_ -= angle(*shift);
        else unmatched_time_ += dt;
        // A visually similar half turn (or a stationary HUD) cannot count as a lap.
        // Discard an incomplete lap before missed motion can alias a later return.
        if (dt >= .15 || unmatched_time_ > std::max(.06, .10*(time-crossing_)) ||
            std::abs(travel_) > turn*1.25) {
            started_=false;
            return {};
        }
        if (std::abs(travel_) < turn*.78) return {};
        const auto offset=displacement(reference_,frame);
        if (!offset) { positive_time_=0; return {}; }
        const double phase=*offset*std::copysign(1.,travel_);
        if (phase>0) { positive_time_=time; positive_offset_=phase; return {}; }
        if (positive_time_==0 || time-positive_time_>.12) return {};
        const double crossing=positive_time_+(time-positive_time_)*positive_offset_/(positive_offset_-phase);
        const double lap=crossing-crossing_;
        crossing_=crossing; positive_time_=unmatched_time_=0;
        const bool clockwise=travel_>0;
        travel_=-angle(*offset);
        if (lap>=.18 && period_>0 && clockwise==last_clockwise_ && std::abs(lap-period_)<=.06*period_) {
            const double seconds=(lap+period_)*.5;
            return Result{seconds,turn*focal_/seconds,turn*focal_/seconds*ratio_};
        }
        period_=lap>=.18 ? lap : 0;
        last_clockwise_=clockwise;
        return {};
    }
private:
    double angle(double shift) const { return 2*std::atan(.5*shift*sample_/focal_); }
    Frame reference_{}, previous_{};
    double focal_, sample_, ratio_;
    bool started_=false, last_clockwise_=false;
    double travel_=0, last_time_=0, crossing_=0, period_=0, unmatched_time_=0;
    double positive_time_=0, positive_offset_=0;
};

} // namespace runtime_app::orbit
