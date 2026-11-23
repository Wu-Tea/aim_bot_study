#include "vision_native/target_selector.h"

#include "pipeline_contract/target_snapshot.h"
#include "pipeline_contract/target_acquisition.h"
#include "test_support/native_test_registry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <stdexcept>
#include <vector>

namespace {

std::string g_cue_geometry_regression_report_path;

void require_true(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void require_near(float actual, float expected, float tolerance, const char* message) {
    if (std::fabs(actual - expected) > tolerance) {
        throw std::runtime_error(message);
    }
}

void require_text(const char* actual, const char* expected, const char* message) {
    if (actual == nullptr || std::strcmp(actual, expected) != 0) {
        throw std::runtime_error(message);
    }
}

vision_native::Detection detection_for_target(
    float target_x,
    float target_y,
    float conf) {
    constexpr float width = 60.0f;
    constexpr float height = 140.0f;
    vision_native::Detection detection;
    detection.x1 = target_x - (width * 0.5f);
    detection.x2 = target_x + (width * 0.5f);
    detection.y1 = target_y - (height * 0.40f);
    detection.y2 = detection.y1 + height;
    detection.conf = conf;
    return detection;
}

vision_native::Detection marked_detection_for_target(
    float target_x,
    float target_y,
    float cue_x,
    float cue_y,
    float conf) {
    auto detection = detection_for_target(target_x, target_y, conf);
    detection.has_cue_point = true;
    detection.cue_x = cue_x;
    detection.cue_y = cue_y;
    detection.cue_score = 0.95f;
    detection.color_bonus = 0.30f;
    return detection;
}

vision_native::Detection sized_detection_for_target(
    float target_x,
    float target_y,
    float width,
    float height,
    float conf) {
    vision_native::Detection detection;
    detection.x1 = target_x - (width * 0.5f);
    detection.x2 = target_x + (width * 0.5f);
    detection.y1 = target_y - (height * 0.40f);
    detection.y2 = detection.y1 + height;
    detection.conf = conf;
    return detection;
}

vision_native::DetectionBatch two_target_batch() {
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(detection_for_target(260.0f, 256.0f, 0.92f));
    batch.detections.push_back(detection_for_target(380.0f, 256.0f, 0.92f));
    return batch;
}

pipeline_contract::UserAimIntent rightward_intent(std::uint64_t intent_id) {
    pipeline_contract::UserAimIntent intent;
    intent.valid = true;
    intent.intent_id = intent_id;
    intent.strength = 1.0f;
    intent.has_direction = true;
    intent.direction.x = 1.0f;
    intent.direction.y = 0.0f;
    intent.aiming = true;
    return intent;
}

pipeline_contract::UserAimIntent rightward_handover_intent(
    std::uint64_t intent_id) {
    auto intent = rightward_intent(intent_id);
    intent.purpose =
        pipeline_contract::UserAimIntentPurpose::HandoverTarget;
    return intent;
}

pipeline_contract::UserAimIntent lower_left_intent(std::uint64_t intent_id) {
    pipeline_contract::UserAimIntent intent;
    intent.valid = true;
    intent.intent_id = intent_id;
    intent.strength = 1.0f;
    intent.has_direction = true;
    intent.direction.x = -0.75f;
    intent.direction.y = 0.65f;
    intent.aiming = true;
    return intent;
}

vision_native::DetectionBatch single_target_batch(float target_x, float target_y, float conf) {
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(detection_for_target(target_x, target_y, conf));
    return batch;
}

vision_native::Detection wide_low_detection_for_target(
    float target_x,
    float target_y,
    float conf) {
    constexpr float width = 120.0f;
    constexpr float height = 60.0f;
    vision_native::Detection detection;
    detection.x1 = target_x - (width * 0.5f);
    detection.x2 = target_x + (width * 0.5f);
    detection.y1 = target_y - (height * 0.50f);
    detection.y2 = detection.y1 + height;
    detection.conf = conf;
    return detection;
}

int region_area(const vision_native::VisionTargetSelector::FrameRegion& region) {
    return std::max(0, region.right - region.left) *
        std::max(0, region.bottom - region.top);
}

struct ColorFrameFixture {
    std::vector<std::uint8_t> pixels;
    vision_native::VisionTargetSelector::ColorFrameView view;
};

ColorFrameFixture color_frame_for_region(
    const vision_native::VisionTargetSelector::FrameRegion& region,
    bool enemy_colored) {
    ColorFrameFixture frame;
    frame.view.width = std::max(0, region.right - region.left);
    frame.view.height = std::max(0, region.bottom - region.top);
    frame.view.row_pitch = frame.view.width * 3;
    frame.view.origin_x = region.left;
    frame.view.origin_y = region.top;
    frame.view.frame_width = 640;
    frame.view.frame_height = 512;
    frame.view.format = vision_native::PixelFormat::RGB8;
    frame.pixels.assign(
        static_cast<std::size_t>(std::max(0, frame.view.row_pitch * frame.view.height)),
        0);
    for (int y = 0; y < frame.view.height; ++y) {
        for (int x = 0; x < frame.view.width; ++x) {
            const std::size_t offset =
                static_cast<std::size_t>(y * frame.view.row_pitch + x * 3);
            if (enemy_colored && ((x + (y * 2)) % 5 == 0)) {
                frame.pixels[offset + 0] = 255;
                frame.pixels[offset + 1] = 0;
                frame.pixels[offset + 2] = 255;
            } else {
                frame.pixels[offset + 0] = 12;
                frame.pixels[offset + 1] = 12;
                frame.pixels[offset + 2] = 12;
            }
        }
    }
    frame.view.data = frame.pixels.data();
    return frame;
}

ColorFrameFixture full_bgra_frame() {
    ColorFrameFixture frame;
    frame.view.width = 640;
    frame.view.height = 512;
    frame.view.row_pitch = frame.view.width * 4;
    frame.view.frame_width = frame.view.width;
    frame.view.frame_height = frame.view.height;
    frame.view.format = vision_native::PixelFormat::BGRA8;
    frame.pixels.assign(
        static_cast<std::size_t>(frame.view.row_pitch * frame.view.height),
        12);
    for (std::size_t offset = 3; offset < frame.pixels.size(); offset += 4) {
        frame.pixels[offset] = 255;
    }
    frame.view.data = frame.pixels.data();
    return frame;
}

void draw_motion_pattern(
    ColorFrameFixture& frame,
    int center_x,
    int center_y) {
    for (int y = center_y - 20; y <= center_y + 20; ++y) {
        for (int x = center_x - 20; x <= center_x + 20; ++x) {
            if (x < 0 || y < 0 ||
                x >= frame.view.width || y >= frame.view.height) {
                continue;
            }
            const std::size_t offset = static_cast<std::size_t>(
                y * frame.view.row_pitch + x * 4);
            const int local_x = x - center_x;
            const int local_y = y - center_y;
            const std::uint8_t value = static_cast<std::uint8_t>(
                35 + ((local_x * 17 + local_y * 29 +
                       (local_x * local_y)) & 0x9f));
            frame.pixels[offset + 0] = value;
            frame.pixels[offset + 1] =
                static_cast<std::uint8_t>(value / 2);
            frame.pixels[offset + 2] =
                static_cast<std::uint8_t>(220 - value / 3);
        }
    }
}

void paint_sparse_bgra(
    ColorFrameFixture& frame,
    const vision_native::VisionTargetSelector::FrameRegion& region,
    std::uint8_t red,
    std::uint8_t green,
    std::uint8_t blue) {
    for (int y = region.top; y < region.bottom; ++y) {
        for (int x = region.left; x < region.right; ++x) {
            if ((x + y * 2) % 5 != 0) continue;
            const auto offset = static_cast<std::size_t>(
                y * frame.view.row_pitch + x * 4);
            frame.pixels[offset + 0] = blue;
            frame.pixels[offset + 1] = green;
            frame.pixels[offset + 2] = red;
            frame.pixels[offset + 3] = 255;
        }
    }
}

// A friendly fixture represents a UI marker, not a uniform ratio of speckles.
void paint_marker_bgra(ColorFrameFixture& frame,
    const vision_native::Detection& person,
    std::uint8_t red,std::uint8_t green,std::uint8_t blue) {
    const int cx=int((person.x1+person.x2)*.5f);
    const float h=person.y2-person.y1;
    const int cy=int(person.y1-2-std::clamp(h*.1f,6.f,18.f));
    for(int y=-5;y<=5;++y)for(int x=-5;x<=5;++x)if(x*x+y*y>=9 && x*x+y*y<=25) {
        const auto offset=std::size_t((cy+y)*frame.view.row_pitch+(cx+x)*4);
        frame.pixels[offset]=blue;frame.pixels[offset+1]=green;frame.pixels[offset+2]=red;
    }
}

void paint_solid_magenta_bgra(
    ColorFrameFixture& frame,
    int center_x,
    int center_y,
    int radius) {
    for (int y = center_y - radius; y <= center_y + radius; ++y) {
        for (int x = center_x - radius; x <= center_x + radius; ++x) {
            if (x < 0 || y < 0 ||
                x >= frame.view.frame_width || y >= frame.view.frame_height) {
                continue;
            }
            const auto offset = static_cast<std::size_t>(
                (y - frame.view.origin_y) * frame.view.row_pitch +
                (x - frame.view.origin_x) * 4);
            frame.pixels[offset + 0] = 255;
            frame.pixels[offset + 1] = 0;
            frame.pixels[offset + 2] = 255;
            frame.pixels[offset + 3] = 255;
        }
    }
}

vision_native::VisionTargetSelector::FrameRegion color_region_for(
    const vision_native::Detection& detection) {
    vision_native::VisionTargetSelector probe(640, 512);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(detection);
    const auto region = probe.required_color_region(batch);
    require_true(region.has_value(), "fixture detection must request a color ROI");
    return *region;
}

void test_intent_direction_ranks_plausible_multi_target_candidates() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto batch = two_target_batch();
    const auto intent = rightward_intent(7);

    selector.select(batch, intent);
    const vision_native::VisionResult result = selector.select(batch, intent);

    require_true(result.has_target, "intent-ranked second pickup should acquire a target");
    require_true(
        result.has_selected_detection && result.selected_detection_index == 1,
        "selector result must name the exact detection that owns the target");
    require_near(
        result.target_x,
        380.0f,
        0.001f,
        "rightward intent should select the right candidate when base scores tie");
    require_true(result.intent_applied, "intent-ranked result should report intent_applied");
    require_true(result.intent_id == 7, "intent-ranked result should carry intent_id");
    require_text(
        result.intent_decision,
        "applied_direction",
        "intent-ranked result should report direction application reason");
    require_true(result.fire_authority, "intent must not strip observed fire authority");
}

void test_gamepad_outward_transfer_uses_current_geometry() {
    vision_native::VisionTargetSelector selector(640, 512);
    auto batch = two_target_batch();
    auto left = rightward_intent(1);
    left.direction.x = -1;
    selector.select(batch, left);
    const auto first = selector.select(batch, left);
    require_true(first.has_target && first.target_x < 320,
        "transfer fixture must own A on the left");
    auto right = rightward_intent(2);
    right.independent_axes = true;
    right.purpose = pipeline_contract::UserAimIntentPurpose::CorrectCurrentTarget;
    const auto next = selector.select(batch, right);
    require_true(next.has_target && next.target_x > 320 &&
        next.selector_target_generation != first.selector_target_generation,
        "outward gamepad motion with an eligible B must transfer before timed exit");
}

void test_user_intent_prefers_lower_left_close_target_over_far_upper_right() {
    vision_native::VisionTargetSelector selector(640, 512);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(detection_for_target(250.0f, 310.0f, 0.58f));
    batch.detections.push_back(detection_for_target(390.0f, 210.0f, 0.86f));
    const auto intent = lower_left_intent(23);

    selector.select(batch, intent);
    const vision_native::VisionResult result = selector.select(batch, intent);

    require_true(result.has_target, "lower-left intent scenario should select a target");
    require_true(result.target_x < 320.0f, "lower-left intent should not select upper-right target");
    require_true(result.target_y > 256.0f, "lower-left intent should keep selection below center");
    require_true(result.intent_applied, "lower-left intent should be applied");
    require_true(result.intent_id == 23, "lower-left intent result should carry intent id");
}

void test_crosshair_near_target_beats_physically_near_large_target() {
    vision_native::VisionTargetSelector selector(640, 512);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(sized_detection_for_target(
        320.0f, 256.0f, 24.0f, 60.0f, 0.92f));
    batch.detections.push_back(sized_detection_for_target(
        350.0f, 256.0f, 80.0f, 200.0f, 0.92f));

    selector.select(batch);
    const vision_native::VisionResult result = selector.select(batch);

    require_true(result.has_target, "size-weight scenario should acquire a target");
    require_true(
        result.has_selected_detection && result.selected_detection_index == 0,
        "crosshair distance must outrank apparent physical target size");
}

void test_missing_old_target_releases_before_directional_reacquisition() {
    vision_native::VisionTargetSelector selector(640, 512);
    vision_native::DetectionBatch visible;
    visible.frame_width = 640;
    visible.frame_height = 512;
    visible.detections.push_back(sized_detection_for_target(
        270.0f, 256.0f, 24.0f, 60.0f, 0.92f));
    visible.detections.push_back(sized_detection_for_target(
        350.0f, 256.0f, 80.0f, 200.0f, 0.92f));

    selector.select(visible);
    const vision_native::VisionResult locked = selector.select(visible);
    require_true(
        locked.has_selected_detection && locked.selected_detection_index == 1,
        "occlusion setup must lock the near large target");

    vision_native::DetectionBatch occluded;
    occluded.frame_width = 640;
    occluded.frame_height = 512;
    occluded.detections.push_back(sized_detection_for_target(
        270.0f, 256.0f, 24.0f, 60.0f, 0.92f));
    const vision_native::VisionResult released = selector.select(occluded);
    require_true(
        !released.has_target && !released.aim_authority,
        "a different sole candidate must not silently inherit the missing target identity");

    auto reacquire = rightward_handover_intent(12);
    reacquire.direction.x = -1.0f;
    const vision_native::VisionResult acquired = selector.select(occluded, reacquire);
    require_true(
        acquired.has_selected_detection && acquired.selected_detection_index == 0,
        "directional reacquisition must be able to select the credible replacement");
    require_near(
        acquired.target_x,
        270.0f,
        0.001f,
        "reacquisition must publish the current coordinate, not an old hold");
}

void test_unmarked_identity_survives_one_detection_dropout_without_old_actuation() {
    vision_native::VisionTargetSelector selector(640, 512);
    auto observed = single_target_batch(300.0f, 256.0f, 0.92f);
    observed.frame_id = 201;

    (void)selector.select(observed);
    observed.frame_id = 202;
    const auto locked = selector.select(observed);
    require_true(locked.has_target,
                 "setup must acquire the unmarked person identity");
    const std::uint64_t locked_generation =
        locked.selector_target_generation;

    vision_native::DetectionBatch dropout;
    dropout.frame_width = 640;
    dropout.frame_height = 512;
    dropout.frame_id = 203;
    const auto missing = selector.select(dropout);
    require_true(!missing.has_target && !missing.aim_authority,
                 "identity memory must never replay old coordinates");

    observed.frame_id = 204;
    const auto recovered = selector.select(observed);
    require_true(recovered.has_target,
                 "one detector dropout must not force a second pickup");
    require_true(
        recovered.selector_target_generation == locked_generation &&
            !recovered.selector_target_changed,
        "one detector dropout must preserve the selector-owned identity");
}

void test_selector_publishes_explicit_upper_body_aim_region() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto batch = single_target_batch(320.0f, 256.0f, 0.92f);

