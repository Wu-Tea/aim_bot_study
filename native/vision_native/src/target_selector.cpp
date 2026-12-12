#include "pipeline_contract/person_target_policy.h"
#include "vision_native/target_selector.h"
#include "vision_native/cue_aim_geometry.h"
#include "vision_native/person_cue_evidence.h"

#include "pipeline_contract/target_acquisition.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace vision_native {
namespace {

constexpr float kFireShrinkX = 0.12f;
constexpr float kFireShrinkTop = 0.05f;
constexpr float kFireShrinkBottom = 0.15f;
constexpr float kCrouchedHeightRatio = 0.24f;
constexpr float kConfidenceScoreScale = 400.0f;
constexpr float kDistanceScoreScale = 800.0f;
constexpr float kTargetHeightScoreScale = 800.0f;
constexpr float kTrackingRadiusRatio = 120.0f / 640.0f;
constexpr float kPickupConfirmRadiusRatio = 32.0f / 640.0f;
constexpr float kMaxAreaLimitRatio = 40000.0f / (640.0f * 640.0f);
constexpr int kPickupConfirmFrames = 2;
constexpr int kActiveIdentityMissFramesBeforeInvalidation = 2;
constexpr float kActiveTargetIouThreshold = 0.12f;
constexpr float kActiveTargetCenterXRatio = 0.65f;
constexpr float kActiveTargetCenterYRatio = 0.35f;
constexpr float kCrosshairPriorityMarginRatio = 10.0f / 640.0f;
constexpr float kPickupConfidenceThreshold = pipeline_contract::PersonTargetPolicy::pickup_confidence;
constexpr float kTrackingConfidenceThreshold = pipeline_contract::PersonTargetPolicy::tracking_confidence;
constexpr float kWeakAssociationConfidenceThreshold = pipeline_contract::PersonTargetPolicy::weak_confidence;
constexpr float kTrackingBonus = 2000.0f;
constexpr float kMaxColorBonus = 10000.0f;
constexpr float kEnemyMaskMinRatio = 0.03f;
constexpr float kEnemyMaskMaxRatio = 0.45f;
constexpr int kCueMinPixels = 8;
constexpr int kCueHoldMinPixels = 6;
// VisionTargetSelector receives frames for explicit vision requests.  A
// directly observed person+cue pair may therefore lend the cue bounded ADS
// continuation authority, but never cue-only pickup or fire authority.
constexpr std::uint64_t kCueHoldEvidenceGapNs = 50'000'000ull;
// Product-contract safety ceiling. Continuous fresh cue evidence may bridge
// only a short direct-person occlusion; it is not a one-second target hold.
constexpr std::uint64_t kCueHoldMaxDurationNs = 180'000'000ull;
constexpr int kMaxCueHoldFallbackFrames = 12;
// Cue continuation is a current-frame color observation, not a prediction
// from the previous person point.  Keep one bounded window large enough for a
// close target to move between 100-200 Hz Vision results.
constexpr int kCueHoldSearchRadius = 42;
constexpr int kCueHoldSearchDiameter = (kCueHoldSearchRadius * 2) + 1;
// A cue can move with the retained person, but a reconstructed point that
// jumps farther than this from the current same-generation point is not a
// valid continuation.  Reject it before it can become aim authority.
constexpr float kCueMaxReconstructedTargetResidualPx = 36.0f;
// Yellow glyphs can have one-pixel antialiasing holes.  A two-pixel component
// link is the local equivalent of a tiny morphology close, without adding an
// OpenCV dependency or allocating on the Vision hot path.
constexpr float kCueOffsetSmoothingAlpha = 0.35f;
constexpr float kAutoFireEdgePadding = 2.0f;
constexpr int kAutoFireReleaseGraceFrames = 4;
constexpr float kIntentScoreScale = 700.0f;

struct IntentScore {
    bool applied = false;
    const char* decision = "none";
    float bonus = 0.0f;
};

bool source_equals(const char* lhs, const char* rhs) {
    return lhs != nullptr && rhs != nullptr && std::strcmp(lhs, rhs) == 0;
}

const char* target_tier_for_source(const char* source) {
    if (source_equals(source, "observed")) {
        return "observed_strong";
    }
    if (source_equals(source, "associated_weak") || source_equals(source, "weak_observed")) {
        return "associated_weak";
    }
    if (source_equals(source, "cue_hold")) {
        return "cue_hold";
    }
    return "unknown";
}

bool aim_authority_for_source(const char* source) {
    return source_equals(source, "observed") ||
        source_equals(source, "associated_weak") ||
        source_equals(source, "weak_observed") ||
        source_equals(source, "cue_hold");
}

bool fire_authority_for_source(const char* source) {
    return source_equals(source, "observed");
}

struct ColorClassification {
    float color_bonus = 0.0f;
    bool is_friendly = false;
    bool has_cue = false;
    float cue_x = 0.0f;
    float cue_y = 0.0f;
    float cue_score = 0.0f;
};

struct MarkerCueObservation {
    bool found = false;
    float cue_x = 0.0f;
    float cue_y = 0.0f;
    float score = 0.0f;
    int pixels = 0;
};

using IntRect = VisionTargetSelector::FrameRegion;

float rect_width(const VisionTargetSelector::Rect& rect) {
    return rect.right - rect.left;
}

float rect_height(const VisionTargetSelector::Rect& rect) {
    return rect.bottom - rect.top;
}

std::pair<float, float> rect_center(const VisionTargetSelector::Rect& rect) {
    return {
        (rect.left + rect.right) * 0.5f,
        (rect.top + rect.bottom) * 0.5f,
    };
}

float rect_iou(const VisionTargetSelector::Rect& lhs, const VisionTargetSelector::Rect& rhs) {
    const float left = std::max(lhs.left, rhs.left);
    const float top = std::max(lhs.top, rhs.top);
    const float right = std::min(lhs.right, rhs.right);
    const float bottom = std::min(lhs.bottom, rhs.bottom);
    const float inter_w = std::max(0.0f, right - left);
    const float inter_h = std::max(0.0f, bottom - top);
    const float inter_area = inter_w * inter_h;
    if (inter_area <= 0.0f) {
        return 0.0f;
    }

    const float lhs_area = std::max(0.0f, rect_width(lhs)) * std::max(0.0f, rect_height(lhs));
    const float rhs_area = std::max(0.0f, rect_width(rhs)) * std::max(0.0f, rect_height(rhs));
    const float union_area = lhs_area + rhs_area - inter_area;
    if (union_area <= 0.0f) {
        return 0.0f;
    }
    return inter_area / union_area;
}

float point_distance(
    const std::pair<float, float>& lhs,
    const std::pair<float, float>& rhs) {
    return std::hypot(lhs.first - rhs.first, lhs.second - rhs.second);
}

float clamp01(float value) {
    return std::max(0.0f, std::min(1.0f, value));
}

std::optional<std::pair<float, float>> normalized_vector(float x, float y) {
    const float length = std::hypot(x, y);
    if (length <= 0.001f) {
        return std::nullopt;
    }
    return std::make_pair(x / length, y / length);
}

float aspect_ratio_h_over_w(float box_w, float box_h) {
    return box_w > 0.0f ? (box_h / box_w) : 0.0f;
}

bool is_wide_low_pose(float box_w, float box_h) {
    return pipeline_contract::wide_low_body_shape(box_w, box_h);
}

bool is_crouched_pose(float box_w, float box_h, int frame_height) {
    if (frame_height <= 0) {
        return false;
    }
    return aspect_ratio_h_over_w(box_w, box_h) < 1.0f
        && (box_h / static_cast<float>(frame_height)) <= kCrouchedHeightRatio;
}

bool has_enemy_cue_evidence(const Detection& detection) {
    return detection.has_cue_point || detection.color_bonus > 0.0f;
}

VisionTargetSelector::Rect shift_rect(
    const VisionTargetSelector::Rect& rect,
    float dx,
    float dy) {
    return {
        rect.left + dx,
        rect.top + dy,
        rect.right + dx,
        rect.bottom + dy,
    };
}

std::optional<IntRect> color_roi_bounds(
    const VisionTargetSelector::Rect& box,
    int frame_width,
    int frame_height) {
    const float box_w = rect_width(box);
    const float box_h = rect_height(box);
    const float cx = (box.left + box.right) * 0.5f;
    const bool wide_low = is_wide_low_pose(box_w, box_h);
    const int roi_h = wide_low
        ? static_cast<int>(std::max(12.0f, std::min(32.0f, box_h * 0.35f)))
        : static_cast<int>(std::max(12.0f, std::min(36.0f, box_h * 0.20f)));
    const int roi_w = wide_low
        ? static_cast<int>(std::max(32.0f, std::min(120.0f, box_w * 0.70f)))
        : static_cast<int>(std::max(24.0f, std::min(80.0f, box_w * 0.80f)));
    const int roi_top = wide_low
        ? std::max(0, std::min(frame_height, static_cast<int>(box.top + (box_h * 0.05f))))
        : std::max(0, std::min(frame_height, static_cast<int>(box.top) - 2)) - roi_h;
    const int roi_bottom = wide_low
        ? std::min(frame_height, roi_top + roi_h)
        : std::max(0, std::min(frame_height, static_cast<int>(box.top) - 2));
    const int clamped_roi_top = std::max(0, roi_top);
    const int roi_left = std::max(0, static_cast<int>(cx - (static_cast<float>(roi_w) * 0.5f)));
    const int roi_right = std::min(frame_width, static_cast<int>(cx + (static_cast<float>(roi_w) * 0.5f)));

    if ((roi_bottom - clamped_roi_top) < 4 || (roi_right - roi_left) < 4) {
        return std::nullopt;
    }
    return IntRect{roi_left, clamped_roi_top, roi_right, roi_bottom};
}

std::optional<IntRect> motion_anchor_roi_bounds(
    const VisionTargetSelector::Rect& box,
    int frame_width,
    int frame_height) {
    const float box_w = rect_width(box);
    const float box_h = rect_height(box);
    if (box_w < 8.0f || box_h < 12.0f) {
        return std::nullopt;
    }
    const bool wide_low = is_wide_low_pose(box_w, box_h);
    const float left_ratio = wide_low ? 0.10f : 0.14f;
    const float right_ratio = wide_low ? 0.90f : 0.86f;
    const float top_ratio = wide_low ? 0.08f : 0.05f;
    const float bottom_ratio = wide_low ? 0.72f : 0.55f;
    const IntRect bounds{
        std::clamp(
            static_cast<int>(std::floor(box.left + box_w * left_ratio)),
            0, frame_width),
        std::clamp(
            static_cast<int>(std::floor(box.top + box_h * top_ratio)),
            0, frame_height),
        std::clamp(
            static_cast<int>(std::ceil(box.left + box_w * right_ratio)),
            0, frame_width),
        std::clamp(
            static_cast<int>(std::ceil(box.top + box_h * bottom_ratio)),
            0, frame_height),
    };
    if (bounds.right - bounds.left < 6 ||
        bounds.bottom - bounds.top < 6) {
        return std::nullopt;
    }
    return bounds;
}

int effective_frame_width(const VisionTargetSelector::ColorFrameView& frame) {
    return frame.frame_width > 0 ? frame.frame_width : frame.width;
}

int effective_frame_height(const VisionTargetSelector::ColorFrameView& frame) {
    return frame.frame_height > 0 ? frame.frame_height : frame.height;
}

bool frame_covers(const IntRect& bounds, const VisionTargetSelector::ColorFrameView& frame) {
    if (frame.data == nullptr || frame.width <= 0 || frame.height <= 0 || frame.row_pitch <= 0) {
        return false;
    }

    return bounds.left >= frame.origin_x
        && bounds.top >= frame.origin_y
        && bounds.right <= (frame.origin_x + frame.width)
        && bounds.bottom <= (frame.origin_y + frame.height);
}

bool rect_contains_point(const IntRect& bounds, float x, float y) {
    return x >= static_cast<float>(bounds.left)
        && x < static_cast<float>(bounds.right)
        && y >= static_cast<float>(bounds.top)
        && y < static_cast<float>(bounds.bottom);
}

void read_rgb(
    const VisionTargetSelector::ColorFrameView& frame,
    int x,
    int y,
    int& r,
    int& g,
    int& b) {
    const int local_x = x - frame.origin_x;
    const int local_y = y - frame.origin_y;
    assert(frame.data != nullptr);
    assert(local_x >= 0 && local_x < frame.width);
    assert(local_y >= 0 && local_y < frame.height);
    assert(frame.row_pitch > 0);
    const uint8_t* pixel = frame.data + (static_cast<size_t>(local_y) * frame.row_pitch);
    if (frame.format == PixelFormat::BGRA8) {
        assert(frame.row_pitch >= frame.width * 4);
        pixel += static_cast<size_t>(local_x) * 4;
        b = pixel[0];
        g = pixel[1];
        r = pixel[2];
        return;
    }

    assert(frame.row_pitch >= frame.width * 3);
    pixel += static_cast<size_t>(local_x) * 3;
    r = pixel[0];
    g = pixel[1];
    b = pixel[2];
}

constexpr int kMotionPatchWidth = 10;
constexpr int kMotionPatchHeight = 10;
constexpr int kMotionPatchSamples =
    kMotionPatchWidth * kMotionPatchHeight;

constexpr int kMotionSearchRadiusMax = 12;
constexpr int kMotionSpacingMax = 3;

// Adjacent candidates share nearly all their pixels. Convert the covered
// rectangle once; correlation still visits the original 10x10 samples in order.
class MotionPatchWindow {
public:
    MotionPatchWindow(const VisionTargetSelector::ColorFrameView& frame,
                      float cx, float cy, int radius, int spacing)
        : spacing_(spacing) {
        const int dx = (kMotionPatchWidth - 1) * spacing;
        const int dy = (kMotionPatchHeight - 1) * spacing;
        left_ = std::max(frame.origin_x, int(std::lround(cx - radius)) - dx / 2);
        top_ = std::max(frame.origin_y, int(std::lround(cy - radius)) - dy / 2);
        right_ = std::min(frame.origin_x + frame.width, int(std::lround(cx + radius)) + dx - dx / 2 + 1);
        bottom_ = std::min(frame.origin_y + frame.height, int(std::lround(cy + radius)) + dy - dy / 2 + 1);
        if (!frame.data || frame.row_pitch <= 0 || right_ - left_ > kStride || bottom_ - top_ > kRows) {
            right_ = left_;
            return;
        }
        for (int y = top_; y < bottom_; ++y) {
            for (int x = left_; x < right_; ++x) {
                int r, g, b;
                read_rgb(frame, x, y, r, g, b);
                gray_[(y - top_) * kStride + x - left_] = 0.299f * r + 0.587f * g + 0.114f * b;
            }
        }
    }

