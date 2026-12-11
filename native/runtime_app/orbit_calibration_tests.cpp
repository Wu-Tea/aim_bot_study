#include "orbit_measurement.h"
#include "test_support/native_test_registry.h"
#include <random>
#include <stdexcept>

namespace {
using namespace runtime_app::orbit;

// Render a fixed cylindrical panorama through a rectilinear camera, including
// perspective stretching away from the centre, at the production sample spacing.
struct Panorama {
    static constexpr int columns=2048;
    std::array<unsigned char,columns*height> pixels{};
    Panorama() {
        std::mt19937 rng(12010);
        for (auto& p : pixels) p=static_cast<unsigned char>(rng());
    }
    Frame render(double heading,double focal,bool repeated) const {
        Frame frame{};
        for (int x=0;x<width;++x) {
            double column=(heading+std::atan((x-width*.5)*6/focal))/turn*columns;
            column-=std::floor(column/columns)*columns;
            const int period=repeated ? columns/2 : columns;
            const auto i=static_cast<int>(column)%period;
            const double fraction=column-std::floor(column);
            for (int y=0;y<height;++y) {
                // Low-pass the random texture to approximate spatially coherent scenery.
                double value=0;
                for (int n=0;n<5;++n)
                    value+=(1-fraction)*pixels[y*columns+(i+n)%period]+fraction*pixels[y*columns+(i+n+1)%period];
                frame[y*width+x]=static_cast<unsigned char>(value/5);
            }
        }
        return frame;
    }
};
}

void register_orbit_calibration_tests(native_test::Registry& registry) {
    registry.add_case("BaseContracts","full_stick_orbit_calibration",[] {
        const double focal=focal_pixels(1920,90);
        const double vfov=720/turn*std::atan(540./960.);
        if (std::abs(focal-960)>1e-8 || std::abs(focal_pixels(1080,vfov)-focal)>1e-8)
            throw std::runtime_error("horizontal and vertical FOV must describe the same focal length");
        Panorama panorama;
        for (int direction : {-1,1}) for (bool repeated : {false,true}) {
            Measurement measure(focal,6,.8);
            constexpr double period=1.34;
            std::optional<Result> result;
            for (int i=0;i<420 && !result;++i) {
                const double t=i/90.+(i%2)*.001;
                if (i%41==12) continue;
                result=measure.observe(panorama.render(direction*t*turn/period,focal,repeated),t);
            }
            if (!result || std::abs(result->seconds-period)>.015 ||
                std::abs(result->horizontal-turn*focal/period)>50 ||
                std::abs(result->vertical/result->horizontal-.8)>1e-8)
                throw std::runtime_error("visual lap duration or centre pixel speed mismatch");
        }
        Measurement interrupted(focal,6,1);
        for (int i=0;i<500;++i) {
            const double t=i/90.+(i/40)*1.34;
            if (interrupted.observe(panorama.render(t*turn/1.34,focal,false),t))
                throw std::runtime_error("an entire missed revolution corrupted the lap duration");
        }
        for (const Frame frame : {Frame{},panorama.render(0,focal,false)}) {
            Measurement measure(focal,6,1);
            for(int i=0;i<260;++i)
                if (measure.observe(frame,i/60.)) throw std::runtime_error("stationary image counted as a lap");
        }
    });
}