    selector.select(batch);
    const auto selected = selector.select(batch);

    require_true(selected.has_target && selected.has_aim_region,
                 "selected person must publish an explicit R");
    require_true(selected.target_x >= selected.aim_region_x1 &&
                     selected.target_x <= selected.aim_region_x2 &&
                     selected.target_y >= selected.aim_region_y1 &&
                     selected.target_y <= selected.aim_region_y2,
                 "Vision default D must be inside R");
    require_true(
        (selected.aim_region_y2 - selected.aim_region_y1) <
            (selected.body_y2 - selected.body_y1) * 0.5f,
        "R must not relabel most of the detector body box as upper body");
}

void test_current_target_correction_cannot_vote_for_challenger() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto active_batch = single_target_batch(296.0f, 256.0f, 0.92f);

    selector.select(active_batch);
    const vision_native::VisionResult locked = selector.select(active_batch);
    require_true(locked.has_target, "setup should acquire active target");
    require_near(locked.target_x, 296.0f, 0.001f, "setup should lock left target");

    vision_native::DetectionBatch crossing;
    crossing.frame_width = 640;
    crossing.frame_height = 512;
    crossing.detections.push_back(detection_for_target(296.0f, 256.0f, 0.40f));
    crossing.detections.push_back(detection_for_target(344.0f, 256.0f, 0.92f));

    auto weak_intent = rightward_intent(13);
    weak_intent.strength = 0.35f;
    weak_intent.purpose =
        pipeline_contract::UserAimIntentPurpose::CorrectCurrentTarget;
    const vision_native::VisionResult result = selector.select(crossing, weak_intent);

    require_true(result.has_target, "active-lock frame should retain a target");
    require_near(
        result.target_x,
        296.0f,
        0.001f,
        "current-target D correction must not switch identity");
    require_true(result.intent_id == 13, "active-lock ignored intent should carry intent id");
    require_true(!result.intent_applied, "active-lock ignored intent should not report applied");
    require_true(
        std::strcmp(result.intent_decision, "applied_direction") != 0,
        "D correction must not receive selector handover authority");
}

void test_decisive_intent_switches_on_first_fresh_frame() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto active_batch = single_target_batch(260.0f, 256.0f, 0.92f);

    selector.select(active_batch);
    const vision_native::VisionResult locked = selector.select(active_batch);
    require_true(locked.has_target, "setup should acquire active target");
    require_near(locked.target_x, 260.0f, 0.001f, "setup should lock far-left target");

    vision_native::DetectionBatch crossing;
    crossing.frame_width = 640;
    crossing.frame_height = 512;
    crossing.detections.push_back(detection_for_target(260.0f, 256.0f, 0.40f));
    crossing.detections.push_back(detection_for_target(336.0f, 256.0f, 0.92f));

    const auto intent = rightward_handover_intent(17);
    const vision_native::VisionResult first = selector.select(crossing, intent);

    require_true(first.has_target, "decisive handover frame should retain a target");
    require_near(
        first.target_x,
        336.0f,
        0.001f,
        "decisive handover must switch on the first fresh frame");
    require_true(first.intent_id == 17, "decisive switch should carry intent id");
    require_true(first.intent_applied, "decisive switch should report applied intent");
    require_text(
        first.intent_decision,
        "applied_direction",
        "decisive switch should preserve the applied intent reason");

    const vision_native::VisionResult second = selector.select(crossing, intent);

    require_true(second.has_target, "confirmed switch should retain a target");
    require_near(
        second.target_x,
        336.0f,
        0.001f,
        "following frame should remain on the handed-over challenger");
    require_true(second.intent_applied, "continued intent should remain applied");
    require_text(
        second.intent_decision,
        "applied_direction",
        "confirmed switch should preserve applied intent reason");
}

void test_unaligned_intent_does_not_confirm_right_side_challenger() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto active_batch = single_target_batch(260.0f, 256.0f, 0.92f);

    selector.select(active_batch);
    const vision_native::VisionResult locked = selector.select(active_batch);
    require_true(locked.has_target, "setup should acquire active target");
    require_near(
        locked.target_x,
        260.0f,
        0.001f,
        "setup should lock the left target before the unaligned control");

    vision_native::DetectionBatch crossing;
    crossing.frame_width = 640;
    crossing.frame_height = 512;
    crossing.detections.push_back(detection_for_target(260.0f, 256.0f, 0.92f));
    crossing.detections.push_back(detection_for_target(336.0f, 256.0f, 0.92f));

    // This direction supports the retained left target and is deliberately
    // unaligned with the right-side challenger. It is the counterfactual to
    // test_decisive_intent_switches_on_first_fresh_frame.
    auto intent = lower_left_intent(18);
    intent.purpose =
        pipeline_contract::UserAimIntentPurpose::HandoverTarget;
    const vision_native::VisionResult first = selector.select(crossing, intent);
    const vision_native::VisionResult second = selector.select(crossing, intent);

    require_true(first.has_target && second.has_target,
                 "unaligned control must retain a target on both frames");
    require_near(
        first.target_x,
        260.0f,
        0.001f,
        "unaligned intent must retain the current target on frame one");
    require_near(
        second.target_x,
        260.0f,
        0.001f,
        "unaligned intent must not confirm the right challenger");
    require_true(second.intent_id == 18,
                 "unaligned control must retain the current intent id for diagnosis");
    require_text(
        second.intent_decision,
        "ignored_unaligned_challenger",
        "unaligned control must expose the blocked handover reason");
}

void test_flat_active_target_remains_aimable_until_explicit_handover() {
    vision_native::VisionTargetSelector selector(640, 512);
    vision_native::DetectionBatch live;
    live.frame_width = 640;
    live.frame_height = 512;
    auto live_enemy = detection_for_target(260.0f, 256.0f, 0.92f);
    live_enemy.has_cue_point = true;
    live_enemy.cue_x = 260.0f;
    live_enemy.cue_y = 190.0f;
    live_enemy.cue_score = 0.95f;
    live_enemy.color_bonus = 0.30f;
    live.detections.push_back(live_enemy);

    selector.select(live);
    const auto locked = selector.select(live);
    require_true(locked.has_target, "setup should acquire the marked live target");

    vision_native::DetectionBatch death_transition;
    death_transition.frame_width = 640;
    death_transition.frame_height = 512;
    death_transition.detections.push_back(
        wide_low_detection_for_target(260.0f, 274.0f, 0.92f));
    auto live_challenger = detection_for_target(344.0f, 256.0f, 0.92f);
    live_challenger.has_cue_point = true;
    live_challenger.cue_x = 344.0f;
    live_challenger.cue_y = 190.0f;
    live_challenger.cue_score = 0.95f;
    live_challenger.color_bonus = 0.30f;
    death_transition.detections.push_back(live_challenger);

    const auto intent = lower_left_intent(19);
    const auto pending = selector.select(death_transition, intent);
    require_true(
        pending.has_target && pending.aim_authority &&
            pending.selector_target_generation == locked.selector_target_generation,
        "flat posture must retain its observed identity until explicit handover");

    const auto switched = selector.select(
        death_transition, rightward_handover_intent(20));
    require_true(switched.has_target,
                 "aligned reacquisition should select the live challenger");
    require_near(
        switched.target_x,
        344.0f,
        0.001f,
        "released corpse identity must not block an aligned live target acquisition");
}

void test_intent_does_not_grant_fire_authority_to_weak_association() {
    vision_native::VisionTargetSelector selector(640, 512);
    vision_native::DetectionBatch initial;
    initial.frame_width = 640;
    initial.frame_height = 512;
    initial.detections.push_back(detection_for_target(320.0f, 256.0f, 0.92f));

    selector.select(initial);
    const vision_native::VisionResult locked = selector.select(initial);
    require_true(locked.fire_authority, "initial observed target should have fire authority");

    vision_native::DetectionBatch weak;
    weak.frame_width = 640;
    weak.frame_height = 512;
    weak.detections.push_back(detection_for_target(320.0f, 256.0f, 0.30f));

    const vision_native::VisionResult result = selector.select(weak, rightward_intent(9));

    require_true(result.has_target, "weak association should retain a target");
    require_text(
        result.target_source,
        "associated_weak",
        "weak association should preserve weak source");
    require_true(!result.fire_authority, "intent must not grant fire authority to weak association");
    require_true(result.intent_id == 9, "weak association result should carry intent id for logs");
    require_true(!result.intent_applied, "weak association should not report intent-applied ranking");
}

void test_large_single_target_move_requires_fresh_acquisition_intent() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto intent = rightward_intent(11);
    const auto batch = two_target_batch();

    selector.select(batch, intent);
    const vision_native::VisionResult selected = selector.select(batch, intent);
    require_true(selected.intent_applied, "setup should select via intent");

    vision_native::DetectionBatch jump;
    jump.frame_width = 640;
    jump.frame_height = 512;
    // This is a genuine identity jump from the old target, but remains inside
    // the size-scaled new-target pickup envelope around the crosshair.
    jump.detections.push_back(detection_for_target(450.0f, 256.0f, 0.95f));

    const vision_native::VisionResult current = selector.select(jump);

    require_true(!current.has_target,
                 "unassociated large move must release instead of reusing old identity");

    const vision_native::VisionResult reacquired = selector.select(
        jump, rightward_handover_intent(12));
    require_true(reacquired.has_target,
                 "fresh acquisition direction should admit the moved target");
    require_true(
        reacquired.has_selected_detection && reacquired.selected_detection_index == 0,
        "large current movement must use its current detection instead of an old coordinate");
    require_near(
        reacquired.target_x,
        450.0f,
        0.001f,
        "selector must not reject a current single-target coordinate as a tracking jump");
    require_true(reacquired.intent_applied,
                 "reacquisition must expose the fresh selection intent");
}