    bool sample(float cx, float cy, std::array<float, kMotionPatchSamples>& patch) const {
        const int dx = (kMotionPatchWidth - 1) * spacing_;
        const int dy = (kMotionPatchHeight - 1) * spacing_;
        const int x = int(std::lround(cx)) - dx / 2;
        const int y = int(std::lround(cy)) - dy / 2;
        if (x < left_ || x + dx >= right_ || y < top_ || y + dy >= bottom_) return false;
        for (int row = 0; row < kMotionPatchHeight; ++row) {
            const auto* src = &gray_[(y - top_ + row * spacing_) * kStride + x - left_];
            for (int col = 0; col < kMotionPatchWidth; ++col)
                patch[row * kMotionPatchWidth + col] = src[col * spacing_];
        }
        return true;
    }

private:
    // An extra pixel covers half-way rounding across zero.
    static constexpr int kStride = 2 * kMotionSearchRadiusMax + (kMotionPatchWidth - 1) * kMotionSpacingMax + 2;
    static constexpr int kRows = 2 * kMotionSearchRadiusMax + (kMotionPatchHeight - 1) * kMotionSpacingMax + 2;
    std::array<float, kStride * kRows> gray_;
    int left_, top_, right_, bottom_, spacing_;
};

// All candidates in one search are compared with the same reference.
struct MotionPatchReference {
    explicit MotionPatchReference(const std::array<float, kMotionPatchSamples>& patch) {
        float mean = 0.0f;
        for (const float value : patch) mean += value;
        mean /= static_cast<float>(patch.size());
        for (std::size_t i = 0; i < patch.size(); ++i) {
            centered[i] = patch[i] - mean;
            energy += static_cast<double>(centered[i]) * centered[i];
        }
    }
    std::array<float, kMotionPatchSamples> centered;
    double energy = 0.0;
};

float normalized_patch_correlation(
    const MotionPatchReference& reference,
    const std::array<float, kMotionPatchSamples>& rhs) {
    float rhs_mean = 0.0f;
    for (const float value : rhs) rhs_mean += value;
    rhs_mean /= static_cast<float>(rhs.size());
    double numerator = 0.0;
    double rhs_energy = 0.0;
    for (std::size_t index = 0; index < rhs.size(); ++index) {
        const double b = rhs[index] - rhs_mean;
        numerator += reference.centered[index] * b;
        rhs_energy += b * b;
    }
    if (reference.energy < 1.0 || rhs_energy < 1.0) {
        return -1.0f;
    }
    return static_cast<float>(
        numerator / std::sqrt(reference.energy * rhs_energy));
}

IntentScore score_intent(
    const VisionTargetSelector::Candidate& candidate,
    float screen_center_x,
    float screen_center_y,
    float frame_width,
    float frame_height,
    const pipeline_contract::UserAimIntent* intent) {
    if (intent == nullptr || !intent->valid || !intent->aiming ||
        (intent->purpose == pipeline_contract::UserAimIntentPurpose::CorrectCurrentTarget &&
         !intent->independent_axes)) {
        return {};
    }

    const float strength = clamp01(intent->strength);
    if (strength < kSelectorIntentMinStrength) {
        return {};
    }

    if (intent->has_point) {
        const float avg_dim = (frame_width + frame_height) * 0.5f;
        const float max_distance = std::max(1.0f, avg_dim * 0.45f);
        const float distance = std::hypot(
            candidate.target_x - intent->point_px.x,
            candidate.target_y - intent->point_px.y);
        const float proximity = clamp01(1.0f - (distance / max_distance));
        if (proximity <= 0.0f) {
            return {};
        }
        return IntentScore{true, "applied_point", proximity * strength * kIntentScoreScale};
    }

    if (!intent->has_direction) {
        return {};
    }

    const auto intent_direction =
        normalized_vector(intent->direction.x, intent->direction.y);
    const auto candidate_direction = normalized_vector(
        candidate.target_x - screen_center_x,
        candidate.target_y - screen_center_y);
    if (!intent_direction.has_value() || !candidate_direction.has_value()) {
        return {};
    }

    const float alignment =
        (intent_direction->first * candidate_direction->first)
        + (intent_direction->second * candidate_direction->second);
    const float positive_alignment = clamp01(alignment);
    if (positive_alignment <= 0.0f) {
        return {};
    }
    return IntentScore{
        true,
        "applied_direction",
        positive_alignment * strength * kIntentScoreScale,
    };
}

constexpr int kCuePatchWidth = 16;
constexpr int kCuePatchSamples = kCuePatchWidth * kCuePatchWidth;
constexpr int kCuePatchBefore = (kCuePatchWidth - 1) / 2;
constexpr int kCuePatchAfter = kCuePatchWidth - kCuePatchBefore - 1;
constexpr int kCueSupportWidth = kCueHoldSearchDiameter + kCuePatchWidth - 1;
constexpr float kCueMinimumAppearanceScore = 0.75f;
constexpr float kCueDistancePreference = 0.10f;

std::int8_t cue_color_sample(
    const VisionTargetSelector::ColorFrameView& frame, int x, int y,
    const pipeline_contract::MarkerColorBand& color) {
    int r = 0, g = 0, b = 0;
    read_rgb(frame, x, y, r, g, b);
    return color.matches(r, g, b) ? 1 : 0;
}

bool sample_cue_patch(
    const VisionTargetSelector::ColorFrameView& frame,
    float center_x, float center_y,
    std::array<std::int8_t, kCuePatchSamples>& patch,
    const pipeline_contract::MarkerColorBand& color) {
    const int left = static_cast<int>(std::lround(center_x)) - kCuePatchBefore;
    const int top = static_cast<int>(std::lround(center_y)) - kCuePatchBefore;
    if (!frame_covers({left, top, left + kCuePatchWidth, top + kCuePatchWidth}, frame))
        return false;
    for (int y = 0; y < kCuePatchWidth; ++y) {
        for (int x = 0; x < kCuePatchWidth; ++x) {
            patch[y * kCuePatchWidth + x] = cue_color_sample(frame, left + x, top + y, color);
        }
    }
    return true;
}

MarkerCueObservation match_cue_patch(
    const IntRect& bounds,
    const VisionTargetSelector::ColorFrameView& frame,
    float expected_x, float expected_y,
    const std::array<std::int8_t, kCuePatchSamples>& reference,
    pipeline_contract::SelectionDiagnostics* diagnostics,
    const pipeline_contract::MarkerColorBand& color) {
    MarkerCueObservation result;
    const IntRect support{
        std::max(0, bounds.left - kCuePatchBefore),
        std::max(0, bounds.top - kCuePatchBefore),
        std::min(effective_frame_width(frame), bounds.right + kCuePatchAfter),
        std::min(effective_frame_height(frame), bounds.bottom + kCuePatchAfter),
    };
    if (!frame_covers(support, frame)) { diagnostics->cue_reason="roi_incomplete"; return result; }
    const int width = support.right - support.left;
    const int height = support.bottom - support.top;
    if (width <= 0 || height <= 0 || width > kCueSupportWidth || height > kCueSupportWidth)
        return result;
    const int stride = width + 1;
    std::array<std::int8_t, kCueSupportWidth * kCueSupportWidth> mask{};
    std::array<int, (kCueSupportWidth + 1) * (kCueSupportWidth + 1)> sums{}, counts{};
    // Convert pixels once. Integral sums provide candidate activity/contrast;
    // sparse template comparisons avoid rescanning every 16x16 patch in HSV.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto value = cue_color_sample(frame, support.left + x, support.top + y, color);
            mask[y * width + x] = value;
            const int index = (y + 1) * stride + x + 1;
            sums[index] = value + sums[index - 1] + sums[index - stride] - sums[index - stride - 1];
            counts[index] = (value != 0) + counts[index - 1] + counts[index - stride] - counts[index - stride - 1];
        }
    }
    std::array<int, kCuePatchSamples> offsets{}, weights{};
    int active = 0, reference_sum = 0;
    for (int y = 0; y < kCuePatchWidth; ++y) {
        for (int x = 0; x < kCuePatchWidth; ++x) {
            const int value = reference[y * kCuePatchWidth + x];
            if (value == 0) continue;
            offsets[active] = y * width + x;
            weights[active++] = value;
            reference_sum += value;
        }
    }
    const double reference_energy = active -
        static_cast<double>(reference_sum) * reference_sum / kCuePatchSamples;
    if (reference_energy < 1.0) { diagnostics->cue_reason="template_no_contrast"; return result; }
    const auto window_sum = [&](const auto& integral, int x, int y) {
        return integral[(y + kCuePatchWidth) * stride + x + kCuePatchWidth]
            - integral[y * stride + x + kCuePatchWidth]
            - integral[(y + kCuePatchWidth) * stride + x] + integral[y * stride + x];
    };
    float best_score = -2.0f;
    for (int y = bounds.top; y < bounds.bottom; ++y) {
        for (int x = bounds.left; x < bounds.right; ++x) {
            const float dx = x - expected_x, dy = y - expected_y;
            const float distance_sq = dx * dx + dy * dy;
            if (distance_sq > kCueMaxReconstructedTargetResidualPx * kCueMaxReconstructedTargetResidualPx)
                continue;
            const int left = x - kCuePatchBefore - support.left;
            const int top = y - kCuePatchBefore - support.top;
            if (left < 0 || top < 0 || left + kCuePatchWidth > width || top + kCuePatchWidth > height)
                continue;
            const int count = window_sum(counts, left, top);
            const int sum = window_sum(sums, left, top);
            if (count < kCueHoldMinPixels) continue;
            const double energy = count - static_cast<double>(sum) * sum / kCuePatchSamples;
            if (energy < 1.0) continue;
            int matched_pixels = 0;
            const int base = top * width + left;
            for (int index = 0; index < active; ++index)
                matched_pixels += weights[index] == mask[base + offsets[index]];
            // Categorical F2 overlap favors retaining the known marker while
            // allowing limited new clutter around it. A missing yellow mark
            // cannot correlate with a hole in red pixels, as signed, centered
            // correlation would allow. Unrelated foreground still costs score.
            const float appearance_score = 5.0f * matched_pixels / (4.0f * active + count);
            diagnostics->cue_best_score=std::max(diagnostics->cue_best_score,appearance_score);
            if (appearance_score < kCueMinimumAppearanceScore) continue;
            // Appearance owns association. Distance only prefers a nearby
            // match; nearest unrelated color cannot replace the reference.
            const float score = appearance_score - kCueDistancePreference *
                std::sqrt(distance_sq) / kCueMaxReconstructedTargetResidualPx;
            if (score <= best_score) continue;
            best_score = score;
            result.found = true;
            result.cue_x = static_cast<float>(x);
            result.cue_y = static_cast<float>(y);
            result.pixels = count;
            result.score = appearance_score;
        }
    }
    return result;
}

