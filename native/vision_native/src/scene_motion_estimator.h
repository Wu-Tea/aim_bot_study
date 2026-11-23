#pragma once
#include "vision_native/types.h"
#include <opencv2/core.hpp>

namespace vision_native {
class SceneMotionEstimator {
public:
    SceneMotionEstimator();
    void reset();
    pipeline_contract::SceneMotionX observe(const DetectionBatch& batch,
        const std::uint8_t* bgra, int pitch);
private:
    cv::Mat previous_, mask_;
    std::uint64_t previous_frame_ = 0;
};
}