void test_partial_color_frame_origin_classifies_candidate_cue() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto batch = single_target_batch(320.0f, 256.0f, 0.45f);
    const auto region = selector.required_color_region(batch);
    require_true(region.has_value(), "selector should request a color ROI for plausible low-confidence pickup");
    require_true(region_area(*region) < 640 * 512, "requested color ROI should be partial");

    ColorFrameFixture frame = color_frame_for_region(*region, true);
    const vision_native::VisionResult result = selector.select_with_frame(batch, frame.view);

    require_true(!result.detections.empty(), "annotated result should preserve detections");
    require_true(
        result.detections.front().color_classified,
        "partial color frame should mark detection color classified");
    require_true(
        result.detections.front().has_cue_point,
        "partial color frame origin should let selector detect enemy cue pixels");
}

void test_bgra_cyan_friendly_is_hard_rejected() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto friendly = detection_for_target(320.0f, 256.0f, 0.92f);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(friendly);
    auto frame = full_bgra_frame();
    paint_marker_bgra(frame, friendly, 0, 255, 255);

    const auto first = selector.select_with_frame(batch, frame.view);
    const auto second = selector.select_with_frame(batch, frame.view);

    require_true(!first.has_target && !second.has_target,
                 "cyan friendly must never enter target selection");
    require_true(second.detections.front().color_classified,
                 "production BGRA path must classify friendly color");
    require_true(second.detections.front().is_friendly,
                 "cyan marker must set the friendly hard-filter flag");
    auto foliage=full_bgra_frame();
    paint_marker_bgra(foliage,friendly,0,255,0);
    selector.reset();
    const auto green=selector.select_with_frame(batch,foliage.view);
    require_true(!green.detections.front().is_friendly,"green foliage no longer counts as a friendly marker");
    selector.set_marker_palette(pipeline_contract::MarkerPalette::from_hex("FF0000","00FF00"));
    const auto configured=selector.select_with_frame(batch,foliage.view);
    require_true(configured.detections.front().is_friendly,"custom palette must reach person classification");
}

void test_friendly_switch_and_configured_target_point() {
    const auto person = detection_for_target(320.0f, 256.0f, 0.92f);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640; batch.frame_height = 512;
    batch.detections = {person};
    auto frame = full_bgra_frame();
    paint_marker_bgra(frame, person, 0, 255, 255);
    vision_native::VisionTargetSelector selector(640, 512, 150.0f, false, 0.35f);
    selector.select_with_frame(batch, frame.view);
    const auto selected = selector.select_with_frame(batch, frame.view);
    require_true(selected.has_target && !selected.detections[0].is_friendly,
                 "disabled friend filter must publish an eligible person to downstream consumers");
    require_true(std::fabs(selected.target_y - (person.y1 + (person.y2-person.y1)*0.35f)) < 0.001f,
                 "configured ratio must own selected person point");
    require_true(selected.target_y >= selected.aim_region_y1 && selected.target_y <= selected.aim_region_y2,
                 "configured point must remain inside its aim region");
    selector.set_detection_policy(false, .30f, .65f);
    const auto updated = selector.select_with_frame(batch, frame.view);
    require_true(updated.has_target && updated.selector_target_generation == selected.selector_target_generation,
                 "policy update must preserve selector identity without rebuilding selector");
    require_true(std::fabs(updated.target_y - (person.y1 + (person.y2-person.y1)*.30f)) < .001f,
                 "live policy must recompute aim point on next frame");
    selector.set_detection_policy(true, .35f, .65f);
    const auto friend_now = selector.select_with_frame(batch, frame.view);
    require_true(!friend_now.has_target && friend_now.detections[0].is_friendly,
                 "enabling filter live must revoke a previously admitted friendly person");
    selector.set_detection_policy(false, .35f, .65f);
    selector.reset();
    batch.detections[0].is_friendly = true;
    selector.select(batch);
    const auto no_rgb = selector.select(batch);
    require_true(no_rgb.has_target && !no_rgb.detections[0].is_friendly,
                 "explicit/preclassified flags must obey the same switch without RGB");
    require_true(batch.detections[0].is_friendly, "policy must not mutate caller detections");
    bool rejected = false;
    try { vision_native::VisionTargetSelector invalid(640, 512, 150.0f, false, 1.2f); }
    catch (const std::invalid_argument&) { rejected = true; }
    require_true(rejected, "direct selector API must reject off-body target ratios");
}

void test_bright_pixels_and_nonperson_classes_do_not_acquire() {
    vision_native::VisionTargetSelector selector(640,512,150,false,.35f);
    vision_native::DetectionBatch batch;
    batch.frame_width=640; batch.frame_height=512;
    auto frame=full_bgra_frame();
    std::fill(frame.pixels.begin(),frame.pixels.end(),255);
    require_true(!selector.required_color_region(batch),
                 "empty detector output must not request full-frame light readback");
    for(int i=0;i<3;++i) {
        auto result=selector.select_with_frame(batch,frame.view);
        require_true(result.detections.empty() && !result.has_target && !result.auto_fire,
                     "bright pixels must not generate standalone search targets");
    }
    for(int class_id : {1,2}) {
        auto detection=detection_for_target(320,256,.99f);
        detection.class_id=class_id; detection.has_cue_point=true; detection.cue_score=1.f;
        batch.detections={detection}; selector.reset();
        for(int i=0;i<3;++i) {
            auto result=selector.select(batch);
            require_true(!result.has_target && !result.aim_authority && !result.fire_authority && !result.auto_fire,
                         "nonperson classes must not acquire movement or fire authority");
        }
    }
}

void test_bgra_cyan_friendly_cannot_beat_magenta_enemy() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto friendly = detection_for_target(270.0f, 256.0f, 0.95f);
    const auto enemy = detection_for_target(390.0f, 256.0f, 0.44f);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections = {friendly, enemy};
    auto frame = full_bgra_frame();
    paint_marker_bgra(frame, friendly, 0, 255, 255);
    paint_sparse_bgra(frame, color_region_for(enemy), 255, 0, 255);

    selector.select_with_frame(batch, frame.view);
    const auto result = selector.select_with_frame(batch, frame.view);

    require_true(result.has_target, "magenta enemy must remain selectable");
    require_true(result.has_selected_detection && result.selected_detection_index == 1,
                 "cyan friendly must be removed before magenta enemy ranking");
    require_true(result.detections[0].is_friendly,
                 "mixed frame must preserve the friendly classification");
    require_true(result.detections[1].color_bonus > 0.0f,
                 "magenta marker must contribute enemy cue score");
}

void test_bgra_magenta_cue_assists_low_confidence_person_pickup() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto enemy = detection_for_target(320.0f, 256.0f, 0.44f);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(enemy);
    auto frame = full_bgra_frame();
    paint_sparse_bgra(frame, color_region_for(enemy), 255, 0, 255);

    const auto first = selector.select_with_frame(batch, frame.view);
    const auto result = selector.select_with_frame(batch, frame.view);

    require_true(!first.has_target, "cue-assisted pickup must retain switch confirmation");
    require_true(result.has_target, "magenta cue must assist a low-confidence person pickup");
    require_true(result.detections.front().has_cue_point,
                 "magenta cue must expose its associated cue point");
}

void test_magenta_pixels_without_person_never_create_authority() {
    vision_native::VisionTargetSelector selector(640, 512);
    vision_native::DetectionBatch empty;
    empty.frame_width = 640;
    empty.frame_height = 512;
    auto frame = full_bgra_frame();
    paint_sparse_bgra(frame, {280, 100, 360, 136}, 255, 0, 255);

    const auto result = selector.select_with_frame(empty, frame.view);

    require_true(!result.has_target && !result.aim_authority && !result.fire_authority,
                 "magenta UI pixels without a person detection must remain non-authoritative");
}

void test_magenta_cue_hold_is_aim_only() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto enemy = detection_for_target(320.0f, 256.0f, 0.82f);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(enemy);
    auto frame = full_bgra_frame();
    paint_sparse_bgra(frame, color_region_for(enemy), 255, 0, 255);
    selector.select_with_frame(batch, frame.view);
    const auto locked = selector.select_with_frame(batch, frame.view);
    require_true(locked.has_target, "fixture must acquire the magenta-associated person");

    vision_native::DetectionBatch empty;
    empty.frame_width = 640;
    empty.frame_height = 512;
    const auto held = selector.select_with_frame(empty, frame.view);

    require_true(held.has_target && held.aim_authority,
                 "short magenta cue gap should retain bounded aim continuity");
    require_true(!held.fire_authority && !held.auto_fire,
                 "magenta cue hold must never grant fire authority");
}

void test_cue_only_breaks_body_patch_correspondence() {
    for (bool with_intent : {false, true}) {
        vision_native::VisionTargetSelector selector(640, 512);
        auto batch = single_target_batch(320.f, 256.f, .92f);
        auto frame = full_bgra_frame();
        draw_motion_pattern(frame, 320, 242);
        paint_sparse_bgra(frame, color_region_for(batch.detections.front()), 255, 0, 255);
        const auto select = [&](const vision_native::DetectionBatch& input) {
            return with_intent ? selector.select_with_frame(input, frame.view, {}) :
                                 selector.select_with_frame(input, frame.view);
        };
        select(batch);
        const auto locked = select(batch);
        require_true(locked.has_selected_detection &&
                     locked.detections[locked.selected_detection_index].motion_anchor_score > .45f,
                     "fixture must establish a body patch before occlusion");
        auto empty = batch;
        empty.detections.clear();
        const auto cue = select(empty);
        require_true(cue.has_target && !cue.has_selected_detection,
                     "fixture must continue on marker pixels alone");
        const auto returned = select(batch);
        require_true(returned.has_selected_detection &&
                     returned.selector_target_generation == locked.selector_target_generation,
                     "returning person must retain the same identity");
        require_near(returned.detections[returned.selected_detection_index].motion_anchor_score,
                     .35f, .001f, "first body pixels after cue-only hold must start a new correspondence");
    }
}

void test_single_marked_enemy_pickup_does_not_wait_for_a_second_frame() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto enemy = detection_for_target(320.0f, 256.0f, 0.72f);
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections.push_back(enemy);
    auto frame = full_bgra_frame();
    paint_sparse_bgra(frame, color_region_for(enemy), 255, 0, 255);

    const auto first = selector.select_with_frame(batch, frame.view);

    require_true(first.has_target && first.aim_authority,
                 "one credible marked enemy must publish aim authority on its first frame");
    require_true(first.has_selected_detection && first.selected_detection_index == 0,
                 "fast pickup must retain the marked person's source identity");
}

void test_multiple_marked_enemies_still_require_confirmation() {
    vision_native::VisionTargetSelector selector(640, 512);
    auto left = detection_for_target(280.0f, 256.0f, 0.82f);
    auto right = detection_for_target(360.0f, 256.0f, 0.82f);
    for (auto* detection : {&left, &right}) {
        detection->has_cue_point = true;
        detection->cue_x = (detection->x1 + detection->x2) * 0.5f;
        detection->cue_y = detection->y1 - 8.0f;
        detection->cue_score = 0.95f;
        detection->color_bonus = 0.30f;
    }
    vision_native::DetectionBatch batch;
    batch.frame_width = 640;
    batch.frame_height = 512;
    batch.detections = {left, right};

    const auto first = selector.select(batch);
    const auto second = selector.select(batch);

    require_true(!first.has_target,
                 "multiple credible marked enemies must not take the single-target fast path");
    require_true(second.has_target,
                 "stable multiple-target ranking should still commit after confirmation");
}