ColorClassification classify_color(
    const VisionTargetSelector::Rect& box,
    const VisionTargetSelector::ColorFrameView& frame,
    bool friendly_filter_enabled, bool enemy_cue_enabled, const pipeline_contract::MarkerPalette& palette,
    CueDetector* boundary_detector) {
    if (frame.data == nullptr || frame.width <= 0 || frame.height <= 0 || frame.row_pitch <= 0) {
        return {};
    }

    ColorClassification classification;
    const auto bounds = color_roi_bounds(box, effective_frame_width(frame), effective_frame_height(frame));
    if (!bounds.has_value()) {
        return classification;
    }
    if (!frame_covers(*bounds, frame)) {
        return classification;
    }

    int cue_pixels = 0;
    float cue_sum_x = 0.0f;
    float cue_sum_y = 0.0f;
    const int area = (bounds->right-bounds->left)*(bounds->bottom-bounds->top);
    if(enemy_cue_enabled) for (int y = bounds->top; y < bounds->bottom; ++y) {
        for (int x = bounds->left; x < bounds->right; ++x) {
            int r = 0;
            int g = 0;
            int b = 0;
            read_rgb(frame, x, y, r, g, b);

            if (palette.enemy.matches(r, g, b)) {
                ++cue_pixels;
                cue_sum_x += static_cast<float>(x);
                cue_sum_y += static_cast<float>(y);
            }
        }
    }

    if (area <= 0) {
        return classification;
    }

    if (friendly_filter_enabled && boundary_detector) {
        // Colour area is not marker evidence: a wall can occupy the same ratio
        // as a teammate cue. Require a compact complete component, including
        // markers cut by the old ROI boundary. Components crossing this local
        // patch edge are rejected by CueDetector, never reinterpreted as glyphs.
        const IntRect patch{std::max(frame.origin_x,bounds->left-19),
            std::max(frame.origin_y,bounds->top-19),
            std::min(frame.origin_x+frame.width,bounds->right+19),
            std::min(frame.origin_y+frame.height,bounds->bottom+19)};
        if (frame_covers(patch,frame)) {
            const int channels=frame.format==PixelFormat::BGRA8 ? 4 : 3;
            boundary_detector->set_enemy_color(palette.friendly);
            const auto* pixels=frame.data+(patch.top-frame.origin_y)*frame.row_pitch+
                (patch.left-frame.origin_x)*channels;
            const auto& marks=boundary_detector->detect(pixels,patch.right-patch.left,patch.bottom-patch.top,
                frame.row_pitch,frame.format,patch.left,patch.top);
            for (const auto& mark:marks) if (mark.x>=bounds->left && mark.x<bounds->right &&
                mark.y>=bounds->top-9 && mark.y+mark.size*.5f<bounds->bottom && mark.score>=.90f) {
                // Friendly is a hard veto, unlike a cue proposal. Require a
                // well-centred complete marker above the body boundary, not
                // a head/helmet highlight extending into the expanded patch.
                classification.is_friendly=true;return classification;
            }
        }
    }

    classification.has_cue = cue_pixels >= kCueMinPixels;
    if (cue_pixels > 0) {
        classification.cue_x = cue_sum_x / static_cast<float>(cue_pixels);
        classification.cue_y = cue_sum_y / static_cast<float>(cue_pixels);
        classification.cue_score = static_cast<float>(cue_pixels) / static_cast<float>(area);
    }

    const float enemy_ratio = classification.cue_score;
    if (kEnemyMaskMinRatio <= enemy_ratio && enemy_ratio <= kEnemyMaskMaxRatio) {
        classification.color_bonus = kMaxColorBonus;
    }
    return classification;
}

} // namespace

void VisionTargetSelector::set_marker_palette(const pipeline_contract::MarkerPalette& palette) {
    const auto same_band=[](const auto& a,const auto& b) {
        return a.lower_q==b.lower_q && a.upper_q==b.upper_q &&
            a.saturation_min==b.saturation_min && a.value_min==b.value_min &&
            a.fast_sector==b.fast_sector;
    };
    if (same_band(marker_palette_.enemy,palette.enemy) &&
        same_band(marker_palette_.friendly,palette.friendly)) return;
    // Drop all colour-derived evidence, but keep the generation counter so
    // a new target cannot inherit the last identity after a live edit.
    clear_tracking_state();
    clear_auto_fire_state();
    marker_palette_=palette;
    cue_detector_.set_enemy_color(palette.enemy);
}

void VisionTargetSelector::set_enemy_cue_enabled(bool enabled) {
    if (enemy_cue_enabled_==enabled) return;
    clear_tracking_state();
    clear_auto_fire_state();
    enemy_cue_enabled_=enabled;
}

void VisionTargetSelector::set_pickup_base_radius(float pixels) {
    if (!std::isfinite(pixels) || pixels<0)
        throw std::invalid_argument("pickup radius must be finite and nonnegative");
    pickup_base_radius_px_=pixels;
}

void VisionTargetSelector::set_cue_pickup_offset_y(float pixels) {
    if (!std::isfinite(pixels) || pixels < 10 || pixels > 512)
        throw std::invalid_argument("cue pickup offset must be within 10..512 pixels");
    if (cue_pickup_offset_y_px_==pixels) return;
    // The configured offset only supplies the point for a cue with no
    // person geometry. Preserve measured body references across this edit.
    if (cue_body_reference_ && !cue_body_reference_->target.candidate.has_body_geometry) {
        clear_tracking_state();
        clear_auto_fire_state();
    } else if (selection_.pending() && !selection_.pending()->candidate.has_body_geometry) {
        selection_.cancel_confirmation();
    }
    cue_pickup_offset_y_px_ = pixels;
}

void VisionTargetSelector::set_detection_policy(bool friendly, float height, float wide_height) {
    if (!std::isfinite(height) || height <= 0 || height >= 1 || !std::isfinite(wide_height) || wide_height <= 0 || wide_height >= 1)
        throw std::invalid_argument("target height ratios must be finite and inside (0, 1)");
    friendly_filter_enabled_ = friendly;
    target_height_ratio_ = height;
    target_wide_low_height_ratio_ = wide_height;
}

VisionTargetSelector::VisionTargetSelector(
    int frame_width,
    int frame_height,
    float pickup_base_radius_px,
    bool friendly_filter_enabled,
    float target_height_ratio,
    float target_wide_low_height_ratio)
    : friendly_filter_enabled_(friendly_filter_enabled),
      target_height_ratio_(target_height_ratio),
      target_wide_low_height_ratio_(target_wide_low_height_ratio),
      frame_width_(static_cast<float>(frame_width)),
      frame_height_(static_cast<float>(frame_height)),
      screen_center_x_(frame_width_ * 0.5f),
      screen_center_y_(frame_height_ * 0.5f),
      pickup_base_radius_px_(std::max(0.0f, pickup_base_radius_px)) {
    if (!std::isfinite(target_height_ratio_) || target_height_ratio_ <= 0.0f || target_height_ratio_ >= 1.0f ||
        !std::isfinite(target_wide_low_height_ratio_) || target_wide_low_height_ratio_ <= 0.0f || target_wide_low_height_ratio_ >= 1.0f) {
        throw std::invalid_argument("target height ratios must be finite and strictly between 0 and 1");
    }
    const float avg_dim = (frame_width_ + frame_height_) * 0.5f;
    const float frame_area = frame_width_ * frame_height_;
    tracking_radius_ = avg_dim * kTrackingRadiusRatio;
    pickup_confirm_radius_ = avg_dim * kPickupConfirmRadiusRatio;
    crosshair_priority_margin_ = avg_dim * kCrosshairPriorityMarginRatio;
    max_area_limit_ = frame_area * kMaxAreaLimitRatio;
}

void VisionTargetSelector::reset() {
    clear_tracking_state();
    clear_auto_fire_state();
    selection_.reset();
}

void VisionTargetSelector::clear_tracking_state() {
    pointed_candidate_.reset();
    range_generation_ = 0;
    directed_pickup_epoch_ = 0;
    gesture_spent_ = false;
    last_identity_evidence_ns_=0;
    association_ns_=0;
    association_velocity_valid_=false;
    association_ambiguous_=false;
    cue_identity_.reset();
    last_cue_frame_ns_ = 0;
    cue_body_reference_.reset();
    recent_person_.reset();
    last_target_center_.reset();
    selection_.clear();
    active_generation_had_enemy_evidence_ = false;
    selection_.matched();
    clear_cue_tracking();
    reset_motion_anchor();
}

void VisionTargetSelector::clear_cue_tracking() {
    has_cue_template_ = false;
    last_cue_point_.reset();
    last_target_offset_from_cue_.reset();
    cue_tracking_generation_ = 0;
    last_direct_cue_observation_ns_ = 0;
    last_cue_observation_ns_ = 0;
    cue_hold_frames_ = 0;
}

void VisionTargetSelector::clear_auto_fire_state() {
    auto_fire_holding_ = false;
    auto_fire_miss_frames_ = 0;
}

bool VisionTargetSelector::wants_color_frame() const {
    if (cue_identity_enabled_) return true;
    return selection_.has_identity() && last_cue_point_.has_value() && last_target_offset_from_cue_.has_value();
}

std::optional<VisionTargetSelector::FrameRegion> VisionTargetSelector::required_color_region(
    const DetectionBatch& batch) const {
    if (requires_full_color_frame()) return FrameRegion{0, 0, static_cast<int>(frame_width_), static_cast<int>(frame_height_)};
    IntRect merged{};
    bool has_merged = false;
    const int frame_width = static_cast<int>(frame_width_);
    const int frame_height = static_cast<int>(frame_height_);
    const auto last_target_center = last_target_center_;
    const auto merge_bounds = [&](const std::optional<IntRect>& bounds) {
        if (!bounds.has_value()) return;
        if (!has_merged) {
            merged = *bounds;
            has_merged = true;
            return;
        }
        merged.left = std::min(merged.left, bounds->left);
        merged.top = std::min(merged.top, bounds->top);
        merged.right = std::max(merged.right, bounds->right);
        merged.bottom = std::max(merged.bottom, bounds->bottom);
    };

    for (const auto& detection : batch.detections) {
        if (detection.color_classified) {
            continue;
        }

        const Rect box = to_rect(detection);
        const auto point = target_point(box);
        const bool tracking_candidate = tracking_distance(
            point.first,
            point.second,
            last_target_center).has_value();
        const float candidate_w = rect_width(box);
        const float candidate_h = rect_height(box);
        if (!passes_geometry_gate(candidate_w, candidate_h, tracking_candidate)) {
            continue;
        }

        const float min_conf = tracking_candidate
            ? kTrackingConfidenceThreshold
            : kPickupConfidenceThreshold;
        if (detection.conf < min_conf) {
            continue;
        }

        merge_bounds(color_roi_bounds(box, frame_width, frame_height));
        merge_bounds(motion_anchor_roi_bounds(
            box, frame_width, frame_height));
    }

    // Keep the previously confirmed appearance anchor readable even when the
    // detector reconstructs one body-box edge around a weapon or optic.  The
    // matcher searches from this anchor, not from the reconstructed box.
    if (has_motion_template_ && has_merged) {
        constexpr int kMaximumSearchRadius = 12;
        const int patch_radius =
            ((kMotionPatchWidth - 1) * motion_template_spacing_) / 2 + 1;
        const int margin = kMaximumSearchRadius + patch_radius;
        merge_bounds(IntRect{
            std::clamp(
                static_cast<int>(std::floor(motion_anchor_x_)) - margin,
                0, frame_width),
            std::clamp(
                static_cast<int>(std::floor(motion_anchor_y_)) - margin,
                0, frame_height),
            std::clamp(
                static_cast<int>(std::ceil(motion_anchor_x_)) + margin + 1,
                0, frame_width),
            std::clamp(
                static_cast<int>(std::ceil(motion_anchor_y_)) + margin + 1,
                0, frame_height),
        });
    }

    if (!batch.has_external_cue) {
        merge_bounds(cue_hold_search_region(batch.captured_at_ns));
    }
    if (has_merged) {
        // Include template context around every possible candidate center.
        // The extra pixel also covers rounding of the directly observed cue.
        constexpr int margin = std::max(kCuePatchAfter + 1, 19);
        merged.left = std::max(0, merged.left - margin);
        merged.top = std::max(0, merged.top - margin);
        merged.right = std::min(frame_width, merged.right + margin);
        merged.bottom = std::min(frame_height, merged.bottom + margin);
    }
    return has_merged ? std::optional<FrameRegion>(merged) : std::nullopt;

}

VisionResult VisionTargetSelector::empty_result(float boxes_seen) const {
    VisionResult result;
    result.selector_identity_protocol = true;
    result.selector_target_generation = selection_.generation();
    result.selector_target_changed = selection_.changed();
    result.screen_center_x = screen_center_x_;
    result.screen_center_y = screen_center_y_;
    result.target_x = screen_center_x_;
    result.target_y = screen_center_y_;
    result.boxes_seen = boxes_seen;
    return result;
}

VisionResult VisionTargetSelector::result_from_target(const TargetState& target, float boxes_seen) const {
    VisionResult result = empty_result(boxes_seen);
    result.has_target = true;
    result.has_selected_detection = target.candidate.has_source_detection;
    result.selected_detection_index = target.candidate.source_detection_index;
    result.has_body_box = target.candidate.has_body_geometry;
    result.target_x = target.candidate.target_x;
    result.target_y = target.candidate.target_y;
    result.dx = result.target_x - result.screen_center_x;
    result.dy = result.target_y - result.screen_center_y;
    result.body_x1 = target.candidate.body_box.left;
    result.body_y1 = target.candidate.body_box.top;
    result.body_x2 = target.candidate.body_box.right;
    result.body_y2 = target.candidate.body_box.bottom;
    result.has_aim_region =
        rect_width(target.candidate.aim_region) > 1.0f &&
        rect_height(target.candidate.aim_region) > 1.0f;
    result.aim_region_x1 = target.candidate.aim_region.left;
    result.aim_region_y1 = target.candidate.aim_region.top;
    result.aim_region_x2 = target.candidate.aim_region.right;
    result.aim_region_y2 = target.candidate.aim_region.bottom;
    result.target_source = target.candidate.source;
    result.target_tier = source_equals(target.candidate.source,"cue_hold") && !target.candidate.has_body_geometry
        ? "cue_unpaired" : target_tier_for_source(target.candidate.source);
    result.aim_authority = aim_authority_for_source(target.candidate.source);
    result.fire_authority = fire_authority_for_source(target.candidate.source);
    result.enemy_cue_current = candidate_has_enemy_evidence(target.candidate);
    result.enemy_identity_confirmed = active_generation_had_enemy_evidence_ ||
        result.enemy_cue_current;
    result.association_stage = target.candidate.source;
    result.target_confidence = target.candidate.conf;
    result.intent_applied = target.intent_applied;
    result.intent_decision = target.intent_decision;
    result.intent_score = target.intent_score;
    return result;
}

VisionTargetSelector::Rect VisionTargetSelector::to_rect(const Detection& detection) const {
    return {
        detection.x1,
        detection.y1,
        detection.x2,
        detection.y2,
    };
}

std::pair<float, float> VisionTargetSelector::target_point(const Rect& box) const {
    const auto geometry = pipeline_contract::body_aim_geometry(box.left, box.top, box.right, box.bottom,
        target_height_ratio_, target_wide_low_height_ratio_);
    return {geometry.aim_x, geometry.aim_y};
}

