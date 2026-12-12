#pragma once
#include "pipeline_contract/scene_motion.h"
#include "pipeline_contract/capture_call_timestamps.h"
#include "pipeline_contract/selection_diagnostics.h"

#include "pipeline_contract/target_snapshot.h"

#include <cstdint>
#include <vector>

namespace vision_native {

enum class PixelFormat {
    RGB8,
    BGRA8,
};

// Opt-in profiling only. GPU durations are nested in preprocess_ms; CPU
// timestamps use the same steady clock as capture, not the GPU event clock.
struct InferenceTrace {
    bool enabled = false;
    float array_copy_gpu_ms = 0;
    float preprocess_kernel_gpu_ms = 0;
    uint64_t submit_begin_ns = 0;
    uint64_t submit_end_ns = 0;
    uint64_t output_submit_begin_ns = 0;
    uint64_t wait_begin_ns = 0;
    uint64_t wait_end_ns = 0;
};

enum class MemoryKind {
    CpuHwc,
    D3D11Texture,
};

enum class PreprocessMode {
    Unknown,
    RgbHostCopy,
    OldBgraCopy,
    DirectBgraArray,
};

inline const char* preprocess_mode_name(PreprocessMode mode) {
    switch (mode) {
    case PreprocessMode::RgbHostCopy:
        return "rgb_host_copy";
    case PreprocessMode::OldBgraCopy:
        return "old_bgra_copy";
    case PreprocessMode::DirectBgraArray:
        return "direct_bgra_array";
    case PreprocessMode::Unknown:
    default:
        return "none";
    }
}

struct FramePacket {
    uint64_t frame_id = 0;
    // All *_ns fields use the process steady-clock monotonic domain. Raw
    // source-present QPC is retained alongside its explicitly calibrated
    // steady-clock projection; neither is inferred from result-ready time.
    uint64_t capture_acquire_begin_ns = 0;
    uint64_t capture_acquire_complete_ns = 0;
    uint64_t capture_copy_complete_ns = 0;
    uint64_t source_present_qpc = 0;
    uint64_t source_present_qpc_frequency = 0;
    bool source_present_available = false;
    uint64_t source_present_steady_ns = 0;
    uint64_t source_present_calibration_id = 0;
    uint64_t source_present_calibration_uncertainty_ns = 0;
    bool source_present_steady_available = false;
    // Copied directly from DXGI_OUTDUPL_FRAME_INFO; never inferred from
    // frame-id differences.
    uint32_t accumulated_frames = 0;
    // Compatibility name: this is the copy/release completion timestamp, not
    // the beginning of AcquireNextFrame.
    uint64_t captured_at_ns = 0;
    int width = 0;
    int height = 0;
    PixelFormat format = PixelFormat::RGB8;
    MemoryKind memory_kind = MemoryKind::CpuHwc;
    int row_pitch = 0;
    void* data = nullptr;
};

struct Detection {
    float x1 = 0.0f;
    float y1 = 0.0f;
    float x2 = 0.0f;
    float y2 = 0.0f;
    float conf = 0.0f;
    int class_id = 0;
    float color_bonus = 0.0f;
    bool is_friendly = false;
    bool color_classified = false;
    bool has_cue_point = false;
    float cue_x = 0.0f;
    float cue_y = 0.0f;
    float cue_score = 0.0f;
    bool has_motion_anchor = false;
    float motion_anchor_x = 0.0f;
    float motion_anchor_y = 0.0f;
    float motion_anchor_score = 0.0f;
    // Current independently associated marker extent, not inferred body size.
    float cue_size = 0.0f;
    // Derived by selection for this capture; never detector-owned or sticky.
    bool handover_candidate = false;
};

struct DetectionBatch {
    InferenceTrace inference_trace{};
    uint64_t frame_id = 0;
    uint64_t capture_acquire_begin_ns = 0;
    uint64_t capture_acquire_complete_ns = 0;
    uint64_t capture_copy_complete_ns = 0;
    uint64_t source_present_qpc = 0;
    uint64_t source_present_qpc_frequency = 0;
    bool source_present_available = false;
    uint64_t source_present_steady_ns = 0;
    uint64_t source_present_calibration_id = 0;
    uint64_t source_present_calibration_uncertainty_ns = 0;
    bool source_present_steady_available = false;
    uint32_t accumulated_frames = 0;
    uint64_t captured_at_ns = 0;
    uint64_t inferred_at_ns = 0;
    int frame_width = 0;
    int frame_height = 0;
    bool has_external_cue = false;
    float external_cue_x = 0.0f;
    float external_cue_y = 0.0f;
    float external_cue_score = 0.0f;
    std::vector<Detection> detections;
    float preprocess_ms = 0.0f;
    float infer_ms = 0.0f;
    float enqueue_cpu_ms = 0.0f;
    float output_copy_sync_ms = 0.0f;
    float gpu_total_ms = 0.0f;
    float output_copy_ms = 0.0f;
    float output_wait_ms = 0.0f;
    float decode_ms = 0.0f;
    PreprocessMode preprocess_mode = PreprocessMode::Unknown;
};

struct VisionResult {
    pipeline_contract::SceneMotionX scene_motion{};
    pipeline_contract::CaptureCallTimestamps capture_calls{};
    // Current selector-owned marker correspondence, independent of anatomy.
    std::uint64_t motion_cue_id = 0;
    float motion_cue_x = 0, motion_cue_y = 0;
    InferenceTrace inference_trace{};
    pipeline_contract::SelectionDiagnostics selection_diagnostics{};
    bool selector_identity_protocol = false;
    std::uint64_t selector_target_generation = 0;
    bool selector_target_changed = false;
    bool selector_range_transfer = false;
    std::uint64_t directed_pickup_epoch = 0;
    uint64_t frame_id = 0;
    uint64_t capture_acquire_begin_ns = 0;
    uint64_t capture_acquire_complete_ns = 0;
    uint64_t capture_copy_complete_ns = 0;
    uint64_t source_present_qpc = 0;
    uint64_t source_present_qpc_frequency = 0;
    bool source_present_available = false;
    uint64_t source_present_steady_ns = 0;
    uint64_t source_present_calibration_id = 0;
    uint64_t source_present_calibration_uncertainty_ns = 0;
    bool source_present_steady_available = false;
    uint32_t accumulated_frames = 0;
    uint64_t captured_at_ns = 0;
    uint64_t inferred_at_ns = 0;
    uint64_t result_at_ns = 0;
    bool frame_updated = false;
    int capture_output_left = 0;
    int capture_output_top = 0;
    int capture_output_width = 0;
    int capture_output_height = 0;
    int capture_roi_left = 0;
    int capture_roi_top = 0;
    const char* service_freshness = "none";
    const char* service_source_state = "unknown";
    uint64_t service_sequence = 0;
    bool service_controller_aiming = false;
    bool service_engine_aiming = false;
    float aim_wakeup_to_dispatch_ms = 0.0f;
    float aim_wakeup_to_capture_ms = 0.0f;
    float aim_wakeup_to_result_ms = 0.0f;
    float requested_vision_fps = 0.0f;
    const char* viewport_level = "normal";
    std::uint64_t viewport_sequence = 0;
    std::uint64_t viewport_source_frame_id = 0;
    int viewport_width = 0;
    int viewport_height = 0;
    int viewport_left = 0;
    int viewport_top = 0;
    bool viewport_changed = false;