void test_magenta_cue_continuation_tracks_visible_marker_for_bounded_ads_hold() {
    constexpr std::uint64_t kMillisecondNs = 1'000'000ull;
    constexpr std::uint64_t kLockTimeNs = 1'000'000'000ull;
    vision_native::VisionTargetSelector selector(640, 512);
    const auto enemy = detection_for_target(320.0f, 256.0f, 0.82f);
    vision_native::DetectionBatch observed;
    observed.frame_width = 640;
    observed.frame_height = 512;
    observed.detections.push_back(enemy);
    auto frame = full_bgra_frame();
    paint_sparse_bgra(frame, color_region_for(enemy), 255, 0, 255);

    observed.captured_at_ns = kLockTimeNs - (5ull * kMillisecondNs);
    selector.select_with_frame(observed, frame.view);
    observed.captured_at_ns = kLockTimeNs;
    const auto locked = selector.select_with_frame(observed, frame.view);
    require_true(locked.has_target, "fixture must acquire a timestamped person+cue target");

    vision_native::DetectionBatch occluded;
    occluded.frame_width = 640;
    occluded.frame_height = 512;
    for (std::uint64_t elapsed_ms = 5ull; elapsed_ms <= 180ull; elapsed_ms += 5ull) {
        occluded.captured_at_ns = kLockTimeNs + (elapsed_ms * kMillisecondNs);
        const auto held = selector.select_with_frame(occluded, frame.view);
        require_true(held.has_target && held.aim_authority,
                     "visible cue should bridge a bounded ADS person occlusion");
        require_text(held.target_source, "cue_hold",
                     "bounded occlusion continuation must remain cue_hold evidence");
        require_true(!held.fire_authority && !held.auto_fire,
                     "bounded cue continuation must never grant fire authority");
    }

    occluded.captured_at_ns = kLockTimeNs + (181ull * kMillisecondNs);
    require_true(!selector.required_color_region(occluded).has_value(),
                 "expired cue boost must stop requesting continuation color ROI");
    const auto expired = selector.select_with_frame(occluded, frame.view);
    require_true(!expired.has_target && !expired.aim_authority && !expired.fire_authority,
                  "cue must lose authority after the bounded ADS continuation ceiling");
}

void test_cue_identity_matches_image_instead_of_nearest_color() {
    vision_native::VisionTargetSelector selector(640, 512);
    auto observed = single_target_batch(320.f, 256.f, .82f);
    observed.captured_at_ns = 2'000'000'000ull;
    const auto diamond = [](ColorFrameFixture& frame, int cx, int cy) {
        for (int y = -3; y <= 3; ++y) for (int x = -3; x <= 3; ++x)
            if (std::abs(x) + std::abs(y) <= 3)
                paint_solid_magenta_bgra(frame, cx + x, cy + y, 0);
    };
    auto initial = full_bgra_frame();
    diamond(initial, 320, 190);
    auto locked = selector.select_with_frame(observed, initial.view);
    require_true(locked.has_target, "appearance fixture must acquire a person with a marker");
    auto moved = full_bgra_frame();
    diamond(moved, 344, 194);
    // Same-color blood/health/UI-like strip is closer than the actual marker.
    for (int x = 280; x <= 335; ++x)
        paint_solid_magenta_bgra(moved, x, 180, 1);
    auto missing = observed;
    missing.detections.clear();
    missing.captured_at_ns += 10'000'000ull;
    const auto held = selector.select_with_frame(missing, moved.view);
    require_true(held.has_target, "current marker must survive nearer same-color clutter");
    require_near(held.target_x, locked.target_x + 24.f, 1.f,
                 "cue continuation replaced the original marker with nearer same-color pixels");
    require_near(held.target_y, locked.target_y + 4.f, 1.f,
                 "cue continuation must preserve marker-to-person geometry");
    require_true(!held.fire_authority && held.selector_target_generation == locked.selector_target_generation,
                 "image association must preserve aim-only authority and identity");
    auto absent = full_bgra_frame();
    for (int x = 270; x <= 410; ++x)
        paint_solid_magenta_bgra(absent, x, 180, 1);
    missing.captured_at_ns += 10'000'000ull;
    require_true(!selector.select_with_frame(missing, absent.view).has_target,
                 "a different same-color shape must not extend missing-person authority");
    auto inverted = full_bgra_frame();
    for (int y = -7; y <= 8; ++y) for (int x = -7; x <= 8; ++x) {
        if (std::abs(x) + std::abs(y) <= 3) continue;
        const auto index = static_cast<std::size_t>(((194 + y) * 640 + 344 + x) * 4);
        inverted.pixels[index + 2] = 255; // Red background, empty marker-shaped hole.
    }
    missing.captured_at_ns += 10'000'000ull;
    require_true(!selector.select_with_frame(missing, inverted.view).has_target,
                 "red background around an empty hole must not match a magenta marker");
    selector.reset();
    require_true(!selector.select_with_frame(missing, moved.view).has_target,
                 "old marker appearance must not acquire a person after reset");
}

void test_cue_appearance_randomized_current_frame_tracking() {
    for (unsigned seed : {6829u, 29023u}) {
        std::mt19937 random(seed);
        for (int scenario = 0; scenario < 32; ++scenario) {
            vision_native::VisionTargetSelector selector(640, 512);
            int cx = 320, cy = 190;
            const int radius = scenario % 3 == 0 ? 4 : 3;
            const bool red = scenario % 2 == 0;
            if (red) selector.set_marker_palette(pipeline_contract::MarkerPalette::from_hex("FF0000","00FFFF"));
            const int length = scenario % 4 < 2 ? 20 : 200;
            std::uint64_t generation = 0;
            for (int tick = 0; tick < length; ++tick) {
                const int old_x = cx, old_y = cy;
                const bool kick = tick % 13 == 12;
                cx = std::clamp(cx + (kick ? (cx < 320 ? 24 : -24) : int(random() % 7) - 3), 270, 370);
                cy = std::clamp(cy + int(random() % 5) - 2, 160, 215);
                auto frame = full_bgra_frame();
                const auto paint = [&](int x, int y, bool is_red) {
                    const auto index = static_cast<std::size_t>((y * 640 + x) * 4);
                    frame.pixels[index + 0] = is_red ? 0 : 255;
                    frame.pixels[index + 1] = 0;
                    frame.pixels[index + 2] = 255;
                };
                for (int y = -radius; y <= radius; ++y) for (int x = -radius; x <= radius; ++x)
                    if (std::abs(x) + std::abs(y) <= radius) paint(cx + x, cy + y, red);
                const bool direct = tick % 20 == 0;
                if (!direct && kick) {
                    // A nearer same-color strip must not steal the fast marker.
                    for (int y = -1; y <= 1; ++y) for (int x = -12; x <= 12; ++x)
                        paint(old_x + x, old_y + y, red);
                }
                auto batch = single_target_batch(float(cx), float(cy + 66), .92f);
                batch.captured_at_ns = 3'000'000'000ull + tick * 5'000'000ull;
                if (!direct) batch.detections.clear();
                const auto roi = selector.required_color_region(batch);
                require_true(roi.has_value(), "fresh marked sequence must request image evidence");
                auto view = frame.view;
                view.data += roi->top * view.row_pitch + roi->left * 4;
                view.origin_x = roi->left; view.origin_y = roi->top;
                view.width = roi->right - roi->left; view.height = roi->bottom - roi->top;
                const auto result = selector.select_with_frame(batch, view);
                require_true(result.has_target && result.aim_authority,
                             "randomized current marker lost tracking");
                require_near(result.target_x, float(cx), 1.f, "randomized marker X identity drifted");
                require_near(result.target_y, float(cy + 66), 1.f, "randomized marker Y identity drifted");
                if (!generation) generation = result.selector_target_generation;
                require_true(result.selector_target_generation == generation,
                             "appearance tracking changed the person identity");
                if (!direct) require_true(!result.fire_authority && !result.auto_fire,
                                         "pixel continuation gained fire authority");
            }
        }
    }
}

void test_cue_readback_includes_active_search_with_unrelated_detection() {
    // A friendly detection still needs color readback before it can be rejected.
    // It must not replace the active enemy's readback requirements.
    for (unsigned seed : {731u, 1949u}) {
        std::mt19937 random(seed);
        std::uniform_int_distribution<int> step(-12, 12);
        for (int scenario = 0; scenario < 32; ++scenario) {
            vision_native::VisionTargetSelector full(640, 512), cropped(640, 512);
            auto observed = single_target_batch(320.f, 256.f, .82f);
            observed.captured_at_ns = 2'000'000'000ull;
            observed.detections[0] = marked_detection_for_target(320, 256, 320, 190, .82f);
            auto initial = full_bgra_frame();
            paint_solid_magenta_bgra(initial, 320, 190, 1);
            const auto acquired = full.select_with_frame(observed, initial.view);
            require_true(acquired.has_target && cropped.select_with_frame(observed, initial.view).has_target,
                         "readback fixture must acquire the same person");
            int x = 320, y = 190;
            const int length = scenario % 2 ? 24 : 1;
            for (int tick = 1; tick <= length; ++tick) {
                x = std::clamp(x + step(random), 240, 390);
                y = std::clamp(y + step(random), 130, 230);
                auto frame = full_bgra_frame();
                paint_solid_magenta_bgra(frame, x, y, 1);
                auto missing = single_target_batch(530.f, 370.f, .82f);
                missing.captured_at_ns = observed.captured_at_ns + tick * 5'000'000ull;
                paint_marker_bgra(frame, missing.detections[0], 0, 255, 255);
                const auto expected = full.select_with_frame(missing, frame.view);
                require_true(expected.has_target, "full-frame reference must follow the visible cue");
                const auto roi = cropped.required_color_region(missing);
                require_true(roi.has_value(), "active cue requires a color readback");
                auto view = frame.view;
                view.data += roi->top * view.row_pitch + roi->left * 4;
                view.origin_x = roi->left;
                view.origin_y = roi->top;
                view.width = roi->right - roi->left;
                view.height = roi->bottom - roi->top;
                const auto actual = cropped.select_with_frame(missing, view);
                require_true(actual.has_target && actual.aim_authority,
                             "unrelated detection readback omitted the active cue search region");
                require_near(actual.target_x, expected.target_x, .001f,
                             "partial readback changed current cue X");
                require_near(actual.target_y, expected.target_y, .001f,
                             "partial readback changed current cue Y");
                require_true(actual.selector_target_generation == acquired.selector_target_generation
                             && !actual.fire_authority && !actual.auto_fire,
                             "readback repair must preserve identity and aim-only authority");
                require_text(actual.target_source, "cue_hold", "readback must retain cue evidence type");
            }
        }
    }
}

void test_magenta_cue_continuation_uses_current_marker_after_fast_motion() {
    constexpr std::uint64_t kMillisecondNs = 1'000'000ull;
    constexpr std::uint64_t kLockTimeNs = 2'000'000'000ull;
    vision_native::VisionTargetSelector selector(640, 512);
    auto enemy = detection_for_target(320.0f, 256.0f, 0.82f);
    enemy.has_cue_point = true;
    enemy.cue_x = 320.0f;
    enemy.cue_y = 190.0f;
    enemy.cue_score = 0.95f;
    enemy.color_bonus = 0.30f;
    vision_native::DetectionBatch observed;
    observed.frame_width = 640;
    observed.frame_height = 512;
    observed.captured_at_ns = kLockTimeNs;
    observed.detections.push_back(enemy);
    auto initial = full_bgra_frame();
    paint_solid_magenta_bgra(initial, 320, 190, 1);
    const auto locked = selector.select_with_frame(observed, initial.view);
    require_true(locked.has_target, "fixture must acquire a marked person");

    auto moved_frame = full_bgra_frame();
    paint_solid_magenta_bgra(moved_frame, 350, 190, 1);
    vision_native::DetectionBatch occluded;
    occluded.frame_width = 640;
    occluded.frame_height = 512;
    occluded.captured_at_ns = kLockTimeNs + (10ull * kMillisecondNs);
    const auto held = selector.select_with_frame(occluded, moved_frame.view);

    require_true(held.has_target && held.aim_authority,
                 "a visible marker moving 30 px between results must remain authoritative");
    require_text(held.target_source, "cue_hold",
                 "fast current-marker tracking must remain cue_hold");
    require_near(held.target_x, locked.target_x + 30.0f, 1.0f,
                 "cue_hold target must translate from the current marker, not the old point");
    require_near(held.target_y, locked.target_y, 1.0f,
                 "horizontal cue motion must preserve the learned cue-to-target Y offset");
    require_near(held.aim_region_x1, locked.aim_region_x1 + 30.0f, 1.0f,
                 "cue must translate the prior R instead of rebuilding it from cue height");
    require_near(held.aim_region_y1, locked.aim_region_y1, 1.0f,
                 "horizontal cue motion must preserve R height and vertical placement");
}