VisionTargetSelector::Rect VisionTargetSelector::fallback_aim_region(const Rect& box) const {
    // Lightweight V1 geometry: keep R around the pose-aware default point,
    // rather than relabelling most of the detector box as upper chest/head.
    // This owner can later be replaced by a calibrated body/pose estimator
    // without changing the downstream I/R/D/T control contract.
    const auto geometry = pipeline_contract::body_aim_geometry(box.left, box.top, box.right, box.bottom,
        target_height_ratio_, target_wide_low_height_ratio_);
    return {geometry.left, geometry.top, geometry.right, geometry.bottom};
}

VisionTargetSelector::Rect VisionTargetSelector::fire_zone(const Rect& box) const {
    const float box_w = rect_width(box);
    const float box_h = rect_height(box);
    return {
        box.left + (box_w * kFireShrinkX),
        box.top + (box_h * kFireShrinkTop),
        box.right - (box_w * kFireShrinkX),
        box.bottom - (box_h * kFireShrinkBottom),
    };
}

DetectionBatch VisionTargetSelector::annotate_colors(
    const DetectionBatch& batch,
    const ColorFrameView& frame) const {
    DetectionBatch annotated = apply_detection_policy(batch);
    for (auto& detection : annotated.detections) {
        const ColorClassification classification = classify_color(to_rect(detection), frame, friendly_filter_enabled_, enemy_cue_enabled_, marker_palette_,
            &friendly_boundary_detector_);
        detection.color_bonus = classification.color_bonus;
        detection.is_friendly = classification.is_friendly;
        detection.color_classified = true;
        detection.has_cue_point = classification.has_cue;
        detection.cue_x = classification.cue_x;
        detection.cue_y = classification.cue_y;
        detection.cue_score = classification.cue_score;

        if (!detection.is_friendly && annotated.has_external_cue) {
            const auto bounds = color_roi_bounds(
                to_rect(detection),
                effective_frame_width(frame),
                effective_frame_height(frame));
            if (bounds.has_value()
                && rect_contains_point(*bounds, batch.external_cue_x, batch.external_cue_y)) {
                detection.has_cue_point = true;
                detection.cue_x = batch.external_cue_x;
                detection.cue_y = batch.external_cue_y;
                detection.cue_score = std::max(detection.cue_score, batch.external_cue_score);
                detection.color_bonus = std::max(detection.color_bonus, kMaxColorBonus);
            }
        }
    }
    return annotated;
}

void VisionTargetSelector::update_selected_cue_template(
    const Detection& detection, const ColorFrameView& frame) {
    // Only a directly observed person may establish the reference.
    if (!detection.has_cue_point) return;
    has_cue_template_ = sample_cue_patch(
        frame, detection.cue_x, detection.cue_y, cue_template_, marker_palette_.enemy);
}

void VisionTargetSelector::reset_motion_anchor() {
    motion_body_reference_.reset();
    motion_template_.fill(0.0f);
    motion_template_box_ = {};
    motion_anchor_x_ = 0.0f;
    motion_anchor_y_ = 0.0f;
    motion_template_spacing_ = 1;
    motion_anchor_misses_ = 0;
    has_motion_template_ = false;
}

std::optional<float> VisionTargetSelector::refine_cue_hold_lateral_x(
    const ColorFrameView* frame,
    float nominal_x,
    float nominal_y,
    float body_width) const {
    if (frame == nullptr || frame->data == nullptr || !has_motion_template_ ||
        !std::isfinite(nominal_x) || !std::isfinite(nominal_y) ||
        !std::isfinite(body_width) || body_width < 12.0f) {
        return std::nullopt;
    }
    const int max_dx = std::clamp(
        static_cast<int>(std::lround(body_width * 0.40f)), 6, kMotionSearchRadiusMax);
    const MotionPatchWindow window(
        *frame, nominal_x, nominal_y, max_dx, motion_template_spacing_);
    const MotionPatchReference reference(motion_template_);
    std::array<float, kMotionPatchSamples> patch{};
    float nominal_score = -1.0f;
    if (window.sample(nominal_x, nominal_y, patch)) {
        nominal_score = normalized_patch_correlation(reference, patch);
    }

    float best_score = nominal_score;
    int best_dx = 0;
    int best_dy = 0;
    for (int dy : {-2, 0, 2}) {
        const float sy = nominal_y + static_cast<float>(dy);
        for (int dx = -max_dx; dx <= max_dx; dx += 2) {
            if (!window.sample(nominal_x + static_cast<float>(dx), sy, patch)) {
                continue;
            }
            const float score = normalized_patch_correlation(reference, patch);
            if (score > best_score) {
                best_score = score;
                best_dx = dx;
                best_dy = dy;
            }
        }
    }
    // 1 px local refinement around the coarse lateral peak.
    const int coarse_dx = best_dx;
    const float best_y = nominal_y + static_cast<float>(best_dy);
    for (int dx : {coarse_dx - 1, coarse_dx + 1}) {
        if (dx < -max_dx || dx > max_dx) continue;
        if (!window.sample(nominal_x + static_cast<float>(dx), best_y, patch)) {
            continue;
        }
        const float score = normalized_patch_correlation(reference, patch);
        if (score > best_score) {
            best_score = score;
            best_dx = dx;
        }
    }
    if (best_dx == 0 || best_score < 0.72f || best_score < nominal_score + 0.08f) {
        return std::nullopt;
    }
    return nominal_x + static_cast<float>(best_dx);
}

void VisionTargetSelector::apply_motion_body_reference(VisionResult& result,const Detection& detection) {
    if (!result.has_target || !selection_.active() || !detection.has_motion_anchor) return;
    const auto& current=*selection_.active();
    if (source_equals(current.candidate.source,"observed")) {
        motion_body_reference_=MotionBodyReference{current,detection.motion_anchor_x,
            detection.motion_anchor_y,selection_.generation()};
        auto& anatomy=motion_body_reference_->target.candidate;
        anatomy.target_y=result.target_y;
        anatomy.aim_region.top=result.aim_region_y1;
        anatomy.aim_region.bottom=result.aim_region_y2;
        return;
    }
    if ((!source_equals(current.candidate.source,"associated_weak") &&
         !source_equals(current.candidate.source,"weak_observed")) ||
        !motion_body_reference_ || motion_body_reference_->generation!=selection_.generation() ||
        detection.motion_anchor_score<.45f) return;
    const auto& reference=*motion_body_reference_;
    const float dx=detection.motion_anchor_x-reference.x,dy=detection.motion_anchor_y-reference.y;
    auto held=current;auto& c=held.candidate;const auto& r=reference.target.candidate;
    c.target_x=r.target_x+dx;c.target_y=target_point(r.body_box).second+dy;
    c.body_box=shift_rect(r.body_box,dx,dy);
    c.aim_region=shift_rect(fallback_aim_region(r.body_box),dx,dy);c.fire_zone=shift_rect(r.fire_zone,dx,dy);
    // Current weak pixels own translation, never a new body shape. Retain the
    // weak source/confidence and identity; this does not promote fire authority.
    selection_.observe(held,false);last_target_center_=std::make_pair(c.target_x,c.target_y);
    // Translate the same anatomical reference that the controller received.
    // Keep the measured-box correspondence above independent of this offset.
    c.target_y=r.target_y+dy;
    c.aim_region=shift_rect(r.aim_region,dx,dy);
    auto corrected=result_from_target(held,result.boxes_seen);
    corrected.selection_diagnostics=result.selection_diagnostics;
    corrected.motion_cue_id=result.motion_cue_id;
    corrected.motion_cue_x=result.motion_cue_x;corrected.motion_cue_y=result.motion_cue_y;
    result=std::move(corrected);
}

void VisionTargetSelector::update_selected_motion_anchor(
    Detection& detection,
    const ColorFrameView& frame) {
    detection.has_motion_anchor = false;
    detection.motion_anchor_score = 0.0f;
    const Rect box = to_rect(detection);
    const float width = rect_width(box);
    const float height = rect_height(box);
    if (width < 8.0f || height < 12.0f) {
        reset_motion_anchor();
        return;
    }

    const float expected_x = (box.left + box.right) * 0.5f;
    const float expected_y = box.top + height * 0.30f;
    const int detected_spacing = std::clamp(
        static_cast<int>(std::lround(
            std::min(width / 18.0f, height / 36.0f))),
        1, kMotionSpacingMax);
    const float previous_width = rect_width(motion_template_box_);
    const float previous_height = rect_height(motion_template_box_);
    const float previous_center_x =
        (motion_template_box_.left + motion_template_box_.right) * 0.5f;
    const float previous_center_y =
        (motion_template_box_.top + motion_template_box_.bottom) * 0.5f;
    const float center_distance = std::hypot(
        expected_x - previous_center_x,
        (box.top + height * 0.5f) - previous_center_y);
    const float continuity_radius = std::max(
        24.0f, std::max(previous_width, previous_height) * 0.85f);
    const bool continuous_target =
        has_motion_template_ &&
        (rect_iou(box, motion_template_box_) > 0.02f ||
         center_distance <= continuity_radius);
    // Detector width/height may change when a weapon cuts into one box edge.
    // Keep the already confirmed appearance scale for a continuous target;
    // correlation failure, rather than box geometry alone, decides when to
    // reacquire a new template scale.
    const int spacing =
        continuous_target ? motion_template_spacing_ : detected_spacing;

    const int search_radius = continuous_target ? std::clamp(
        static_cast<int>(std::lround(std::min(width, height) * 0.20f)), 4, kMotionSearchRadiusMax) : 0;
    const MotionPatchWindow window(frame, continuous_target ? motion_anchor_x_ : expected_x,
        continuous_target ? motion_anchor_y_ : expected_y, search_radius, spacing);
    std::array<float, kMotionPatchSamples> patch{};
    if (!continuous_target) {
        reset_motion_anchor();
        if (!window.sample(expected_x, expected_y, patch)) {
            return;
        }
        std::copy(patch.begin(), patch.end(), motion_template_.begin());
        motion_template_box_ = box;
        motion_anchor_x_ = expected_x;
        motion_anchor_y_ = expected_y;
        motion_template_spacing_ = spacing;
        has_motion_template_ = true;
        detection.has_motion_anchor = true;
        detection.motion_anchor_x = expected_x;
        detection.motion_anchor_y = expected_y;
        detection.motion_anchor_score = 0.35f;
        return;
    }

    const float search_center_x = motion_anchor_x_;
    const float search_center_y = motion_anchor_y_;
    float best_score = -1.0f;
    int best_dx = 0;
    int best_dy = 0;
    std::array<float, kMotionPatchSamples> best_patch{};
    const MotionPatchReference reference(motion_template_);
    for (int dy = -search_radius; dy <= search_radius; ++dy) {
        for (int dx = -search_radius; dx <= search_radius; ++dx) {
            // The correlation anchor must lie inside this currently observed
            // person. An identical background patch outside the body is not
            // evidence of this person's motion, regardless of match score.
            const float sample_x = search_center_x + static_cast<float>(dx);
            const float sample_y = search_center_y + static_cast<float>(dy);
            if (sample_x < box.left || sample_x > box.right ||
                sample_y < box.top || sample_y > box.bottom) continue;
            if (!window.sample(sample_x, sample_y, patch)) {
                continue;
            }
            const float score = normalized_patch_correlation(reference, patch);
            if (score <= best_score) continue;
            best_score = score;
            best_dx = dx;
            best_dy = dy;
            best_patch = patch;
        }
    }
    if (best_score < 0.50f) {
        ++motion_anchor_misses_;
        if (motion_anchor_misses_ >= 2) {
            reset_motion_anchor();
        }
        return;
    }

    motion_anchor_misses_ = 0;
    motion_anchor_x_ = search_center_x + static_cast<float>(best_dx);
    motion_anchor_y_ = search_center_y + static_cast<float>(best_dy);
    motion_template_box_ = box;
    detection.has_motion_anchor = true;
    detection.motion_anchor_x = motion_anchor_x_;
    detection.motion_anchor_y = motion_anchor_y_;
    detection.motion_anchor_score = std::clamp(
        (best_score - 0.40f) / 0.50f, 0.0f, 1.0f);

    if (best_score >= 0.65f) {
        constexpr float kTemplateUpdateAlpha = 0.12f;
        for (std::size_t index = 0;
             index < motion_template_.size(); ++index) {
            motion_template_[index] =
                motion_template_[index] *
                    (1.0f - kTemplateUpdateAlpha) +
                best_patch[index] * kTemplateUpdateAlpha;
        }
    }
}

bool VisionTargetSelector::is_crosshair_inside_zone(const Rect& zone) const {
    return (zone.left - kAutoFireEdgePadding) <= screen_center_x_
        && screen_center_x_ <= (zone.right + kAutoFireEdgePadding)
        && (zone.top - kAutoFireEdgePadding) <= screen_center_y_
        && screen_center_y_ <= (zone.bottom + kAutoFireEdgePadding);
}

bool VisionTargetSelector::update_auto_fire(const TargetState* target) {
    if (target != nullptr && is_crosshair_inside_zone(target->candidate.fire_zone)) {
        auto_fire_holding_ = true;
        auto_fire_miss_frames_ = 0;
        return true;
    }

    if (target != nullptr) {
        clear_auto_fire_state();
        return false;
    }

    if (auto_fire_holding_) {
        auto_fire_miss_frames_ += 1;
        if (auto_fire_miss_frames_ >= kAutoFireReleaseGraceFrames) {
            clear_auto_fire_state();
            return false;
        }
    }

    return auto_fire_holding_;
}