    bool has_target = false;
    bool auto_fire = false;
    bool has_selected_detection = false;
    std::uint32_t selected_detection_index = 0;

    float dx = 0.0f;
    float dy = 0.0f;
    float target_x = 0.0f;
    float target_y = 0.0f;
    float screen_center_x = 0.0f;
    float screen_center_y = 0.0f;

    bool has_body_box = false;
    float body_x1 = 0.0f;
    float body_y1 = 0.0f;
    float body_x2 = 0.0f;
    float body_y2 = 0.0f;

    // Selector-owned hittable region R for the selected identity. Cue
    // continuation translates the last direct R; it does not invent a new
    // anatomical region from marker height.
    bool has_aim_region = false;
    float aim_region_x1 = 0.0f;
    float aim_region_y1 = 0.0f;
    float aim_region_x2 = 0.0f;
    float aim_region_y2 = 0.0f;

    const char* target_source = "";
    const char* target_tier = "none";
    bool aim_authority = false;
    bool fire_authority = false;
    // Enemy evidence is selector-owned. `enemy_cue_current` describes only
    // this selected source frame; `enemy_identity_confirmed` is scoped to the
    // current selector target generation and may survive a brief marker loss.
    bool enemy_cue_current = false;
    bool enemy_identity_confirmed = false;
    const char* association_stage = "";
    float target_confidence = 0.0f;
    uint64_t intent_id = 0;
    bool intent_applied = false;
    const char* intent_decision = "none";
    float intent_score = 0.0f;
    pipeline_contract::UserAimIntent user_aim_intent;
    bool has_external_cue = false;
    float external_cue_x = 0.0f;
    float external_cue_y = 0.0f;
    float external_cue_score = 0.0f;

    float wait_ms = 0.0f;
    float capture_acquire_ms = 0.0f;
    float capture_copy_ms = 0.0f;
    float cuda_map_ms = 0.0f;
    // CPU wall interval for the existing inference call, inclusive of its
    // GPU waits/decode. Nested CUDA event times must not be added to it.
    float inference_wall_ms = 0.0f;
    float preprocess_ms = 0.0f;
    float color_copy_ms = 0.0f;
    bool color_copy_required = false;
    std::uint64_t color_copy_bytes = 0;
    float color_copy_region_ratio = 0.0f;
    const char* color_readback_mode = "none";
    float color_classify_ms = 0.0f;
    std::uint32_t color_candidate_count = 0;
    float infer_ms = 0.0f;
    float enqueue_cpu_ms = 0.0f;
    float output_copy_sync_ms = 0.0f;
    float gpu_total_ms = 0.0f;
    float output_copy_ms = 0.0f;
    float output_wait_ms = 0.0f;
    float decode_ms = 0.0f;
    float selector_ms = 0.0f;
    float cuda_unmap_ms = 0.0f;
    float post_ms = 0.0f;
    float age_ms = 0.0f;
    float boxes_seen = 0.0f;
    PreprocessMode preprocess_mode = PreprocessMode::Unknown;
    std::vector<Detection> detections;
};

} // namespace vision_native