void test_magenta_cue_continuation_selects_nearest_component_not_color_average() {
    constexpr std::uint64_t kMillisecondNs = 1'000'000ull;
    constexpr std::uint64_t kLockTimeNs = 2'500'000'000ull;
    vision_native::VisionTargetSelector selector(640, 512);
    auto enemy = detection_for_target(320.0f, 256.0f, 0.82f);
    enemy.has_cue_point = true;
    enemy.cue_x = 320.0f;
    enemy.cue_y = 190.0f;
    enemy.cue_score = 0.95f;
    enemy.color_bonus = 0.30f;
    vision_native::DetectionBatch observed;
    observed.frame_width = 640;
    observed.frame_height = 512;
    observed.captured_at_ns = kLockTimeNs;
    observed.detections.push_back(enemy);
    auto initial = full_bgra_frame();
    paint_solid_magenta_bgra(initial, 320, 190, 1);
    const auto locked = selector.select_with_frame(observed, initial.view);
    require_true(locked.has_target, "fixture must acquire a marked person");

    auto cluttered_frame = full_bgra_frame();
    paint_solid_magenta_bgra(cluttered_frame, 326, 190, 1);
    paint_solid_magenta_bgra(cluttered_frame, 334, 190, 2);
    vision_native::DetectionBatch occluded;
    occluded.frame_width = 640;
    occluded.frame_height = 512;
    occluded.captured_at_ns = kLockTimeNs + (10ull * kMillisecondNs);
    const auto held = selector.select_with_frame(occluded, cluttered_frame.view);

    require_true(held.has_target && held.aim_authority,
                 "current marker component must survive nearby magenta clutter");
    require_near(held.target_x, locked.target_x + 6.0f, 1.0f,
                 "cue tracker must choose the nearest coherent component instead of averaging magenta blobs");
}

void test_magenta_cue_continuation_releases_when_marker_evidence_stops() {
    constexpr std::uint64_t kMillisecondNs = 1'000'000ull;
    constexpr std::uint64_t kLockTimeNs = 1'500'000'000ull;
    vision_native::VisionTargetSelector selector(640, 512);
    const auto enemy = detection_for_target(320.0f, 256.0f, 0.82f);
    vision_native::DetectionBatch observed;
    observed.frame_width = 640;
    observed.frame_height = 512;
    observed.detections.push_back(enemy);
    auto marker_frame = full_bgra_frame();
    paint_sparse_bgra(marker_frame, color_region_for(enemy), 255, 0, 255);
    auto dark_frame = full_bgra_frame();

    observed.captured_at_ns = kLockTimeNs - (5ull * kMillisecondNs);
    selector.select_with_frame(observed, marker_frame.view);
    observed.captured_at_ns = kLockTimeNs;
    require_true(
        selector.select_with_frame(observed, marker_frame.view).has_target,
        "fixture must acquire a timestamped person+cue target");

    vision_native::DetectionBatch occluded;
    occluded.frame_width = 640;
    occluded.frame_height = 512;
    occluded.captured_at_ns = kLockTimeNs + (10ull * kMillisecondNs);
    require_true(
        selector.select_with_frame(occluded, marker_frame.view).has_target,
        "current marker should start cue continuation");

    occluded.captured_at_ns = kLockTimeNs + (61ull * kMillisecondNs);
    const auto expired = selector.select_with_frame(occluded, dark_frame.view);
    require_true(
        !expired.has_target && !expired.aim_authority,
        "cue continuation must release after 50 ms without marker evidence");
}

void test_roi_miss_preserves_identity_without_old_coordinate_authority() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto batch = single_target_batch(320.0f, 256.0f, 0.45f);
    const auto region = selector.required_color_region(batch);
    require_true(region.has_value(), "setup should request color ROI");
    ColorFrameFixture frame = color_frame_for_region(*region, true);

    selector.select_with_frame(batch, frame.view);
    const vision_native::VisionResult locked = selector.select_with_frame(batch, frame.view);
    require_true(locked.has_target, "setup should acquire target with cue evidence");
    require_true(selector.wants_color_frame(), "setup should leave selector wanting cue-hold color frame");

    vision_native::DetectionBatch empty;
    empty.frame_width = 640;
    empty.frame_height = 512;
    const auto cue_region = selector.required_color_region(empty);
    require_true(cue_region.has_value(), "active cue target should request cue-hold ROI");

    ColorFrameFixture missing_roi = color_frame_for_region({0, 0, 8, 8}, false);
    const std::uint64_t generation = locked.selector_target_generation;
    const vision_native::VisionResult held = selector.select_with_frame(empty, missing_roi.view);

    require_true(
        !held.has_target && !held.aim_authority && !held.fire_authority,
        "missing cue pixels must not turn the previous person coordinate into actuation authority");
    require_true(
        held.selector_target_generation == generation,
        "a missing requested ROI may preserve target identity for the next complete frame");
}

void test_required_color_region_clamps_edge_candidate_to_screen() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto batch = single_target_batch(10.0f, 72.0f, 0.92f);

    const auto region = selector.required_color_region(batch);

    require_true(region.has_value(), "edge candidate should still request a color ROI");
    require_true(region->left >= 0, "edge ROI left should clamp to screen");
    require_true(region->top >= 0, "edge ROI top should clamp to screen");
    require_true(region->right <= 640, "edge ROI right should clamp to screen");
    require_true(region->bottom <= 512, "edge ROI bottom should clamp to screen");
}

void test_external_cue_continuation_does_not_request_full_color_frame() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto batch = single_target_batch(320.0f, 256.0f, 0.45f);
    const auto region = selector.required_color_region(batch);
    require_true(region.has_value(), "setup should request color ROI");
    ColorFrameFixture frame = color_frame_for_region(*region, true);
    selector.select_with_frame(batch, frame.view);
    const vision_native::VisionResult locked = selector.select_with_frame(batch, frame.view);
    require_true(locked.has_target, "setup should acquire target with cue evidence");

    vision_native::DetectionBatch cue;
    cue.frame_width = 640;
    cue.frame_height = 512;
    cue.has_external_cue = true;
    cue.external_cue_x = locked.detections.front().cue_x;
    cue.external_cue_y = locked.detections.front().cue_y;
    cue.external_cue_score = 0.90f;

    const auto requested = selector.required_color_region(cue);

    require_true(
        !requested.has_value(),
        "external cue continuation should not request a full color frame when there are no detections");
}

void test_wide_low_no_cue_candidate_retains_full_authority() {
    vision_native::VisionTargetSelector selector(640, 512);
    vision_native::DetectionBatch uncertain;
    uncertain.frame_width = 640;
    uncertain.frame_height = 512;
    uncertain.detections.push_back(wide_low_detection_for_target(320.0f, 256.0f, 0.92f));
    ColorFrameFixture dark_full_frame = color_frame_for_region({0, 0, 640, 512}, false);

    selector.select_with_frame(uncertain, dark_full_frame.view);
    const vision_native::VisionResult result =
        selector.select_with_frame(uncertain, dark_full_frame.view);

    require_true(result.has_target, "wide-low no-cue candidate must retain full person authority");
    require_text(
        result.target_source,
        "observed",
        "wide-low no-cue candidate must remain strong observed evidence");
    require_true(result.aim_authority, "observed target retains full aim authority");
    require_true(result.fire_authority, "observed target retains normal fire eligibility");
}

void test_wide_low_no_cue_candidate_retains_observed_authority() {
    vision_native::VisionTargetSelector selector(640, 512);
    const auto live = single_target_batch(320.0f, 256.0f, 0.45f);
    const auto live_region = selector.required_color_region(live);
    require_true(live_region.has_value(), "setup should request a live target color ROI");
    ColorFrameFixture live_frame = color_frame_for_region(*live_region, true);

    selector.select_with_frame(live, live_frame.view);
    const vision_native::VisionResult locked = selector.select_with_frame(live, live_frame.view);
    require_true(locked.has_target, "setup should acquire target with head cue evidence");
    require_true(selector.wants_color_frame(), "setup should keep cue tracking active");

    vision_native::DetectionBatch corpse;
    corpse.frame_width = 640;
    corpse.frame_height = 512;
    corpse.detections.push_back(wide_low_detection_for_target(320.0f, 280.0f, 0.92f));
    ColorFrameFixture dark_full_frame = color_frame_for_region({0, 0, 640, 512}, false);

    const vision_native::VisionResult result = selector.select_with_frame(corpse, dark_full_frame.view);

    require_true(
        result.has_target && result.aim_authority && result.fire_authority &&
            result.selector_target_generation == locked.selector_target_generation,
        "wide-low current observation must remain aimable with normal observed authority");
}

void test_enemy_marker_history_does_not_veto_current_flat_person() {
    constexpr std::uint64_t kMillisecondNs = 1'000'000ull;
    constexpr std::uint64_t kLockTimeNs = 2'000'000'000ull;
    vision_native::VisionTargetSelector selector(640, 512);
    auto live = single_target_batch(320.0f, 256.0f, 0.45f);
    const auto live_region = selector.required_color_region(live);
    require_true(live_region.has_value(), "setup should request a live target color ROI");
    ColorFrameFixture live_frame = color_frame_for_region(*live_region, true);

    live.captured_at_ns = kLockTimeNs - (5ull * kMillisecondNs);
    selector.select_with_frame(live, live_frame.view);
    live.captured_at_ns = kLockTimeNs;
    const auto locked = selector.select_with_frame(live, live_frame.view);
    require_true(
        locked.has_target && locked.enemy_cue_current &&
            locked.enemy_identity_confirmed,
        "setup should acquire and publish current enemy marker evidence");

    ColorFrameFixture dark_full_frame = color_frame_for_region({0, 0, 640, 512}, false);
    auto upright_gap = single_target_batch(320.0f, 256.0f, 0.92f);
    upright_gap.captured_at_ns = kLockTimeNs + (10ull * kMillisecondNs);
    const auto continued = selector.select_with_frame(upright_gap, dark_full_frame.view);
    require_true(
        continued.has_target && !continued.enemy_cue_current &&
            continued.enemy_identity_confirmed,
        "one upright marker gap should retain identity but publish degraded current evidence");

    vision_native::DetectionBatch corpse;
    corpse.frame_width = 640;
    corpse.frame_height = 512;
    corpse.captured_at_ns = kLockTimeNs + (20ull * kMillisecondNs);
    corpse.detections.push_back(wide_low_detection_for_target(320.0f, 280.0f, 0.92f));
    const auto result = selector.select_with_frame(corpse, dark_full_frame.view);

    require_true(
        result.has_target && result.aim_authority && result.fire_authority &&
            result.selector_target_generation == locked.selector_target_generation,
        "marker history must not turn a current flat-body observation into a target veto");
}