bool VisionTargetSelector::passes_geometry_gate(float box_w, float box_h, bool tracking_candidate) const {
    return pipeline_contract::body_geometry_admitted(box_w, box_h, frame_width_, frame_height_, tracking_candidate);
}

std::optional<VisionTargetSelector::Candidate> VisionTargetSelector::build_candidate(
    const Detection& detection,
    std::uint32_t source_detection_index,
    const std::optional<std::pair<float, float>>& last_target_center) const {
    auto reject = [&](const char* reason) -> std::optional<Candidate> {
        if (source_detection_index < diagnostics_.count) diagnostics_.boxes[source_detection_index].gate=reason;
        return std::nullopt;
    };
    const Rect box = to_rect(detection);
    const float box_w = rect_width(box);
    const float box_h = rect_height(box);
    if (box_w <= 0.0f || box_h <= 0.0f) {
        return reject("invalid_geometry");
    }
    // The production cod_combined_single_cls model has exactly one semantic
    // target class at index 0. Unknown/multi-class outputs must fail closed;
    // a cyan friendly marker is an independent hard rejection.
    if (detection.class_id != 0 || detection.is_friendly) {
        return reject(detection.is_friendly ? "friendly_color" : "wrong_class");
    }

    const auto point = target_point(box);
    if (detection.has_cue_point && !cue_aim_is_below_marker(point.second,detection.cue_y,detection.cue_size))
        return reject("aim_overlaps_cue");
    Candidate observed;
    observed.has_source_detection = true;
    observed.source_detection_index = source_detection_index;
    observed.target_x = point.first;
    observed.target_y = point.second;
    observed.conf = detection.conf;
    observed.color_bonus = detection.color_bonus;
    observed.has_cue = detection.has_cue_point;
    observed.cue_x = detection.cue_x;
    observed.cue_y = detection.cue_y;
    observed.cue_score = detection.cue_score;
    observed.body_box = box;
    observed.aim_region = fallback_aim_region(box);
    observed.fire_zone = fire_zone(box);
    observed.source = "observed";

    const bool tracking_candidate = tracking_distance(
        observed.target_x,
        observed.target_y,
        last_target_center).has_value();
    if (!passes_geometry_gate(box_w, box_h, tracking_candidate)) {
        return reject("body_geometry_gate");
    }
    if (!pipeline_contract::PersonTargetPolicy::admits(detection.conf, tracking_candidate)) {
        return reject(tracking_candidate ? "tracking_confidence" : "pickup_confidence");
    }

    const bool active_match = active_target_matches_candidate(observed);
    if (source_detection_index < diagnostics_.count) {
        diagnostics_.boxes[source_detection_index].active_match=active_match;
        diagnostics_.boxes[source_detection_index].within_pickup=candidate_within_pickup_envelope(observed);
    }
    // A current non-friendly person has full observed authority. Marker
    // presence and posture do not change its admission or ranking weight.
    if (source_detection_index < diagnostics_.count) diagnostics_.boxes[source_detection_index].gate="admitted_for_ranking";
    return observed;
}

std::optional<VisionTargetSelector::Candidate> VisionTargetSelector::build_weak_association_candidate(
    const Detection& detection,
    std::uint32_t source_detection_index) const {
    if (!selection_.has_identity() || !last_target_center_.has_value()) {
        return std::nullopt;
    }
    if (detection.class_id != 0 || detection.is_friendly
        || detection.conf < kWeakAssociationConfidenceThreshold
        || detection.conf >= kTrackingConfidenceThreshold) {
        return std::nullopt;
    }

    const Rect box = to_rect(detection);
    const float box_w = rect_width(box);
    const float box_h = rect_height(box);
    if (box_w <= 0.0f || box_h <= 0.0f) {
        return std::nullopt;
    }

    const auto point = target_point(box);
    if (detection.has_cue_point && !cue_aim_is_below_marker(point.second,detection.cue_y,detection.cue_size))
        return std::nullopt;
    Candidate weak;
    weak.has_source_detection = true;
    weak.source_detection_index = source_detection_index;
    weak.target_x = point.first;
    weak.target_y = point.second;
    weak.conf = detection.conf;
    weak.color_bonus = detection.color_bonus;
    weak.has_cue = detection.has_cue_point;
    weak.cue_x = detection.cue_x;
    weak.cue_y = detection.cue_y;
    weak.cue_score = detection.cue_score;
    weak.body_box = box;
    weak.aim_region = fallback_aim_region(box);
    weak.fire_zone = fire_zone(box);
    weak.source = "associated_weak";

    if (!passes_geometry_gate(box_w, box_h, true)) {
        return std::nullopt;
    }
    if (!tracking_distance(weak.target_x, weak.target_y, last_target_center_).has_value()) {
        return std::nullopt;
    }
    if (!active_target_matches_candidate(weak)) {
        return std::nullopt;
    }
    return weak;
}

void VisionTargetSelector::build_candidates(
    const DetectionBatch& batch,
    const std::optional<std::pair<float, float>>& last_target_center) {
    candidate_scratch_.clear();
    candidate_scratch_.reserve(batch.detections.size());
    for (std::size_t index = 0; index < batch.detections.size(); ++index) {
        const auto candidate = build_candidate(
            batch.detections[index],
            static_cast<std::uint32_t>(index),
            last_target_center);
        if (candidate.has_value()) {
            candidate_scratch_.push_back(*candidate);
        }
    }
}

std::optional<VisionTargetSelector::TargetState> VisionTargetSelector::select_weak_association(
    const DetectionBatch& batch) const {
    if (!selection_.has_identity()) {
        return std::nullopt;
    }

    std::optional<std::pair<float, Candidate>> best;
    for (std::size_t index = 0; index < batch.detections.size(); ++index) {
        const auto candidate = build_weak_association_candidate(
            batch.detections[index],
            static_cast<std::uint32_t>(index));
        if (!candidate.has_value()) {
            continue;
        }
        const float distance = point_distance(
            {candidate->target_x, candidate->target_y},
            {selection_.active()->candidate.target_x, selection_.active()->candidate.target_y});
        if (!best.has_value()
            || distance < best->first
            || (std::fabs(distance - best->first) < 0.001f
                && candidate->conf > best->second.conf)) {
            best = std::make_pair(distance, *candidate);
        }
    }

    if (!best.has_value()) {
        return std::nullopt;
    }
    return target_from_candidate(best->second, selection_.active()->score);
}

float VisionTargetSelector::crosshair_distance(float x, float y) const {
    return std::hypot(x - screen_center_x_, y - screen_center_y_);
}

bool VisionTargetSelector::candidate_within_pickup_envelope(
    const Candidate& candidate) const {
    const float normalized_height = rect_height(candidate.body_box) /
        std::max(1.0f, frame_height_);
    const float radius = pipeline_contract::target_scaled_pickup_radius(
        pickup_base_radius_px_, normalized_height);
    return crosshair_distance(candidate.target_x, candidate.target_y) <= radius;
}

std::optional<float> VisionTargetSelector::tracking_distance(
    float x,
    float y,
    const std::optional<std::pair<float, float>>& last_target_center) const {
    if (!last_target_center.has_value()) {
        return std::nullopt;
    }
    const float distance = point_distance({x, y}, *last_target_center);
    if (distance >= tracking_radius_) {
        return std::nullopt;
    }
    return distance;
}

float VisionTargetSelector::tracking_bonus_for_distance(const std::optional<float>& distance) const {
    if (!distance.has_value()) {
        return 0.0f;
    }
    const float proximity = 1.0f - (*distance / tracking_radius_);
    return kTrackingBonus * proximity;
}

VisionTargetSelector::ScoredCandidate VisionTargetSelector::score_candidate(
    const Candidate& candidate,
    const std::optional<std::pair<float, float>>& last_target_center,
    const pipeline_contract::UserAimIntent* intent) const {
    const float half_w = frame_width_ * 0.5f;
    const float half_h = frame_height_ * 0.5f;
    const float norm_dx = (candidate.target_x - screen_center_x_) / half_w;
    const float norm_dy = (candidate.target_y - screen_center_y_) / half_h;
    float score =
        (-std::hypot(norm_dx, norm_dy) * kDistanceScoreScale)
        + (candidate.conf * kConfidenceScoreScale);

    const float area = rect_width(candidate.body_box) * rect_height(candidate.body_box);
    if (area > max_area_limit_) {
        score -= (area - max_area_limit_) * 0.1f;
    }
    const float normalized_height = rect_height(candidate.body_box) /
        std::max(1.0f, static_cast<float>(frame_height_));
    score += normalized_height * kTargetHeightScoreScale;
    const std::optional<float> distance = tracking_distance(
        candidate.target_x,
        candidate.target_y,
        last_target_center);
    score += tracking_bonus_for_distance(distance);
    const IntentScore intent_score = score_intent(
        candidate,
        screen_center_x_,
        screen_center_y_,
        frame_width_,
        frame_height_,
        intent);
    score += intent_score.bonus;

    ScoredCandidate scored;
    scored.candidate = candidate;
    scored.score = score;
    scored.has_tracking_distance = distance.has_value();
    scored.tracking_distance = distance.value_or(0.0f);
    scored.intent_applied = intent_score.applied;
    scored.intent_decision = intent_score.decision;
    scored.intent_score = intent_score.bonus;
    return scored;
}

VisionTargetSelector::TargetState VisionTargetSelector::target_from_candidate(
    const Candidate& candidate,
    float score) const {
    TargetState target;
    target.candidate = candidate;
    target.score = score;
    return target;
}

VisionTargetSelector::TargetState VisionTargetSelector::target_from_scored_candidate(
    const ScoredCandidate& scored) const {
    TargetState target = target_from_candidate(scored.candidate, scored.score);
    target.intent_applied = scored.intent_applied;
    target.intent_decision = scored.intent_decision;
    target.intent_score = scored.intent_score;
    return target;
}

bool VisionTargetSelector::boxes_match(const Rect& lhs, const Rect& rhs) const {
    if (cue_identity_enabled_) {
        const float small_width=std::min(rect_width(lhs),rect_width(rhs));
        const float large_width=std::max(rect_width(lhs),rect_width(rhs));
        // Broad containment alone does not establish person identity. A
        // much smaller box at the side of a close actor is a different object;
        // centered fragments and uniform ADS scale changes remain matchable.
        if (large_width>2.5f*small_width &&
            std::abs(rect_center(lhs).first-rect_center(rhs).first)>std::max(8.f,.65f*small_width)) return false;
    }
    if (rect_iou(lhs, rhs) >= kActiveTargetIouThreshold) {
        return true;
    }

    const auto lhs_center = rect_center(lhs);
    const auto rhs_center = rect_center(rhs);
    const float lhs_w = rect_width(lhs);
    const float rhs_w = rect_width(rhs);
    const float lhs_h = rect_height(lhs);
    const float rhs_h = rect_height(rhs);
    const float allowed_dx = std::max(8.0f, std::max(lhs_w, rhs_w) * kActiveTargetCenterXRatio);
    const float allowed_dy = std::max(8.0f, std::max(lhs_h, rhs_h) * kActiveTargetCenterYRatio);
    if (std::fabs(lhs_center.first - rhs_center.first) <= allowed_dx
        && std::fabs(lhs_center.second - rhs_center.second) <= allowed_dy) {
        return true;
    }

    const float overlap_x = std::max(0.0f, std::min(lhs.right, rhs.right) - std::max(lhs.left, rhs.left));
    const float min_width = std::min(lhs_w, rhs_w);
    const float overlap_x_ratio = min_width > 0.0f ? (overlap_x / min_width) : 0.0f;
    const float vertical_reacquire_dy = std::max(8.0f, std::max(lhs_h, rhs_h) * 0.75f);
    return overlap_x_ratio >= 0.70f
        && std::fabs(lhs_center.first - rhs_center.first) <= (allowed_dx * 0.75f)
        && std::fabs(lhs_center.second - rhs_center.second) <= vertical_reacquire_dy;
}

bool VisionTargetSelector::targets_match(const TargetState& lhs, const TargetState& rhs) const {
    if (lhs.candidate.has_body_geometry && rhs.candidate.has_body_geometry &&
        boxes_match(lhs.candidate.body_box, rhs.candidate.body_box)) {
        return true;
    }
    return point_distance(
        {lhs.candidate.target_x, lhs.candidate.target_y},
        {rhs.candidate.target_x, rhs.candidate.target_y}) <= pickup_confirm_radius_;
}

bool VisionTargetSelector::active_target_matches_candidate(const Candidate& candidate) const {
    if (!selection_.has_identity()) {
        return false;
    }

    if (selection_.active()->candidate.has_body_geometry && candidate.has_body_geometry &&
        boxes_match(selection_.active()->candidate.body_box, candidate.body_box)) {
        return true;
    }

    return point_distance(
        {candidate.target_x, candidate.target_y},
        {selection_.active()->candidate.target_x, selection_.active()->candidate.target_y}) <= pickup_confirm_radius_;
}

bool VisionTargetSelector::candidate_has_enemy_evidence(const Candidate& candidate) const {
    return candidate.has_cue || candidate.color_bonus > 0.0f;
}

std::optional<VisionTargetSelector::TargetState> VisionTargetSelector::confirm_pickup(
    const TargetState& target,
    bool allow_single_frame_pickup) {
    const bool credible_person_pickup = allow_single_frame_pickup &&
        source_equals(target.candidate.source, "observed") &&
        target.candidate.conf >= pipeline_contract::PersonTargetPolicy::single_frame_confidence;
    const auto& pending = selection_.pending();
    const bool same_scope = pending && pending->directed_pickup_epoch == target.directed_pickup_epoch;
    const bool fresh_pair = !target.directed_pickup_epoch || (same_scope &&
        target.directed_sample_ns > pending->directed_sample_ns &&
        target.directed_sample_ns - pending->directed_sample_ns <= 40'000'000ull);
    return selection_.confirm(target, same_scope && fresh_pair && targets_match(*pending, target),
        credible_person_pickup && !target.directed_pickup_epoch, kPickupConfirmFrames);
}