void test_enemy_marker_loss_with_flat_body_remains_aimable() {
    constexpr std::uint64_t kMillisecondNs = 1'000'000ull;
    constexpr std::uint64_t kLockTimeNs = 3'000'000'000ull;
    vision_native::VisionTargetSelector selector(640, 512);
    auto marked = single_target_batch(320.0f, 256.0f, 0.45f);
    const auto marked_region = selector.required_color_region(marked);
    require_true(marked_region.has_value(), "setup should request an enemy-marker ROI");
    ColorFrameFixture marked_frame = color_frame_for_region(*marked_region, true);

    marked.captured_at_ns = kLockTimeNs - (5ull * kMillisecondNs);
    selector.select_with_frame(marked, marked_frame.view);
    marked.captured_at_ns = kLockTimeNs;
    const auto locked = selector.select_with_frame(marked, marked_frame.view);
    require_true(locked.has_target, "setup should acquire the marked target");

    ColorFrameFixture dark_full_frame = color_frame_for_region({0, 0, 640, 512}, false);
    auto marker_gap = single_target_batch(320.0f, 256.0f, 0.92f);
    marker_gap.captured_at_ns = kLockTimeNs + (40ull * kMillisecondNs);
    const auto grace = selector.select_with_frame(marker_gap, dark_full_frame.view);
    require_true(
        grace.has_target,
        "a brief marker gap should retain the same upright target during grace");

    marker_gap.captured_at_ns = kLockTimeNs + (81ull * kMillisecondNs);
    // User contract 2026-09-28: a flat body is still a legal aim target.
    // The November 6 contract makes marker presence neutral for observed people.
    marker_gap.detections = {wide_low_detection_for_target(320.0f, 280.0f, 0.92f)};
    const auto expired = selector.select_with_frame(marker_gap, dark_full_frame.view);
    require_true(
        expired.has_target && expired.aim_authority && expired.fire_authority,
        "marker loss plus a flat body must remain aimable");

    marker_gap.captured_at_ns = kLockTimeNs + (140ull * kMillisecondNs);
    const auto still_rejected = selector.select_with_frame(marker_gap, dark_full_frame.view);
    marker_gap.captured_at_ns = kLockTimeNs + (200ull * kMillisecondNs);
    const auto not_reacquired = selector.select_with_frame(marker_gap, dark_full_frame.view);
    require_true(
        still_rejected.has_target && not_reacquired.has_target &&
            still_rejected.selector_target_generation == locked.selector_target_generation &&
            not_reacquired.selector_target_generation == locked.selector_target_generation,
        "flat observations must continue without inventing a replacement identity");

    auto drifting_corpse = marker_gap;
    drifting_corpse.detections = {wide_low_detection_for_target(370.0f, 270.0f, 0.92f)};
    drifting_corpse.captured_at_ns = kLockTimeNs + (210ull * kMillisecondNs);
    const auto drift_pending = selector.select_with_frame(drifting_corpse, dark_full_frame.view);
    drifting_corpse.captured_at_ns = kLockTimeNs + (220ull * kMillisecondNs);
    const auto drift_rejected = selector.select_with_frame(drifting_corpse, dark_full_frame.view);
    require_true(
        drift_pending.has_target && drift_rejected.has_target &&
            drift_pending.fire_authority && drift_rejected.fire_authority,
        "a moving flat body must remain aimable with normal observed authority");

    marked.captured_at_ns = kLockTimeNs + (230ull * kMillisecondNs);
    const auto marker_returned = selector.select_with_frame(marked, marked_frame.view);
    require_true(
        marker_returned.has_target,
        "a direct person-plus-enemy-marker observation should revive the same spatial target");
}

void test_upright_candidate_without_prior_marker_is_not_blanket_rejected() {
    constexpr std::uint64_t kMillisecondNs = 1'000'000ull;
    vision_native::VisionTargetSelector selector(640, 512);
    auto unmarked = single_target_batch(320.0f, 256.0f, 0.92f);
    ColorFrameFixture dark_full_frame = color_frame_for_region({0, 0, 640, 512}, false);

    unmarked.captured_at_ns = 4'000'000'000ull;
    selector.select_with_frame(unmarked, dark_full_frame.view);
    unmarked.captured_at_ns += 200ull * kMillisecondNs;
    const auto result = selector.select_with_frame(unmarked, dark_full_frame.view);

    require_true(
        result.has_target && !result.enemy_cue_current &&
            !result.enemy_identity_confirmed,
        "marker-loss expiry must not turn the enemy marker into a global pickup requirement");
}

void test_selector_owns_size_scaled_ads_pickup_gate() {
    vision_native::VisionTargetSelector inside_selector(640, 512);
    vision_native::DetectionBatch inside;
    inside.frame_width = 640;
    inside.frame_height = 512;
    // A 140 px-tall body gets a 180.76 px radius from the 150 px base.
    inside.detections.push_back(
        detection_for_target(320.0f, 400.0f, 0.92f));

    const auto pending = inside_selector.select(inside);
    const auto admitted = inside_selector.select(inside);
    require_true(pending.has_target,
                 "a single strong unmarked person shares marked-person acquisition timing");
    require_true(admitted.has_target,
                 "candidate inside the dynamic pickup radius must be admitted");
    require_near(admitted.target_y, 400.0f, 0.001f,
                 "selector must publish the confirmed candidate geometry unchanged");

    vision_native::VisionTargetSelector outside_selector(640, 512);
    vision_native::DetectionBatch outside = inside;
    outside.detections.clear();
    outside.detections.push_back(
        detection_for_target(320.0f, 440.0f, 0.92f));
    require_true(!outside_selector.select(outside).has_target,
                 "outside candidate must not enter pickup confirmation");
    require_true(!outside_selector.select(outside).has_target,
                 "small target outside its dynamic radius must remain unselected");
}

void test_flat_person_after_dropout_is_not_vetoed_by_marker_history() {
    constexpr std::uint64_t kMillisecondNs = 1'000'000ull;
    constexpr std::uint64_t kLockTimeNs = 5'000'000'000ull;
    vision_native::VisionTargetSelector selector(640, 512);
    auto marked = single_target_batch(320.0f, 256.0f, 0.45f);
    const auto marked_region = selector.required_color_region(marked);
    require_true(marked_region.has_value(), "setup should request an enemy-marker ROI");
    ColorFrameFixture marked_frame = color_frame_for_region(*marked_region, true);
    ColorFrameFixture dark_full_frame = color_frame_for_region({0, 0, 640, 512}, false);

    marked.captured_at_ns = kLockTimeNs - (5ull * kMillisecondNs);
    selector.select_with_frame(marked, marked_frame.view);
    marked.captured_at_ns = kLockTimeNs;
    require_true(
        selector.select_with_frame(marked, marked_frame.view).has_target,
        "setup should acquire the marked target");

    vision_native::DetectionBatch dropout;
    dropout.frame_width = 640;
    dropout.frame_height = 512;
    dropout.captured_at_ns = kLockTimeNs + (60ull * kMillisecondNs);
    const auto missing = selector.select_with_frame(dropout, dark_full_frame.view);
    require_true(
        !missing.has_target,
        "a frame with neither person nor marker should publish no target");

    auto corpse = single_target_batch(320.0f, 256.0f, 0.92f);
    corpse.detections = {wide_low_detection_for_target(320.0f, 280.0f, 0.92f)};
    corpse.captured_at_ns = kLockTimeNs + (90ull * kMillisecondNs);
    const auto expired = selector.select_with_frame(corpse, dark_full_frame.view);
    corpse.captured_at_ns = kLockTimeNs + (120ull * kMillisecondNs);
    const auto not_reacquired = selector.select_with_frame(corpse, dark_full_frame.view);
    require_true(
        expired.has_target && not_reacquired.has_target &&
            expired.aim_authority && expired.fire_authority,
        "current flat-body observations after dropout must not be vetoed by marker history");
}

void test_motion_anchor_ignores_box_edge_reconstruction_and_tracks_person() {
    vision_native::VisionTargetSelector selector(640, 512);
    auto frame = full_bgra_frame();
    draw_motion_pattern(frame, 320, 242);
    auto stable = single_target_batch(320.0f, 256.0f, 0.92f);

    selector.select_with_frame(stable, frame.view);
    const auto locked = selector.select_with_frame(stable, frame.view);
    require_true(
        locked.has_selected_detection,
        "setup should select the textured person");
    const auto initial = locked.detections[
        locked.selected_detection_index];
    require_true(
        initial.has_motion_anchor,
        "selected textured person should expose a motion anchor");

    auto deformed = stable;
    deformed.detections[0].x2 += 16.0f;
    deformed.detections[0].y2 -= 40.0f;
    const auto reconstructed =
        selector.select_with_frame(deformed, frame.view);
    const auto reconstructed_detection = reconstructed.detections[
        reconstructed.selected_detection_index];
    require_true(
        reconstructed_detection.has_motion_anchor,
        "box reconstruction should retain the visual motion anchor");
    require_near(
        reconstructed_detection.motion_anchor_x,
        initial.motion_anchor_x,
        1.0f,
        "single horizontal edge motion must not move person anchor");
    require_near(
        reconstructed_detection.motion_anchor_y,
        initial.motion_anchor_y,
        1.0f,
        "single vertical edge motion must not move person anchor");

    auto severely_deformed = stable;
    severely_deformed.detections[0].x2 += 28.0f;
    severely_deformed.detections[0].y2 -= 54.0f;
    const auto required_after_severe_deformation =
        selector.required_color_region(severely_deformed);
    require_true(
        required_after_severe_deformation.has_value() &&
            required_after_severe_deformation->left <=
                static_cast<int>(initial.motion_anchor_x) - 12 &&
            required_after_severe_deformation->right >=
                static_cast<int>(initial.motion_anchor_x) + 12 &&
            required_after_severe_deformation->top <=
                static_cast<int>(initial.motion_anchor_y) - 12 &&
            required_after_severe_deformation->bottom >=
                static_cast<int>(initial.motion_anchor_y) + 12,
        "color readback should retain the confirmed anchor search neighborhood");
    const auto severely_reconstructed =
        selector.select_with_frame(severely_deformed, frame.view);
    const auto severely_reconstructed_detection =
        severely_reconstructed.detections[
            severely_reconstructed.selected_detection_index];
    require_true(
        severely_reconstructed_detection.has_motion_anchor,
        "large body-box reconstruction should retain the visual motion anchor");
    require_near(
        severely_reconstructed_detection.motion_anchor_x,
        initial.motion_anchor_x,
        1.0f,
        "large horizontal edge motion must not move person anchor");
    require_near(
        severely_reconstructed_detection.motion_anchor_y,
        initial.motion_anchor_y,
        1.0f,
        "large vertical edge motion must not move person anchor");

    auto moved_frame = full_bgra_frame();
    draw_motion_pattern(moved_frame, 325, 238);
    auto moved = stable;
    moved.detections[0].x1 += 5.0f;
    moved.detections[0].x2 += 5.0f;
    moved.detections[0].y1 -= 4.0f;
    moved.detections[0].y2 -= 4.0f;
    const auto translated =
        selector.select_with_frame(moved, moved_frame.view);
    const auto translated_detection =
        translated.detections[translated.selected_detection_index];
    require_true(
        translated_detection.has_motion_anchor,
        "rigidly translated person should retain the visual anchor");
    require_near(
        translated_detection.motion_anchor_x -
            severely_reconstructed_detection.motion_anchor_x,
        5.0f,
        1.0f,
        "motion anchor should preserve horizontal person translation");
    require_near(
        translated_detection.motion_anchor_y -
            severely_reconstructed_detection.motion_anchor_y,
        -4.0f,
        1.0f,
        "motion anchor should preserve vertical person translation");
}

void test_weak_box_cannot_reconstruct_chest_over_tracked_pixels() {
    vision_native::VisionTargetSelector selector(640,512);
    auto frame=full_bgra_frame();draw_motion_pattern(frame,320,242);
    auto batch=single_target_batch(320.f,256.f,.92f);
    selector.select_with_frame(batch,frame.view);
    const auto strong=selector.select_with_frame(batch,frame.view);
    require_true(strong.has_target,"strong geometry established");
    batch.detections[0].conf=.3f;batch.detections[0].y2+=80.f;
    const auto weak=selector.select_with_frame(batch,frame.view);
    require_true(weak.has_target && weak.has_selected_detection,"current weak person retains tracking");
    require_near(weak.target_y,strong.target_y,1.f,
        "stationary matched pixels cannot move chest because weak box bottom expanded");
    auto moved=full_bgra_frame();draw_motion_pattern(moved,325,238);
    batch.detections[0].x1+=5;batch.detections[0].x2+=5;
    batch.detections[0].y1-=4;batch.detections[0].y2-=4;
    const auto tracking=selector.select_with_frame(batch,moved.view);
    require_near(tracking.target_y,strong.target_y-4,1.f,"weak pixels retain actual vertical motion");
    require_near(tracking.target_x,strong.target_x+5,1.f,"weak pixels retain actual horizontal motion");
    batch.detections[0].conf=.92f;
    const auto returned=selector.select_with_frame(batch,moved.view);
    require_true(returned.target_y>tracking.target_y+10,
        "a returning strong body immediately owns new anatomy; weak reference cannot pin it");
}

void test_selector_generation_survives_frame_local_observation_changes() {
    vision_native::VisionTargetSelector selector(640, 512);
    auto same_target = single_target_batch(260.0f, 256.0f, 0.92f);
    same_target.frame_id = 101;
    const auto pending_pick = selector.select(same_target);
    same_target.frame_id = 102;
    const auto first = selector.select(same_target);
    same_target.frame_id = 103;
    const auto second = selector.select(same_target);
    require_true(first.selector_identity_protocol,
                 "selector must publish its identity protocol");
    require_true(first.selector_target_generation != 0,
                 "initial selector commit must create a generation");
    require_true(second.selector_target_generation == first.selector_target_generation,
                 "frame-local source ids must not create a new selector generation");
    require_true(second.selector_target_generation == first.selector_target_generation,
                 "same target across a third fresh frame must retain generation");
    require_true(!second.selector_target_changed,
                 "same-target continuation must not report replacement");

    vision_native::DetectionBatch replacement = same_target;
    replacement.frame_id = 104;
    replacement.detections[0] = detection_for_target(260.0f, 256.0f, 0.40f);
    replacement.detections.push_back(detection_for_target(336.0f, 256.0f, 0.92f));
    const auto pending = selector.select(
        replacement, rightward_handover_intent(81));
    require_true(pending.selector_target_generation > first.selector_target_generation,
                 "decisive replacement must increment generation immediately");
    require_true(pending.selector_target_changed,
                 "decisive replacement must publish changed=true immediately");
    replacement.frame_id = 105;
    const auto switched = selector.select(
        replacement, rightward_handover_intent(81));
    require_true(switched.selector_target_generation == pending.selector_target_generation,
                 "continued replacement must retain the new selector generation");
    require_true(!switched.selector_target_changed,
                 "continued replacement must not publish another identity change");
}

void test_motion_anchor_cannot_retain_background_outside_person() {
    vision_native::VisionTargetSelector selector(640,512);
    auto frame=full_bgra_frame();
    draw_motion_pattern(frame,375,242);
    auto batch=single_target_batch(375,256,.92f);
    selector.select_with_frame(batch,frame.view);
    const auto before=selector.select_with_frame(batch,frame.view);
    require_true(before.has_selected_detection,"background fixture must first establish an anchor");
    // The old identical patch remains visible on the background, but the
    // currently selected person is now supported by a different body box.
    for (int step=1;step<=55;++step) {
        batch=single_target_batch(375.f-step,256,.92f);
        const auto moved=selector.select_with_frame(batch,frame.view);
        require_true(moved.has_selected_detection,"rejecting an anchor must preserve current person acquisition");
        const auto& detection=moved.detections[moved.selected_detection_index];
        require_true(!detection.has_motion_anchor ||
            (detection.motion_anchor_x>=detection.x1 && detection.motion_anchor_x<=detection.x2 &&
             detection.motion_anchor_y>=detection.y1 && detection.motion_anchor_y<=detection.y2),
            "a perfectly correlated background patch is not an observed person motion anchor");
    }
}

void test_confirmed_frame_replacement_bootstraps_a_new_motion_anchor() {
    vision_native::VisionTargetSelector selector(640, 512);
    auto old_target = single_target_batch(260.0f, 256.0f, 0.92f);
    auto old_frame = full_bgra_frame();
    draw_motion_pattern(old_frame, 260, 242);

    selector.select_with_frame(old_target, old_frame.view);
    const auto old_locked =
        selector.select_with_frame(old_target, old_frame.view);
    require_true(old_locked.has_selected_detection,
                 "replacement fixture must first lock the original person");
    const auto old_detection = old_locked.detections[
        old_locked.selected_detection_index];
    require_true(old_detection.has_motion_anchor,
                 "replacement fixture must establish the old appearance anchor");

    auto replacement = old_target;
    replacement.frame_id = 104;
    replacement.detections[0] = detection_for_target(260.0f, 256.0f, 0.40f);
    replacement.detections.push_back(
        detection_for_target(340.0f, 256.0f, 0.92f));
    auto replacement_frame = full_bgra_frame();
    draw_motion_pattern(replacement_frame, 340, 242);

    auto correction_only = rightward_intent(30);
    correction_only.purpose =
        pipeline_contract::UserAimIntentPurpose::CorrectCurrentTarget;
    const auto pending = selector.select_with_frame(
        replacement, replacement_frame.view, correction_only);
    require_true(
        pending.selector_target_generation == old_locked.selector_target_generation,
        "current-target correction must retain the old selector generation");
    replacement.frame_id = 105;
    auto handover = rightward_intent(31);
    handover.purpose =
        pipeline_contract::UserAimIntentPurpose::HandoverTarget;
    const auto switched = selector.select_with_frame(
        replacement, replacement_frame.view, handover);
    require_true(switched.selector_target_changed,
                 "boundary-qualified handover must reach the replacement boundary");
    require_true(switched.has_selected_detection,
                 "confirmed replacement must publish the new detection");
    const auto new_detection = switched.detections[
        switched.selected_detection_index];
    require_true(
        new_detection.has_motion_anchor &&
            std::fabs(new_detection.motion_anchor_x - 340.0f) <= 2.0f &&
            std::fabs(new_detection.motion_anchor_y - 242.0f) <= 2.0f,
        "confirmed replacement must bootstrap its anchor from the new person, not the old patch");
    require_true(
        std::fabs(new_detection.motion_anchor_x - old_detection.motion_anchor_x) > 20.0f,
        "replacement anchor must not inherit the previous person's location");
}

struct CueGeometryRegressionMetrics {
    bool generation_changed = false;
    bool generation_offset_reset = false;
    bool reconstructed_residual_rejected = false;
    bool observed_single_target_preserved = false;
    bool multi_target_intent_handoff_preserved = false;
    bool cue_without_person_rejected = false;
    bool cue_hold_remained_aim_only = false;
    float held_after_replacement_y = 0.0f;
    float wrong_reconstructed_y = 0.0f;
};

CueGeometryRegressionMetrics measure_cue_geometry_regressions() {
    CueGeometryRegressionMetrics metrics;

    {
        vision_native::VisionTargetSelector selector(640, 512);
        auto old_target = single_target_batch(260.0f, 256.0f, 0.92f);
        old_target.frame_id = 101;
        old_target.captured_at_ns = 1'000'000'000ull;
        old_target.detections[0] = marked_detection_for_target(
            260.0f, 256.0f, 260.0f, 180.0f, 0.92f);
        selector.select(old_target);
        const auto old_locked = selector.select(old_target);

        auto replacement = old_target;
        replacement.frame_id = 102;
        replacement.captured_at_ns = 1'010'000'000ull;
        replacement.detections[0] = detection_for_target(260.0f, 256.0f, 0.35f);
        replacement.detections.push_back(marked_detection_for_target(
            340.0f, 256.0f, 340.0f, 210.0f, 0.95f));
        const auto first_replacement = selector.select(
            replacement, rightward_handover_intent(81));
        replacement.frame_id = 103;
        replacement.captured_at_ns += 5'000'000ull;
        const auto switched = selector.select(
            replacement, rightward_handover_intent(81));
        metrics.generation_changed = switched.has_target &&
            switched.selector_target_generation > old_locked.selector_target_generation &&
            (first_replacement.selector_target_changed ||
             switched.selector_target_changed);

        vision_native::DetectionBatch occluded;
        occluded.frame_width = 640;
        occluded.frame_height = 512;
        occluded.frame_id = 104;
        occluded.captured_at_ns = replacement.captured_at_ns + 5'000'000ull;
        // This fixture supplies cue geometry externally, including a cue
        // inside the body. It has no directly sampled image appearance.
        occluded.has_external_cue = true;
        occluded.external_cue_x = 340.f;
        occluded.external_cue_y = 210.f;
        occluded.external_cue_score = .95f;
        auto frame = full_bgra_frame();
        paint_solid_magenta_bgra(frame, 340, 210, 3);
        const auto held = selector.select_with_frame(occluded, frame.view);
        metrics.held_after_replacement_y = held.target_y;
        metrics.generation_offset_reset = metrics.generation_changed &&
            held.has_target && held.aim_authority &&
            std::strcmp(held.target_source, "cue_hold") == 0 &&
            std::fabs(held.target_y - 256.0f) <= 1.0f;
    }

    {
        vision_native::VisionTargetSelector selector(640, 512);
        auto observed = single_target_batch(320.0f, 256.0f, 0.92f);
        observed.captured_at_ns = 2'000'000'000ull;
        observed.detections[0] = marked_detection_for_target(
            320.0f, 256.0f, 320.0f, 180.0f, 0.92f);
        auto initial = full_bgra_frame();
        paint_solid_magenta_bgra(initial, 320, 180, 3);
        selector.select_with_frame(observed, initial.view);
        const auto locked = selector.select_with_frame(observed, initial.view);

        vision_native::DetectionBatch occluded;
        occluded.frame_width = 640;
        occluded.frame_height = 512;
        occluded.captured_at_ns = 2'005'000'000ull;
        auto frame = full_bgra_frame();
        // This marker remains inside the bounded search window but would
        // reconstruct a target 40 px away from the observed person point.
        paint_solid_magenta_bgra(frame, 320, 140, 3);
        const auto wrong_hold = selector.select_with_frame(occluded, frame.view);
        metrics.wrong_reconstructed_y = wrong_hold.target_y;
        metrics.reconstructed_residual_rejected = locked.has_target &&
            !wrong_hold.has_target && !wrong_hold.aim_authority &&
            !wrong_hold.fire_authority;
    }

    {
        vision_native::VisionTargetSelector selector(640, 512);
        const auto observed = selector.select(single_target_batch(320.0f, 256.0f, 0.92f));
        const auto locked = selector.select(single_target_batch(320.0f, 256.0f, 0.92f));
        metrics.observed_single_target_preserved =
            observed.has_target && locked.has_target &&
            locked.has_selected_detection &&
            std::fabs(locked.target_x - 320.0f) <= 0.001f &&
            std::fabs(locked.target_y - 256.0f) <= 0.001f &&
            locked.aim_authority && locked.fire_authority;
    }

    {
        vision_native::VisionTargetSelector selector(640, 512);
        const auto initial = single_target_batch(260.0f, 256.0f, 0.92f);
        selector.select(initial);
        selector.select(initial);
        auto crossing = initial;
        crossing.detections[0] = detection_for_target(260.0f, 256.0f, 0.40f);
        crossing.detections.push_back(detection_for_target(336.0f, 256.0f, 0.92f));
        const auto first = selector.select(
            crossing, rightward_handover_intent(82));
        const auto second = selector.select(
            crossing, rightward_handover_intent(82));
        metrics.multi_target_intent_handoff_preserved =
            first.has_target && second.has_target &&
            std::fabs(second.target_x - 336.0f) <= 0.001f &&
            second.intent_applied;
    }

    {
        vision_native::VisionTargetSelector selector(640, 512);
        vision_native::DetectionBatch empty;
        empty.frame_width = 640;
        empty.frame_height = 512;
        empty.captured_at_ns = 3'000'000'000ull;
        auto frame = full_bgra_frame();
        paint_solid_magenta_bgra(frame, 320, 180, 3);
        const auto cue_only = selector.select_with_frame(empty, frame.view);
        metrics.cue_without_person_rejected =
            !cue_only.has_target && !cue_only.aim_authority &&
            !cue_only.fire_authority;
    }

    {
        vision_native::VisionTargetSelector selector(640, 512);
        auto observed = single_target_batch(320.0f, 256.0f, 0.92f);
        observed.captured_at_ns = 4'000'000'000ull;
        observed.detections[0] = marked_detection_for_target(
            320.0f, 256.0f, 320.0f, 180.0f, 0.92f);
        auto initial = full_bgra_frame();
        paint_solid_magenta_bgra(initial, 320, 180, 3);
        selector.select_with_frame(observed, initial.view);
        const auto locked = selector.select_with_frame(observed, initial.view);
        vision_native::DetectionBatch empty;
        empty.frame_width = 640;
        empty.frame_height = 512;
        empty.captured_at_ns = 4'005'000'000ull;
        auto frame = full_bgra_frame();
        paint_solid_magenta_bgra(frame, 320, 180, 3);
        const auto held = selector.select_with_frame(empty, frame.view);
        metrics.cue_hold_remained_aim_only = locked.has_target &&
            held.has_target && held.aim_authority &&
            !held.fire_authority && !held.auto_fire;
    }

    return metrics;
}