void VisionTargetSelector::clear_pending() {
    selection_.cancel_confirmation();
}

std::optional<VisionTargetSelector::TargetState> VisionTargetSelector::commit_target(
    const TargetState& target,
    bool allow_single_frame_pickup) {
    const bool begins_new_generation = !selection_.has_identity() ||
        !targets_match(*selection_.active(), target);
    if (begins_new_generation && !target.range_transfer && !target.directed_pickup_epoch &&
        !candidate_within_pickup_envelope(target.candidate)) {
        diagnostics_.outcome="outside_pickup_envelope";
        clear_pending();
        return std::nullopt;
    }

    std::optional<TargetState> committed = target;
    if (!selection_.has_identity()) {
        committed = confirm_pickup(target, allow_single_frame_pickup);
        if (!committed.has_value()) {
            diagnostics_.outcome="pickup_confirmation_pending";
            return std::nullopt;
        }
    } else {
        clear_pending();
    }

    const bool is_replacement = selection_.has_identity() &&
        !targets_match(*selection_.active(), *committed);
    const bool begins_confirmed_generation =
        !selection_.has_identity() || is_replacement;
    if (begins_confirmed_generation) {
        // Cue geometry belongs to the confirmed target generation.  Clear it
        // before committing a replacement so a new target's first cue starts
        // from its own person+cue pair rather than the previous target's
        // smoothed offset.
        clear_cue_tracking();
    }

    if (begins_confirmed_generation) {
        active_generation_had_enemy_evidence_ =
            candidate_has_enemy_evidence(committed->candidate);
    } else {
        active_generation_had_enemy_evidence_ =
            active_generation_had_enemy_evidence_
            || candidate_has_enemy_evidence(committed->candidate);
    }

    TargetState stored_target = *committed;
    stored_target.intent_applied = false;
    stored_target.intent_decision = "none";
    stored_target.intent_score = 0.0f;
    selection_.commit(stored_target, begins_confirmed_generation);
    if (begins_confirmed_generation) {
        directed_pickup_epoch_ = target.directed_pickup_epoch;
        range_generation_ = target.range_transfer || directed_pickup_epoch_ ? selection_.generation() : 0;
        if ((is_replacement || directed_pickup_epoch_) && committed->intent_applied) gesture_spent_ = true;
    }
    selection_.matched();
    last_target_center_ = {
        selection_.active()->candidate.target_x,
        selection_.active()->candidate.target_y,
    };
    return committed;
}

std::optional<VisionTargetSelector::TargetState> VisionTargetSelector::admit_cue_candidate(
    const Candidate& candidate, const pipeline_contract::UserAimIntent* intent) const {
    if (!active_target_matches_candidate(candidate) && !candidate_within_pickup_envelope(candidate))
        return std::nullopt;
    auto scored = score_candidate(candidate, last_target_center_, intent);
    scored.score = candidate.conf * kConfidenceScoreScale;
    TargetDecisionPolicy policy(decision_context(intent));
    policy.consider(scored,{active_target_matches_candidate(candidate),candidate_within_pickup_envelope(candidate),0});
    const auto ranked=policy.rank();
    if(!ranked.chosen) return std::nullopt;
    return target_from_scored_candidate(*ranked.chosen);
}

TargetDecisionContext VisionTargetSelector::decision_context(
    const pipeline_contract::UserAimIntent* intent) const {
    TargetDecisionContext context;
    context.center_x=screen_center_x_; context.center_y=screen_center_y_;
    context.proximity_margin=crosshair_priority_margin_;
    context.has_identity=selection_.has_identity();
    context.retained_target=selection_.active() ? &selection_.active()->candidate : nullptr;
    context.predict_association=cue_identity_enabled_ && association_velocity_valid_ &&
        association_generation_==selection_.generation() && selection_frame_ns_>association_ns_ &&
        selection_frame_ns_-association_ns_<=40'000'000ull;
    if(context.predict_association) {
        const float seconds=float(selection_frame_ns_-association_ns_)*1e-9f;
        context.association_motion_px={association_velocity_.first*seconds,association_velocity_.second*seconds};
    }
    if(intent) context.intent=*intent;
    context.tracking_radius=tracking_radius_;
    if(intent && intent->aiming && intent->independent_axes) {
        const auto& execution=intent->execution;
        context.executing=execution.selector_generation!=0 &&
            execution.selector_generation==selection_.generation() && selection_frame_ns_!=0 &&
            std::isfinite(execution.valid_until_seconds) &&
            double(selection_frame_ns_)*1e-9<=execution.valid_until_seconds &&
            std::isfinite(execution.source_point_px.x) && std::isfinite(execution.source_point_px.y);
    }
    return context;
}

VisionTargetSelector::CandidateSelection
VisionTargetSelector::select_candidate_targets(
    const std::vector<Candidate>& candidates,
    const std::optional<std::pair<float, float>>& last_target_center,
    const pipeline_contract::UserAimIntent* intent,
    const DetectionBatch& batch) {
    const auto context=decision_context(intent);
    const double capture_seconds = static_cast<double>(batch.captured_at_ns) * 1e-9;
    const double intent_age = intent ? capture_seconds - intent->timestamp.value : -1.;
    const bool explicit_exit = intent &&
        intent->purpose == pipeline_contract::UserAimIntentPurpose::HandoverTarget;
    const bool initial = !selection_.has_identity() && intent && intent->directed_pickup_epoch != 0;
    const bool can_point = (selection_.has_identity() || initial) && !gesture_spent_ && intent &&
        intent->independent_axes && intent->valid && intent->aiming && intent->has_direction &&
        intent_age >= 0. && intent_age <= .040 && ((!initial && explicit_exit) || intent->strength >= .3f);
    if (!intent || !intent->aiming || !intent->valid) gesture_spent_ = false;
    const Candidate* pointed = nullptr;
    unsigned hits = 0;
    TargetDecisionPolicy policy(context);
    const std::pair<float,float> predicted_center{
        association_center_.first+context.association_motion_px.x,
        association_center_.second+context.association_motion_px.y};
    for(const auto& candidate : candidates) {
        TargetCandidateEvidence evidence;
        evidence.active_match=active_target_matches_candidate(candidate);
        evidence.within_pickup=candidate_within_pickup_envelope(candidate);
        if (can_point && !evidence.active_match && candidate.has_source_detection &&
            candidate.has_body_geometry && source_equals(candidate.source, "observed") &&
            candidate.conf >= pipeline_contract::PersonTargetPolicy::single_frame_confidence) {
            // The forward ray must intersect the visible body rectangle. Count in-range
            // alternatives too: a nearer body on the same ray makes a distant choice ambiguous.
            const auto& box = candidate.body_box;
            const auto& direction = intent->direction;
            const float x = (box.left + box.right) * .5f - screen_center_x_;
            const float y = (box.top + box.bottom) * .5f - screen_center_y_;
            const float support = (std::fabs(direction.y) * (box.right - box.left) +
                std::fabs(direction.x) * (box.bottom - box.top)) * .5f;
            if (x * direction.x + y * direction.y > 0 &&
                std::fabs(x * direction.y - y * direction.x) <= support) {
                ++hits;
                if (!evidence.within_pickup) pointed = &candidate;
            }
        }
        if(!evidence.active_match && !evidence.within_pickup) {
            if(candidate.source_detection_index<diagnostics_.count)
                diagnostics_.boxes[candidate.source_detection_index].gate="outside_pickup_envelope";
            continue;
        }
        auto scored=score_candidate(candidate,last_target_center,intent);
        // Preserve the existing single-person scoring and confirmation rules.
        if(candidates.size()==1) scored.score=candidate.conf*kConfidenceScoreScale;
        if(candidate.source_detection_index<diagnostics_.count)
            diagnostics_.boxes[candidate.source_detection_index].rank_score=scored.score;
        if(evidence.active_match) {
            evidence.association_distance=context.predict_association ? point_distance(
                {(candidate.body_box.left+candidate.body_box.right)*.5f,
                 (candidate.body_box.top+candidate.body_box.bottom)*.5f},predicted_center) : point_distance(
                {candidate.target_x,candidate.target_y},
                {selection_.active()->candidate.target_x,selection_.active()->candidate.target_y});
        }
        policy.consider(scored,evidence);
    }
    if(!policy.has_active_match()) {
        if(const auto weak=select_weak_association(batch)) {
            auto scored=score_candidate(weak->candidate,last_target_center,intent);
            scored.score=weak->score;
            policy.use_weak_active(scored);
        }
    }
    const auto decision=policy.rank();
    diagnostics_.ranking_reason=target_decision_reason_name(decision.reason);
    if(decision.reason==TargetDecisionReason::AmbiguousAssociation) association_ambiguous_=true;
    const auto target=[this](const std::optional<ScoredCandidate>& scored)->std::optional<TargetState> {
        return scored ? std::optional<TargetState>(target_from_scored_candidate(*scored)) : std::nullopt;
    };
    const bool outward = decision.active && decision.active->candidate.has_source_detection &&
        (explicit_exit || TargetDecisionPolicy::outward_transfer(
            decision.active->candidate, screen_center_x_, screen_center_y_, intent));
    if (hits == 1 && pointed && (initial || outward) &&
        decision.reason != TargetDecisionReason::ManualTransfer &&
        decision.reason != TargetDecisionReason::AmbiguousAssociation) {
        auto next = target_from_scored_candidate(score_candidate(*pointed,last_target_center,intent));
        if (initial && next.intent_applied) {
            diagnostics_.ranking_reason = "directed_initial_pickup";
            next.directed_pickup_epoch = intent->directed_pickup_epoch;
            next.directed_sample_ns = batch.captured_at_ns;
            return {next, std::nullopt, false};
        }
        const bool confirmed = pointed_candidate_ && batch.captured_at_ns > pointed_capture_ns_ &&
            batch.captured_at_ns - pointed_capture_ns_ <= 40'000'000ull &&
            boxes_match(pointed_candidate_->candidate.body_box, next.candidate.body_box);
        pointed_capture_ns_ = batch.captured_at_ns;
        pointed_candidate_ = next;
        if (confirmed && next.intent_applied) {
            diagnostics_.ranking_reason = "directed_range_transfer";
            next.range_transfer = true;
            return {next,target(decision.active),false};
        }
    } else {
        pointed_candidate_.reset();
    }
    return {target(decision.chosen),target(decision.active),decision.single_eligible_candidate};
}

std::optional<VisionTargetSelector::TargetState>
VisionTargetSelector::resolve_active_target_transition(
    const TargetState& chosen_target,
    const std::optional<TargetState>& active_match_target,
    const pipeline_contract::UserAimIntent* intent) {
    const TargetDecisionPolicy policy(decision_context(intent));
    const auto decision=policy.transition(active_match_target ? active_match_target->candidate : Candidate{},
        active_match_target.has_value(),active_match_target && targets_match(chosen_target,*active_match_target),
        chosen_target.intent_applied);
    diagnostics_.transition_action=target_decision_action_name(decision.action);
    diagnostics_.transition_reason=target_decision_reason_name(decision.reason);
    if(decision.action==TargetDecisionAction::Release) return std::nullopt;
    if(decision.action!=TargetDecisionAction::Keep) return chosen_target;
    if(decision.reason==TargetDecisionReason::SameIdentity) {
        selection_.matched();
        return *active_match_target;
    }
    TargetState retained=*active_match_target;
    retained.intent_applied=false;
    retained.intent_decision=decision.reason==TargetDecisionReason::UnalignedChallenger
        ? "ignored_unaligned_challenger" : "current_target_correction_only";
    retained.intent_score=chosen_target.intent_score;
    return retained;
}

std::optional<VisionTargetSelector::TargetState> VisionTargetSelector::try_external_cue_hold(
    const DetectionBatch& batch) {
    if (!batch.has_external_cue
        || !cue_hold_is_active(batch.captured_at_ns)) {
        return std::nullopt;
    }

    const auto bounds = cue_hold_search_region(batch.captured_at_ns);
    if (!bounds.has_value()
        || !rect_contains_point(*bounds, batch.external_cue_x, batch.external_cue_y)) {
        return std::nullopt;
    }

    Candidate held = selection_.active()->candidate;
    const float cue_dx = batch.external_cue_x - last_cue_point_->first;
    const float cue_dy = batch.external_cue_y - last_cue_point_->second;
    held.target_x = batch.external_cue_x + last_target_offset_from_cue_->first;
    held.target_y = batch.external_cue_y + last_target_offset_from_cue_->second;
    if (!cue_reconstructed_target_is_reasonable(held.target_x, held.target_y)) {
        clear_cue_tracking();
        return std::nullopt;
    }
    held.body_box = shift_rect(selection_.active()->candidate.body_box, cue_dx, cue_dy);
    held.aim_region = shift_rect(selection_.active()->candidate.aim_region, cue_dx, cue_dy);
    held.fire_zone = shift_rect(selection_.active()->candidate.fire_zone, cue_dx, cue_dy);
    held.has_cue = true;
    held.cue_x = batch.external_cue_x;
    held.cue_y = batch.external_cue_y;
    held.cue_score = batch.external_cue_score;
    held.source = "cue_hold";
    held.has_source_detection = false;

    last_cue_point_ = std::make_pair(batch.external_cue_x, batch.external_cue_y);
    if (batch.captured_at_ns != 0) {
        last_cue_observation_ns_ = batch.captured_at_ns;
    }
    cue_hold_frames_ += 1;
    return target_from_candidate(held, selection_.active()->score);
}