void write_cue_geometry_regression_report(
    const CueGeometryRegressionMetrics& metrics) {
    if (g_cue_geometry_regression_report_path.empty()) return;
    std::ofstream output(
        g_cue_geometry_regression_report_path,
        std::ios::out | std::ios::trunc);
    require_true(output.good(), "could not open cue geometry regression report");
    output << "{\n"
           << "  \"incident_id\": \"cue-geometry-identity-20260810\",\n"
           << "  \"generation_changed\": "
           << (metrics.generation_changed ? "true" : "false") << ",\n"
           << "  \"generation_offset_reset\": "
           << (metrics.generation_offset_reset ? "true" : "false") << ",\n"
           << "  \"reconstructed_residual_rejected\": "
           << (metrics.reconstructed_residual_rejected ? "true" : "false") << ",\n"
           << "  \"observed_single_target_preserved\": "
           << (metrics.observed_single_target_preserved ? "true" : "false") << ",\n"
           << "  \"multi_target_intent_handoff_preserved\": "
           << (metrics.multi_target_intent_handoff_preserved ? "true" : "false") << ",\n"
           << "  \"cue_without_person_rejected\": "
           << (metrics.cue_without_person_rejected ? "true" : "false") << ",\n"
           << "  \"cue_hold_remained_aim_only\": "
           << (metrics.cue_hold_remained_aim_only ? "true" : "false") << ",\n"
           << "  \"held_after_replacement_y\": "
           << metrics.held_after_replacement_y << ",\n"
           << "  \"wrong_reconstructed_y\": "
           << metrics.wrong_reconstructed_y << "\n"
           << "}\n";
}

void test_cue_geometry_identity_and_residual_regressions() {
    const auto metrics = measure_cue_geometry_regressions();
    write_cue_geometry_regression_report(metrics);
    require_true(metrics.generation_changed,
                 "cue geometry fixture did not reach a confirmed target generation change");
    require_true(metrics.generation_offset_reset,
                 "confirmed target replacement inherited the previous cue offset");
    require_true(metrics.reconstructed_residual_rejected,
                 "wrong cue reconstructed a target without passing a same-target residual gate");
    require_true(metrics.observed_single_target_preserved,
                 "reliable observed single-target geometry regressed");
    require_true(metrics.multi_target_intent_handoff_preserved,
                 "multi-target manual-intent handoff regressed");
    require_true(metrics.cue_without_person_rejected,
                 "cue-only pixels acquired independent target authority");
    require_true(metrics.cue_hold_remained_aim_only,
                 "same-generation cue continuation gained fire authority");
}


void test_selection_diagnostics_explain_rejected_boxes() {
    vision_native::VisionTargetSelector selector(640,512);
    vision_native::DetectionBatch batch;
    batch.frame_width=640; batch.frame_height=512;
    auto friendly=detection_for_target(320,256,.9f); friendly.is_friendly=true; friendly.color_classified=true;
    auto other=friendly; other.is_friendly=false; other.class_id=2;
    auto weak=detection_for_target(320,256,.01f);
    batch.detections={friendly,other,weak};
    const auto rejected=selector.select(batch);
    const auto& d=rejected.selection_diagnostics;
    require_true(!rejected.has_target && d.total==3 && d.count==3 && d.admitted==0,"all rejected candidates must be visible diagnostically");
    require_text(d.boxes[0].gate,"friendly_color","friendly rejection must identify its source gate");
    require_text(d.boxes[1].gate,"wrong_class","class rejection must not be confused with confidence");
    require_text(d.boxes[2].gate,"pickup_confidence","weak candidate must expose confidence rejection");
    batch.detections.assign(12,friendly);
    const auto crowded=selector.select(batch);
    require_true(crowded.selection_diagnostics.total==12 && crowded.selection_diagnostics.count==8,
        "diagnostic bounds must disclose truncation without changing selection");
}

}  // namespace

void register_target_selector_tests(native_test::Registry& registry) {
    registry.add_case("BaseVisionSelection", "chest_reference_continuous_through_pose_boundary", [] {
        vision_native::VisionTargetSelector selector(640,512,190,true,.2f,.65f);
        vision_native::DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;
        std::uint64_t generation=0;float previous_y=0,previous_top=0,previous_bottom=0;
        // The fixed left/top and jittering bottom represent one stationary
        // person's detector geometry, independent of the computed aim point.
        for(int frame=1;frame<=200;++frame) {
            vision_native::Detection d;d.x1=270;d.x2=370;d.y1=220;
            d.y2=220+(frame%2 ? 64.8f:65.2f);d.conf=.92f;d.color_classified=true;
            batch.detections={d};batch.frame_id=frame;batch.captured_at_ns=1000000000ull+frame*10000000ull;
            const auto selected=selector.select(batch);
            if(!selected.has_target){require_true(frame<=2,"geometry jitter interrupted selected target");continue;}
            if(generation) {
                require_true(selected.selector_target_generation==generation,"geometry jitter changed identity");
                require_true(std::fabs(selected.target_y-previous_y)<.5f,"0.4px box jitter jumps chest reference");
                require_true(std::fabs(selected.aim_region_y1-previous_top)<.5f &&
                    std::fabs(selected.aim_region_y2-previous_bottom)<.5f,"geometry jitter jumps aim region");
            }
            generation=selected.selector_target_generation;previous_y=selected.target_y;
            previous_top=selected.aim_region_y1;previous_bottom=selected.aim_region_y2;
        }
        require_true(generation!=0,"boundary fixture never acquired a target");
    });
    registry.add_case("BaseVisionSelection", "selection_diagnostics_rejected_boxes", test_selection_diagnostics_explain_rejected_boxes);
    registry.add_case("BaseVisionSelection", "cue_appearance_randomized_current_frame", test_cue_appearance_randomized_current_frame_tracking);
    registry.add_case("BaseVisionSelection", "cue_image_identity_not_nearest_color", test_cue_identity_matches_image_instead_of_nearest_color);
    registry.add_case("BaseVisionSelection", "cue_readback_with_unrelated_detection", test_cue_readback_includes_active_search_with_unrelated_detection);
    registry.add_case("BaseVisionSelection", "motion_anchor_person_support", test_motion_anchor_cannot_retain_background_outside_person);
    registry.add_case("BaseVisionSelection", "weak_box_geometry_uses_current_correspondence", test_weak_box_cannot_reconstruct_chest_over_tracked_pixels);
    registry.add_context_case("BaseVisionSelection", "cue_geometry_identity_and_residual_regressions", [](const native_test::TestContext& context) {
        if (g_cue_geometry_regression_report_path.empty()) {
            g_cue_geometry_regression_report_path = context.artifact_path("cue_geometry_regression.json").string();
        }
        test_cue_geometry_identity_and_residual_regressions();
    });
    registry.add_case("BaseVisionSelection", "intent_ranks_plausible_candidates", test_intent_direction_ranks_plausible_multi_target_candidates);
    registry.add_case("BaseVisionSelection", "gamepad_outward_transfer", test_gamepad_outward_transfer_uses_current_geometry);
    registry.add_case("BaseVisionSelection", "intent_prefers_lower_left_close_target", test_user_intent_prefers_lower_left_close_target_over_far_upper_right);
    registry.add_case("BaseVisionSelection", "crosshair_near_beats_physically_near_large", test_crosshair_near_target_beats_physically_near_large_target);
    registry.add_case("BaseVisionSelection", "selector_publishes_upper_body_region", test_selector_publishes_explicit_upper_body_aim_region);
    registry.add_case("BaseVisionSelection", "missing_old_target_releases_before_reacquisition", test_missing_old_target_releases_before_directional_reacquisition);
    registry.add_case("BaseVisionSelection", "unmarked_identity_survives_one_dropout", test_unmarked_identity_survives_one_detection_dropout_without_old_actuation);
    registry.add_case("BaseVisionSelection", "current_correction_cannot_vote_challenger", test_current_target_correction_cannot_vote_for_challenger);
    registry.add_case("BaseVisionSelection", "decisive_intent_switches_first_frame", test_decisive_intent_switches_on_first_fresh_frame);
    registry.add_case("BaseVisionSelection", "unaligned_intent_does_not_confirm_challenger", test_unaligned_intent_does_not_confirm_right_side_challenger);
    registry.add_case("BaseVisionSelection", "flat_target_retains_until_handover", test_flat_active_target_remains_aimable_until_explicit_handover);
    registry.add_case("BaseVisionSelection", "intent_does_not_grant_weak_fire_authority", test_intent_does_not_grant_fire_authority_to_weak_association);
    registry.add_case("BaseVisionSelection", "large_move_requires_fresh_acquisition_intent", test_large_single_target_move_requires_fresh_acquisition_intent);
    registry.add_case("BaseVisionSelection", "partial_color_origin_classifies_cue", test_partial_color_frame_origin_classifies_candidate_cue);
    registry.add_case("BaseVisionSelection", "cyan_friendly_is_hard_rejected", test_bgra_cyan_friendly_is_hard_rejected);
    registry.add_case("BaseVisionSelection", "friendly_switch_and_target_ratio", test_friendly_switch_and_configured_target_point);
    registry.add_case("BaseVisionSelection", "bright_pixels_and_nonperson_classes_do_not_acquire", test_bright_pixels_and_nonperson_classes_do_not_acquire);
    registry.add_case("BaseVisionSelection", "friendly_cannot_beat_magenta_enemy", test_bgra_cyan_friendly_cannot_beat_magenta_enemy);
    registry.add_case("BaseVisionSelection", "magenta_cue_assists_low_confidence_pickup", test_bgra_magenta_cue_assists_low_confidence_person_pickup);
    registry.add_case("BaseVisionSelection", "single_marked_enemy_has_no_second_frame_delay", test_single_marked_enemy_pickup_does_not_wait_for_a_second_frame);
    registry.add_case("BaseVisionSelection", "multiple_marked_enemies_require_confirmation", test_multiple_marked_enemies_still_require_confirmation);
    registry.add_case("BaseVisionSelection", "magenta_pixels_without_person_have_no_authority", test_magenta_pixels_without_person_never_create_authority);
    registry.add_case("BaseVisionSelection", "magenta_cue_hold_is_aim_only", test_magenta_cue_hold_is_aim_only);
    registry.add_case("BaseVisionSelection", "cue_only_breaks_body_patch_correspondence", test_cue_only_breaks_body_patch_correspondence);
    registry.add_case("BaseVisionSelection", "magenta_cue_tracks_visible_marker", test_magenta_cue_continuation_tracks_visible_marker_for_bounded_ads_hold);
    registry.add_case("BaseVisionSelection", "magenta_cue_uses_current_fast_marker", test_magenta_cue_continuation_uses_current_marker_after_fast_motion);
    registry.add_case("BaseVisionSelection", "magenta_cue_selects_nearest_component", test_magenta_cue_continuation_selects_nearest_component_not_color_average);
    registry.add_case("BaseVisionSelection", "magenta_cue_releases_when_evidence_stops", test_magenta_cue_continuation_releases_when_marker_evidence_stops);
    registry.add_case("BaseVisionSelection", "roi_miss_preserves_identity_without_old_coordinates", test_roi_miss_preserves_identity_without_old_coordinate_authority);
    registry.add_case("BaseVisionSelection", "color_region_clamps_edge_candidate", test_required_color_region_clamps_edge_candidate_to_screen);
    registry.add_case("BaseVisionSelection", "external_cue_does_not_request_full_frame", test_external_cue_continuation_does_not_request_full_color_frame);
    registry.add_case("BaseVisionSelection", "wide_low_candidate_full_authority", test_wide_low_no_cue_candidate_retains_full_authority);
    registry.add_case("BaseVisionSelection", "wide_low_candidate_observed_authority", test_wide_low_no_cue_candidate_retains_observed_authority);
    registry.add_case("BaseVisionSelection", "marker_history_does_not_veto_flat_person", test_enemy_marker_history_does_not_veto_current_flat_person);
    registry.add_case("BaseVisionSelection", "marker_loss_with_flat_body_remains_aimable", test_enemy_marker_loss_with_flat_body_remains_aimable);
    registry.add_case("BaseVisionSelection", "upright_without_marker_not_blanket_rejected", test_upright_candidate_without_prior_marker_is_not_blanket_rejected);
    registry.add_case("BaseVisionSelection", "selector_owns_size_scaled_pickup_gate", test_selector_owns_size_scaled_ads_pickup_gate);
    registry.add_case("BaseVisionSelection", "flat_person_after_dropout_aimable", test_flat_person_after_dropout_is_not_vetoed_by_marker_history);
    registry.add_case("BaseVisionSelection", "motion_anchor_tracks_person_not_box_edge", test_motion_anchor_ignores_box_edge_reconstruction_and_tracks_person);
    registry.add_case("BaseVisionSelection", "selector_generation_survives_observation_changes", test_selector_generation_survives_frame_local_observation_changes);
    registry.add_case("BaseVisionSelection", "replacement_bootstraps_motion_anchor", test_confirmed_frame_replacement_bootstraps_a_new_motion_anchor);
}