std::optional<VisionTargetSelector::TargetState> VisionTargetSelector::try_cue_hold(
    const ColorFrameView& frame,
    std::uint64_t observation_ns) {
    diagnostics_.cue_reason="inactive_or_expired";
    if (!cue_hold_is_active(observation_ns)) {
        return std::nullopt;
    }

    const auto bounds = cue_hold_search_region(observation_ns);
    if (!bounds.has_value()) {
        return std::nullopt;
    }

    if (!has_cue_template_) { diagnostics_.cue_reason="no_template"; return std::nullopt; }
    diagnostics_.cue_reason="no_appearance_match";
    const MarkerCueObservation cue = match_cue_patch(
        *bounds, frame, last_cue_point_->first, last_cue_point_->second, cue_template_, &diagnostics_, marker_palette_.enemy);

    if (!cue.found) {
        return std::nullopt;
    }

    diagnostics_.cue_reason="matched";
    Candidate held = selection_.active()->candidate;
    const float cue_dx = cue.cue_x - last_cue_point_->first;
    const float cue_dy = cue.cue_y - last_cue_point_->second;
    held.target_x = cue.cue_x + last_target_offset_from_cue_->first;
    held.target_y = cue.cue_y + last_target_offset_from_cue_->second;
    if (!cue_reconstructed_target_is_reasonable(held.target_x, held.target_y)) {
        diagnostics_.cue_reason="reconstructed_residual";
        clear_cue_tracking();
        return std::nullopt;
    }
    held.body_box = shift_rect(selection_.active()->candidate.body_box, cue_dx, cue_dy);
    held.aim_region = shift_rect(selection_.active()->candidate.aim_region, cue_dx, cue_dy);
    held.fire_zone = shift_rect(selection_.active()->candidate.fire_zone, cue_dx, cue_dy);
    held.has_cue = true;
    held.cue_x = cue.cue_x;
    held.cue_y = cue.cue_y;
    held.cue_score = cue.score;
    held.source = "cue_hold";
    held.has_source_detection = false;

    last_cue_point_ = std::make_pair(cue.cue_x, cue.cue_y);
    if (observation_ns != 0) {
        last_cue_observation_ns_ = observation_ns;
    }
    cue_hold_frames_ += 1;
    return target_from_candidate(held, selection_.active()->score);
}

bool VisionTargetSelector::cue_reconstructed_target_is_reasonable(
    float target_x,
    float target_y) const {
    if (!selection_.has_identity() ||
        !std::isfinite(target_x) || !std::isfinite(target_y)) {
        return false;
    }
    const float residual = std::hypot(
        target_x - selection_.active()->candidate.target_x,
        target_y - selection_.active()->candidate.target_y);
    return std::isfinite(residual) &&
        residual <= kCueMaxReconstructedTargetResidualPx;
}

bool VisionTargetSelector::cue_hold_is_active(std::uint64_t observation_ns) const {
    if (!enemy_cue_enabled_ || !selection_.has_identity()
        || !last_cue_point_.has_value()
        || !last_target_offset_from_cue_.has_value()
        || cue_tracking_generation_ == 0
        || cue_tracking_generation_ != selection_.generation()) {
        return false;
    }
    if (last_direct_cue_observation_ns_ == 0 ||
        last_cue_observation_ns_ == 0 || observation_ns == 0) {
        return cue_hold_frames_ < kMaxCueHoldFallbackFrames;
    }
    if (observation_ns < last_direct_cue_observation_ns_ ||
        observation_ns < last_cue_observation_ns_) {
        return false;
    }
    return observation_ns - last_direct_cue_observation_ns_
            <= kCueHoldMaxDurationNs &&
        observation_ns - last_cue_observation_ns_
            <= kCueHoldEvidenceGapNs;
}

std::optional<VisionTargetSelector::FrameRegion> VisionTargetSelector::cue_hold_search_region(
    std::uint64_t observation_ns) const {
    if (!cue_hold_is_active(observation_ns)) {
        return std::nullopt;
    }

    const int frame_width = static_cast<int>(frame_width_);
    const int frame_height = static_cast<int>(frame_height_);
    const int search_radius = kCueHoldSearchRadius;
    const int cue_x = static_cast<int>(std::round(last_cue_point_->first));
    const int cue_y = static_cast<int>(std::round(last_cue_point_->second));
    IntRect bounds{
        std::max(0, cue_x - search_radius),
        std::max(0, cue_y - search_radius),
        std::min(frame_width, cue_x + search_radius + 1),
        std::min(frame_height, cue_y + search_radius + 1),
    };
    if ((bounds.right - bounds.left) < 4 || (bounds.bottom - bounds.top) < 4) {
        return std::nullopt;
    }
    return bounds;
}

void VisionTargetSelector::update_cue_tracking(
    const TargetState& target,
    std::uint64_t observation_ns) {
    if (!target.candidate.has_cue) {
        if (selection_.changed()) {
            clear_cue_tracking();
        } else if (active_generation_had_enemy_evidence_) {
            cue_hold_frames_ = std::min(
                cue_hold_frames_ + 1,
                kMaxCueHoldFallbackFrames);
        }
        return;
    }
    // Only an observed person+cue pair may establish or refresh geometry. A
    // cue-held target is an output continuation and must never teach the
    // offset that will be used to reconstruct the next point.
    if (!target.candidate.has_source_detection) {
        return;
    }

    const std::pair<float, float> cue_point = {
        target.candidate.cue_x,
        target.candidate.cue_y,
    };
    std::pair<float, float> new_offset = {
        target.candidate.target_x - target.candidate.cue_x,
        target.candidate.target_y - target.candidate.cue_y,
    };
    if (last_target_offset_from_cue_.has_value()) {
        new_offset.first =
            last_target_offset_from_cue_->first
            + ((new_offset.first - last_target_offset_from_cue_->first) * kCueOffsetSmoothingAlpha);
        new_offset.second =
            last_target_offset_from_cue_->second
            + ((new_offset.second - last_target_offset_from_cue_->second) * kCueOffsetSmoothingAlpha);
    }

    last_cue_point_ = cue_point;
    last_target_offset_from_cue_ = new_offset;
    cue_tracking_generation_ = selection_.generation();
    last_direct_cue_observation_ns_ = observation_ns;
    last_cue_observation_ns_ = observation_ns;
    cue_hold_frames_ = 0;
}

VisionResult VisionTargetSelector::finalize_selected_target(
    const TargetState& chosen_target,
    float boxes_seen,
    bool single_credible_candidate,
    std::uint64_t observation_ns) {
    // Direct observations are already current-frame measurements. Historical
    // jump rejection and point smoothing made the selector output a plausible
    // but stale coordinate, which then looked like controller latency.
    const auto committed = commit_target(
        chosen_target,
        single_credible_candidate);
    if (!committed.has_value()) {
        return empty_result(boxes_seen);
    }
    update_cue_tracking(*committed, observation_ns);
    VisionResult result = result_from_target(*committed, boxes_seen);
    result.auto_fire = update_auto_fire(&*committed);
    return result;
}

DetectionBatch VisionTargetSelector::apply_detection_policy(const DetectionBatch& batch) const {
    DetectionBatch effective = batch;
    if(!enemy_cue_enabled_) effective.has_external_cue=false;
    for (auto& detection : effective.detections) {
        if(!enemy_cue_enabled_) {
            detection.has_cue_point=false; detection.color_bonus=0;
            detection.cue_x=detection.cue_y=detection.cue_score=detection.cue_size=0;
        }
        detection.handover_candidate = false;
        if (!friendly_filter_enabled_) detection.is_friendly = false;
        // Detector coordinates are a trust boundary. Only the observed
        // capture intersection may define body size, aim region or pickup
        // range, including for downstream consumers of the detection list.
        if (!std::isfinite(detection.x1) || !std::isfinite(detection.y1) ||
            !std::isfinite(detection.x2) || !std::isfinite(detection.y2) ||
            !std::isfinite(detection.conf)) {
            detection.x1 = detection.x2 = detection.y1 = detection.y2 = 0.0f;
            detection.conf = 0.0f;
            continue;
        }
        detection.x1 = std::clamp(detection.x1, 0.0f, frame_width_);
        detection.x2 = std::clamp(detection.x2, 0.0f, frame_width_);
        detection.y1 = std::clamp(detection.y1, 0.0f, frame_height_);
        detection.y2 = std::clamp(detection.y2, 0.0f, frame_height_);
    }
    return effective;
}

void VisionTargetSelector::attach_selection_candidates(
    VisionResult& result, std::vector<Detection> detections) const {
    result.detections = std::move(detections);
    // This capture's eligible alternatives grant no target or fire ownership.
    // They only let current manual input leave a still-selected person without
    // local friction. Reuse valid candidates across the full capture, including
    // those outside AI pickup range; pickup admission remains unchanged.
    if (!result.has_target || !result.has_selected_detection) return;
    for (const auto& candidate : candidate_scratch_) {
        if (candidate.has_source_detection && candidate.source_detection_index < result.detections.size() &&
            !active_target_matches_candidate(candidate))
            result.detections[candidate.source_detection_index].handover_candidate = true;
    }
}

VisionResult VisionTargetSelector::select(const DetectionBatch& batch) {
    DetectionBatch effective = apply_detection_policy(batch);
    VisionResult result = select_impl(effective, nullptr, nullptr);
    result.preprocess_mode = batch.preprocess_mode;
    attach_selection_candidates(result, std::move(effective.detections));
    return result;
}

VisionResult VisionTargetSelector::select(
    const DetectionBatch& batch,
    const pipeline_contract::UserAimIntent& intent) {
    DetectionBatch effective = apply_detection_policy(batch);
    VisionResult result = select_impl(effective, nullptr, &intent);
    result.user_aim_intent = intent;
    if (intent.valid) {
        result.intent_id = intent.intent_id;
    }
    result.preprocess_mode = batch.preprocess_mode;
    attach_selection_candidates(result, std::move(effective.detections));
    return result;
}

VisionResult VisionTargetSelector::select_with_frame(
    const DetectionBatch& batch,
    const ColorFrameView& frame) {
    DetectionBatch annotated = annotate_colors(batch, frame);
    VisionResult result = select_impl(annotated, &frame, nullptr);
    if (result.selector_target_changed) {
        // A selector-confirmed generation change is the identity boundary for
        // the appearance anchor.  Do not correlate the replacement against the
        // previous person's patch; ordinary reconstruction and frame-local
        // source-id churn keep the existing template.
        reset_motion_anchor();
    }
    if (result.has_selected_detection &&
        result.selected_detection_index < annotated.detections.size()) {
        if (cue_identity_enabled_ && selection_.active()) {
            auto& d=annotated.detections[result.selected_detection_index];
            const auto& candidate=selection_.active()->candidate;
            d.has_cue_point=candidate.has_cue; d.cue_x=candidate.cue_x; d.cue_y=candidate.cue_y;
            d.cue_score=candidate.cue_score; d.color_bonus=candidate.color_bonus;
        }
        update_selected_cue_template(annotated.detections[result.selected_detection_index],frame);
        update_selected_motion_anchor(
            annotated.detections[result.selected_detection_index], frame);
        apply_motion_body_reference(result,annotated.detections[result.selected_detection_index]);
    } else if (has_motion_template_ || motion_body_reference_) {
        // A marker-only frame can move the selected point without observing
        // the body patch. A subsequent weak box must start a new patch pair.
        reset_motion_anchor();
    }
    result.preprocess_mode = batch.preprocess_mode;
    attach_selection_candidates(result, std::move(annotated.detections));
    return result;
}

VisionResult VisionTargetSelector::select_with_frame(
    const DetectionBatch& batch,
    const ColorFrameView& frame,
    const pipeline_contract::UserAimIntent& intent) {
    DetectionBatch annotated = annotate_colors(batch, frame);
    VisionResult result = select_impl(annotated, &frame, &intent);
    if (result.selector_target_changed) {
        // A replacement starts its own appearance reference.
        reset_motion_anchor();
    }
    if (result.has_selected_detection &&
        result.selected_detection_index < annotated.detections.size()) {
        if (cue_identity_enabled_ && selection_.active()) {
            auto& d=annotated.detections[result.selected_detection_index];
            const auto& candidate=selection_.active()->candidate;
            d.has_cue_point=candidate.has_cue; d.cue_x=candidate.cue_x; d.cue_y=candidate.cue_y;
            d.cue_score=candidate.cue_score; d.color_bonus=candidate.color_bonus;
        }
        update_selected_cue_template(annotated.detections[result.selected_detection_index],frame);
        update_selected_motion_anchor(
            annotated.detections[result.selected_detection_index], frame);
        apply_motion_body_reference(result,annotated.detections[result.selected_detection_index]);
    } else if (has_motion_template_ || motion_body_reference_) {
        reset_motion_anchor();
    }
    result.user_aim_intent = intent;
    if (intent.valid) {
        result.intent_id = intent.intent_id;
    }
    result.preprocess_mode = batch.preprocess_mode;
    attach_selection_candidates(result, std::move(annotated.detections));
    return result;
}

void VisionTargetSelector::remember_person(const Detection& detection,std::uint64_t ns,bool confirmed) {
    RecentPerson next{detection,ns,selection_.generation(),confirmed};
    if(recent_person_ && recent_person_->generation==next.generation && ns>recent_person_->captured_at_ns &&
        ns-recent_person_->captured_at_ns<=40'000'000ull &&
        boxes_match(to_rect(detection),to_rect(recent_person_->detection))) {
        const auto& old=recent_person_->detection;
        const float dt=float(ns-recent_person_->captured_at_ns)*1e-9f;
        next.velocity_x=(detection.x1+detection.x2-old.x1-old.x2)*.5f/dt;
        next.velocity_y=(detection.y1+detection.y2-old.y1-old.y2)*.5f/dt;
    }
    recent_person_=next;
}

VisionResult VisionTargetSelector::select_impl(
    const DetectionBatch& batch, const ColorFrameView* frame,
    const pipeline_contract::UserAimIntent* intent) {
    diagnostics_ = {};
    selection_frame_ns_=batch.captured_at_ns;
    association_ambiguous_=false;
    diagnostics_.generation_before = selection_.generation();
    // An outside-only acquisition belongs to one physical press. Evaluate
    // the next press from fresh evidence, even if the same person stays visible.
    if (range_generation_ && directed_pickup_epoch_ &&
        (!intent || intent->directed_pickup_epoch != directed_pickup_epoch_)) {
        clear_tracking_state();
    }
    if (selection_.has_identity()) {
        diagnostics_.previous_target_x=selection_.active()->candidate.target_x;
        diagnostics_.previous_target_y=selection_.active()->candidate.target_y;
    }
    diagnostics_.total = static_cast<std::uint32_t>(batch.detections.size());
    diagnostics_.count = static_cast<std::uint32_t>(std::min(batch.detections.size(), diagnostics_.boxes.size()));
    diagnostics_.cue_threshold = kCueMinimumAppearanceScore;
    if (batch.captured_at_ns >= last_direct_cue_observation_ns_ && last_direct_cue_observation_ns_)
        diagnostics_.cue_direct_age_ms = float(batch.captured_at_ns-last_direct_cue_observation_ns_)/1e6f;
    if (batch.captured_at_ns >= last_cue_observation_ns_ && last_cue_observation_ns_)
        diagnostics_.cue_age_ms = float(batch.captured_at_ns-last_cue_observation_ns_)/1e6f;
    for (std::size_t i=0; i<diagnostics_.count; ++i) {
        const auto& d=batch.detections[i]; auto& v=diagnostics_.boxes[i];
        v.x1=d.x1; v.y1=d.y1; v.x2=d.x2; v.y2=d.y2; v.confidence=d.conf;
        v.class_id=d.class_id; v.color_checked=d.color_classified; v.friendly=d.is_friendly;
        v.has_cue=d.has_cue_point; v.cue_x=d.cue_x; v.cue_y=d.cue_y; v.cue_score=d.cue_score;
    }
    const bool fresh_cue_capture=batch.captured_at_ns && batch.captured_at_ns>last_cue_frame_ns_;
    auto result=cue_identity_enabled_ ? select_cue_identity(batch,frame,intent) : select_impl_core(batch,frame,intent);
    if(cue_identity_enabled_ && frame && fresh_cue_capture) {
        if(result.has_selected_detection && std::strcmp(result.target_source,"observed")==0) {
            remember_person(batch.detections[result.selected_detection_index],batch.captured_at_ns,true);
        } else if(!result.has_target && !selection_.has_identity()) {
            // A unique plausible detection may await independent cue evidence
            // without passing person-only confidence or receiving authority.
            const Detection* proposal=nullptr;bool ambiguous=false;
            for(const auto& d:batch.detections) {
                if(d.class_id!=0 || d.is_friendly || d.conf<kPickupConfidenceThreshold ||
                    !passes_geometry_gate(d.x2-d.x1,d.y2-d.y1,false))continue;
                Candidate c;c.body_box=to_rect(d);const auto p=target_point(c.body_box);
                c.target_x=p.first;c.target_y=p.second;
                if(!candidate_within_pickup_envelope(c))continue;
                if(proposal){ambiguous=true;break;}proposal=&d;
            }
            if(ambiguous)recent_person_.reset();
            else if(proposal)remember_person(*proposal,batch.captured_at_ns,false);
        }
    }
    if (cue_identity_enabled_ && result.has_target && result.has_selected_detection) {
        last_identity_evidence_ns_=batch.captured_at_ns;
        if(cue_body_reference_ && cue_body_reference_->generation==selection_.generation())
            cue_body_reference_->last_person_ns=batch.captured_at_ns;
    }
    if (cue_identity_enabled_ && result.has_selected_detection && selection_.active() &&
        std::strcmp(selection_.active()->candidate.source,"observed")==0 &&
        batch.captured_at_ns>association_ns_) {
        const auto& box=selection_.active()->candidate.body_box;
        const std::pair<float,float> center{(box.left+box.right)*.5f,(box.top+box.bottom)*.5f};
        association_velocity_valid_=association_ns_ &&
            association_generation_==selection_.generation() &&
            batch.captured_at_ns-association_ns_<=40'000'000ull;
        if (association_velocity_valid_) {
            const float seconds=float(batch.captured_at_ns-association_ns_)*1e-9f;
            association_velocity_={(center.first-association_center_.first)/seconds,
                                   (center.second-association_center_.second)/seconds};
        }
        association_center_=center;
        association_ns_=batch.captured_at_ns;
        association_generation_=selection_.generation();
    } else if (result.has_target) {
        // Cue translation and weak fragments do not train person motion.
        association_ns_=0;
        association_velocity_valid_=false;
    }
    if (!intent || !intent->aiming || !result.has_selected_detection ||
        !source_equals(result.target_source, "observed") || !selection_.active() ||
        candidate_within_pickup_envelope(selection_.active()->candidate)) range_generation_ = 0;
    if (!result.has_selected_detection) pointed_candidate_.reset();
    const bool range_selected = range_generation_ != 0 && range_generation_ == result.selector_target_generation;
    result.selector_range_transfer = range_selected && !directed_pickup_epoch_;
    result.directed_pickup_epoch = range_selected ? directed_pickup_epoch_ : 0;
    diagnostics_.generation_after=selection_.generation();
    if(result.has_target && result.has_selected_detection) {
        const auto weights=weigh_person_cue({true,source_equals(result.target_source,"observed"),
            true,result.target_confidence,false,false,0});
        diagnostics_.person_localization_weight=weights.person;
    }
    if (result.has_target && cue_identity_enabled_ && cue_identity_.fresh() &&
        cue_body_reference_ && cue_body_reference_->generation==selection_.generation()) {
        const auto weights=weigh_person_cue({result.has_selected_detection,
            source_equals(result.target_source,"observed"),true,result.target_confidence,
            true,true,cue_identity_.active()->score});
        diagnostics_.cue_localization_weight=weights.cue;
        // Keep the paired correspondence for future occlusion, but do not let
        // its pixels override the winning current person's motion evidence.
        if(weights.owner==LocalizationOwner::Cue) result.motion_cue_id=cue_identity_.id();
        result.motion_cue_x=cue_identity_.active()->x;
        result.motion_cue_y=cue_identity_.active()->y;
    }
    if (result.has_selected_detection) {
        diagnostics_.selected_index=static_cast<std::int32_t>(result.selected_detection_index);
        diagnostics_.outcome="selected_detection";
    } else if (result.has_target) diagnostics_.outcome="cue_continuation";
    result.selection_diagnostics=diagnostics_;
    return result;
}

std::pair<float,float> VisionTargetSelector::cue_reference_translation(const CueBodyReference& reference) const {
    // A cue-held anatomical point may differ from the latest fragment's box
    // point. Only compare corresponding domains when predicting cue location.
    if (selection_.active() && source_equals(selection_.active()->candidate.source,"cue_hold")) {
        const auto& active=selection_.active()->candidate;
        return {active.cue_x-reference.cue.x,active.cue_y-reference.cue.y};
    }
    if (last_target_center_) return {last_target_center_->first-reference.target.candidate.target_x,
        last_target_center_->second-reference.target.candidate.target_y};
    return {};
}

VisionResult VisionTargetSelector::select_impl_core(
    const DetectionBatch& batch,
    const ColorFrameView* frame,
    const pipeline_contract::UserAimIntent* intent) {
    selection_.begin_frame();
    const float boxes_seen = static_cast<float>(batch.detections.size());
    const auto last_target_center = last_target_center_;
    build_candidates(batch, last_target_center);
    const auto& candidates = candidate_scratch_;
    diagnostics_.admitted=static_cast<std::uint32_t>(candidates.size());
    const auto selected = candidates.empty() ? CandidateSelection{} :
        select_candidate_targets(candidates, last_target_center, intent, batch);
    const auto transition = selected.first ? resolve_active_target_transition(
        *selected.first, selected.second, intent) : std::nullopt;
    // No candidate and an unpermitted replacement both lack a current usable
    // observation. One miss lifecycle owns retention, recovery and expiry.
    if (!transition) {
        diagnostics_.outcome=selected.first ? "identity_transition_rejected" :
            candidates.empty() ? "no_admitted_candidate" : "pickup_or_score_gate";
        clear_pending();
        const auto weak_association = select_weak_association(batch);
        if (weak_association.has_value()) {
            selection_.observe(*weak_association, false);
            selection_.matched();
            active_generation_had_enemy_evidence_ =
                active_generation_had_enemy_evidence_
                || candidate_has_enemy_evidence(selection_.active()->candidate);
            last_target_center_ = {
                selection_.active()->candidate.target_x,
                selection_.active()->candidate.target_y,
            };
            update_cue_tracking(*selection_.active(), batch.captured_at_ns);
            VisionResult result = result_from_target(*selection_.active(), boxes_seen);
            clear_auto_fire_state();
            result.auto_fire = false;
            return result;
        }
        const auto external_cue_hold = try_external_cue_hold(batch);
        if (external_cue_hold.has_value()) {
            selection_.observe(*external_cue_hold, true);
            selection_.matched();
            last_target_center_ = {
                selection_.active()->candidate.target_x,
                selection_.active()->candidate.target_y,
            };
            VisionResult result = result_from_target(*selection_.active(), boxes_seen);
            clear_auto_fire_state();
            result.auto_fire = false;
            return result;
        }
        if (frame != nullptr) {
            const auto cue_region = cue_hold_search_region(batch.captured_at_ns);
            if (cue_region.has_value() && !frame_covers(*cue_region, *frame)) {
                diagnostics_.cue_reason="roi_incomplete";
                // The requested cue ROI was not present, so this frame cannot
                // update the target. Preserve identity internally but expose
                // no old-coordinate actuation authority.
                selection_.mark_missing();
                VisionResult result = empty_result(boxes_seen);
                clear_auto_fire_state();
                result.auto_fire = false;
                return result;
            }
            const auto cue_hold = try_cue_hold(*frame, batch.captured_at_ns);
            if (cue_hold.has_value()) {
                selection_.observe(*cue_hold, true);
                selection_.matched();
                last_target_center_ = {
                    selection_.active()->candidate.target_x,
                    selection_.active()->candidate.target_y,
                };
                VisionResult result = result_from_target(*selection_.active(), boxes_seen);
                clear_auto_fire_state();
                result.auto_fire = false;
                return result;
            }
        }
        const bool recent_person=last_identity_evidence_ns_ && batch.captured_at_ns>=last_identity_evidence_ns_ &&
            batch.captured_at_ns-last_identity_evidence_ns_<=kCueHoldEvidenceGapNs;
        if (selection_.has_identity() && (cue_identity_enabled_ ? recent_person : active_generation_had_enemy_evidence_)) {
            selection_.matched();
            if (last_direct_cue_observation_ns_ == 0 || batch.captured_at_ns == 0) {
                cue_hold_frames_ = std::min(
                    cue_hold_frames_ + 1,
                    kMaxCueHoldFallbackFrames);
            }
            selection_.mark_missing();
            VisionResult result = empty_result(boxes_seen);
            clear_auto_fire_state();
            result.auto_fire = false;
            return result;
        }
        if (!selection_.retain_miss(kActiveIdentityMissFramesBeforeInvalidation)) {
            // Expire control identity on its original schedule. Only recent
            // cue/body calibration survives for a unique current cue to acquire
            // again; it cannot lend tracking confidence to a new person box.
            auto recent_geometry=std::move(cue_body_reference_);
            auto recent_person=std::move(recent_person_);
            if(recent_person && (batch.captured_at_ns<recent_person->captured_at_ns ||
                batch.captured_at_ns-recent_person->captured_at_ns>kCueHoldMaxDurationNs))recent_person.reset();
            if(recent_geometry && (!recent_geometry->last_person_ns ||
                batch.captured_at_ns<recent_geometry->last_person_ns ||
                batch.captured_at_ns-recent_geometry->last_person_ns>kCueHoldMaxDurationNs))recent_geometry.reset();
            if(recent_geometry) {
                const auto shift=cue_reference_translation(*recent_geometry);
                const float dx=shift.first,dy=shift.second;
                auto& c=recent_geometry->target.candidate;
                c.target_x+=dx;c.target_y+=dy;
                for(auto* box:{&c.body_box,&c.aim_region,&c.fire_zone}){box->left+=dx;box->right+=dx;box->top+=dy;box->bottom+=dy;}
                recent_geometry->cue.x+=dx;recent_geometry->cue.y+=dy;
            }
            clear_tracking_state();
            cue_body_reference_=std::move(recent_geometry);
            recent_person_=std::move(recent_person);
        }
        selection_.mark_missing();
        VisionResult result = empty_result(boxes_seen);
        clear_auto_fire_state();
        result.auto_fire = false;
        return result;
    }

    const bool single_credible_candidate = selected.single_eligible_candidate;
    diagnostics_.outcome="pickup_confirmation_or_envelope";
    return finalize_selected_target(
        *transition,
        boxes_seen,
        single_credible_candidate,
        batch.captured_at_ns);
}

} // namespace vision_native
