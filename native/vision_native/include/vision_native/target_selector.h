#pragma once

#include "pipeline_contract/target_snapshot.h"
#include "vision_native/types.h"
#include "vision_native/cue_identity.h"
#include "vision_native/selection_state_machine.h"
#include "vision_native/target_decision_policy.h"

#include <cstdint>
#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace vision_native {

class VisionTargetSelector {
public:
    struct FrameRegion {
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
    };

    struct ColorFrameView {
        const uint8_t* data = nullptr;
        int width = 0;
        int height = 0;
        int row_pitch = 0;
        int origin_x = 0;
        int origin_y = 0;
        int frame_width = 0;
        int frame_height = 0;
        PixelFormat format = PixelFormat::RGB8;
    };

    VisionTargetSelector(
        int frame_width,
        int frame_height,
        float pickup_base_radius_px = 150.0f,
        bool friendly_filter_enabled = true,
        float target_height_ratio = 0.40f,
        float target_wide_low_height_ratio = 0.65f);

    void reset();
    // Startup only; changing palette invalidates color templates and cue identity.
    void set_marker_palette(const pipeline_contract::MarkerPalette& palette) {
        reset(); marker_palette_ = palette; cue_detector_.set_enemy_color(palette.enemy);
    }
    // Set before the worker starts. COD dev uses independent person acquisition
    // plus cue/body association and same-identity cue motion continuation.
    void set_cue_identity_enabled(bool enabled) { reset(); cue_identity_enabled_ = enabled; }
    // Independent of the selection implementation and friendly filtering.
    void set_enemy_cue_enabled(bool enabled) { reset(); enemy_cue_enabled_ = enabled; }
    void set_cue_pickup_offset_y(float pixels);
    // Vision worker only, between frames. Does not create a new identity.
    void set_detection_policy(bool friendly, float height, float wide_height);
    VisionResult select(const DetectionBatch& batch);
    VisionResult select(
        const DetectionBatch& batch,
        const pipeline_contract::UserAimIntent& intent);
    VisionResult select_with_frame(const DetectionBatch& batch, const ColorFrameView& frame);
    VisionResult select_with_frame(
        const DetectionBatch& batch,
        const ColorFrameView& frame,
        const pipeline_contract::UserAimIntent& intent);
    bool wants_color_frame() const;
    bool requires_full_color_frame() const { return cue_identity_enabled_; }
    std::optional<FrameRegion> required_color_region(const DetectionBatch& batch) const;

    using Rect = TargetRect;
    using Candidate = TargetCandidate;
    using ScoredCandidate = ScoredTargetCandidate;

    struct TargetState {
        Candidate candidate;
        float score = 0.0f;
        bool range_transfer = false;
        std::uint64_t directed_pickup_epoch = 0;
        std::uint64_t directed_sample_ns = 0;
        bool intent_applied = false;
        const char* intent_decision = "none";
        float intent_score = 0.0f;
    };

private:
    VisionResult select_cue_identity(const DetectionBatch& batch, const ColorFrameView* frame,
        const pipeline_contract::UserAimIntent* intent);
    const CueObservation* embedded_marker(const Candidate& candidate, const Detection& person,
        const std::vector<Detection>& people, const std::vector<CueObservation>& cues,
        const ColorFrameView* frame);
    bool cue_identity_enabled_ = false;
    bool enemy_cue_enabled_ = true;
    CueDetector cue_detector_;
    mutable CueDetector friendly_boundary_detector_;
    std::vector<CueSearchRegion> cue_search_regions_;
    CueIdentity cue_identity_;
    std::uint64_t last_cue_frame_ns_ = 0;
    std::uint64_t last_identity_evidence_ns_ = 0;
    struct CueBodyReference {
        TargetState target;
        CueObservation cue;
        std::uint64_t generation = 0;
        // Scale-free extent model, retained across accepted refreshes. Learning
        // it again from each box would ratchet a gradual truncation into anatomy.
        float calibrated_aspect = 0;
        Rect calibrated_box;
        CueObservation calibrated_cue;
        std::uint64_t last_person_ns = 0;
        bool simultaneous_pair = true;
        // Anatomical displacement is calibrated separately from the latest
        // person/cue correspondence used to search after a marker gap.
        std::pair<float,float> aim_offset{};
        std::pair<float,float> aim_reference_size{};
    };
    std::pair<float,float> cue_reference_translation(const CueBodyReference& reference) const;
    std::optional<CueBodyReference> cue_body_reference_;
    // Recent image evidence awaiting its first marker, not an output hold.
    // A later unique cue may establish an aim-only provisional reference;
    // the first simultaneous person/cue observation replaces that estimate.
    struct RecentPerson {
        Detection detection;
        std::uint64_t captured_at_ns=0,generation=0;
        bool confirmed=false;
        float velocity_x=0,velocity_y=0;
    };
    std::optional<RecentPerson> recent_person_;
    void remember_person(const Detection& detection,std::uint64_t captured_at_ns,bool confirmed);
    // The existing texture correspondence can translate trusted anatomy when
    // the current detector box is weak. Reacquiring a template clears it.
    struct MotionBodyReference {
        TargetState target;
        float x=0,y=0;
        std::uint64_t generation=0;
    };
    std::optional<MotionBodyReference> motion_body_reference_;
    void apply_motion_body_reference(VisionResult& result,const Detection& detection);
    std::optional<float> refine_cue_hold_lateral_x(
        const ColorFrameView* frame,
        float nominal_x,
        float nominal_y,
        float body_width) const;
    pipeline_contract::MarkerPalette marker_palette_{};
    bool friendly_filter_enabled_ = true;
    float target_height_ratio_ = 0.40f;
    float target_wide_low_height_ratio_ = 0.65f;
    float cue_pickup_offset_y_px_ = 40.0f;
    DetectionBatch apply_detection_policy(const DetectionBatch& batch) const;
    VisionResult empty_result(float boxes_seen) const;
    VisionResult result_from_target(const TargetState& target, float boxes_seen) const;
    VisionResult select_impl(
        const DetectionBatch& batch,
        const ColorFrameView* frame,
        const pipeline_contract::UserAimIntent* intent);
    VisionResult select_impl_core(
        const DetectionBatch& batch,
        const ColorFrameView* frame,
        const pipeline_contract::UserAimIntent* intent);
    mutable pipeline_contract::SelectionDiagnostics diagnostics_{};

    Rect to_rect(const Detection& detection) const;
    std::pair<float, float> target_point(const Rect& box) const;
    Rect fallback_aim_region(const Rect& box) const;
    Rect fire_zone(const Rect& box) const;
    DetectionBatch annotate_colors(const DetectionBatch& batch, const ColorFrameView& frame) const;
    void update_selected_motion_anchor(
        Detection& detection,
        const ColorFrameView& frame);
    void update_selected_cue_template(
        const Detection& detection,
        const ColorFrameView& frame);
    void reset_motion_anchor();
    void clear_tracking_state();
    void clear_auto_fire_state();
    bool is_crosshair_inside_zone(const Rect& zone) const;
    bool update_auto_fire(const TargetState* target);

    bool passes_geometry_gate(float box_w, float box_h, bool tracking_candidate) const;

    std::optional<Candidate> build_candidate(
        const Detection& detection,
        std::uint32_t source_detection_index,
        const std::optional<std::pair<float, float>>& last_target_center) const;
    std::optional<Candidate> build_weak_association_candidate(
        const Detection& detection,
        std::uint32_t source_detection_index) const;
    void build_candidates(
        const DetectionBatch& batch,
        const std::optional<std::pair<float, float>>& last_target_center);
    std::optional<TargetState> select_weak_association(const DetectionBatch& batch) const;

    float crosshair_distance(float x, float y) const;
    bool candidate_within_pickup_envelope(const Candidate& candidate) const;
    std::optional<float> tracking_distance(
        float x,
        float y,
        const std::optional<std::pair<float, float>>& last_target_center) const;
    float tracking_bonus_for_distance(const std::optional<float>& tracking_distance) const;
    TargetDecisionContext decision_context(const pipeline_contract::UserAimIntent* intent) const;
    ScoredCandidate score_candidate(
        const Candidate& candidate,
        const std::optional<std::pair<float, float>>& last_target_center,
        const pipeline_contract::UserAimIntent* intent) const;
    TargetState target_from_candidate(const Candidate& candidate, float score) const;
    TargetState target_from_scored_candidate(const ScoredCandidate& scored) const;

    bool boxes_match(const Rect& lhs, const Rect& rhs) const;
    bool targets_match(const TargetState& lhs, const TargetState& rhs) const;
    bool active_target_matches_candidate(const Candidate& candidate) const;
    bool candidate_has_enemy_evidence(const Candidate& candidate) const;
    std::optional<TargetState> confirm_pickup(
        const TargetState& target,
        bool allow_single_frame_pickup);
    void clear_pending();
    std::optional<TargetState> commit_target(
        const TargetState& target,
        bool allow_single_frame_pickup);

    std::optional<TargetState> admit_cue_candidate(
        const Candidate& candidate, const pipeline_contract::UserAimIntent* intent) const;
    struct CandidateSelection {
        std::optional<TargetState> first, second;
        bool single_eligible_candidate = false;
    };
    CandidateSelection select_candidate_targets(
        const std::vector<Candidate>& candidates,
        const std::optional<std::pair<float, float>>& last_target_center,
        const pipeline_contract::UserAimIntent* intent,
        const DetectionBatch& batch);
    void attach_selection_candidates(VisionResult& result, std::vector<Detection> detections) const;

    std::optional<TargetState> resolve_active_target_transition(
        const TargetState& chosen_target,
        const std::optional<TargetState>& active_match_target,
        const pipeline_contract::UserAimIntent* intent);
    std::optional<TargetState> try_external_cue_hold(const DetectionBatch& batch);
    std::optional<TargetState> try_cue_hold(
        const ColorFrameView& frame,
        std::uint64_t observation_ns);
    bool cue_hold_is_active(std::uint64_t observation_ns) const;
    std::optional<FrameRegion> cue_hold_search_region(
        std::uint64_t observation_ns) const;
    bool cue_reconstructed_target_is_reasonable(
        float target_x,
        float target_y) const;
    void update_cue_tracking(
        const TargetState& target,
        std::uint64_t observation_ns);
    void clear_cue_tracking();
    VisionResult finalize_selected_target(
        const TargetState& chosen_target,
        float boxes_seen,
        bool single_credible_candidate,
        std::uint64_t observation_ns);

    std::optional<TargetState> pointed_candidate_;
    std::uint64_t pointed_capture_ns_ = 0;
    std::uint64_t range_generation_ = 0;
    std::uint64_t directed_pickup_epoch_ = 0;
    bool gesture_spent_ = false;
    float frame_width_ = 0.0f;
    float frame_height_ = 0.0f;
    float screen_center_x_ = 0.0f;
    float screen_center_y_ = 0.0f;
    float tracking_radius_ = 0.0f;
    float pickup_confirm_radius_ = 0.0f;
    float pickup_base_radius_px_ = 150.0f;
    float crosshair_priority_margin_ = 0.0f;
    float max_area_limit_ = 0.0f;

    // Identity is owned by this selector's existing association and switch
    // confirmation rules. It is deliberately independent of frame-local
    // detection/observation ids.
    SelectionStateMachine<TargetState> selection_;

    std::optional<std::pair<float, float>> last_target_center_;
    // Association-only motion evidence; selection_ remains the identity owner.
    std::pair<float,float> association_center_{}, association_velocity_{};
    std::uint64_t association_ns_=0, association_generation_=0, selection_frame_ns_=0;
    bool association_velocity_valid_=false;
    mutable bool association_ambiguous_=false;
    bool active_generation_had_enemy_evidence_ = false;
    // A short detector miss may hide I, but it must not destroy I and promote
    // a neighbour on the following frame. This is identity-only memory: while
    // missing, Vision still publishes no target and no actuation authority.
    std::optional<std::pair<float, float>> last_cue_point_;
    // Direct person+cue evidence owns this reference. Continuation never
    // teaches itself a replacement appearance from its predicted output.
    std::array<std::int8_t, 256> cue_template_{};
    bool has_cue_template_ = false;
    std::optional<std::pair<float, float>> last_target_offset_from_cue_;
    std::uint64_t cue_tracking_generation_ = 0;
    std::uint64_t last_direct_cue_observation_ns_ = 0;
    std::uint64_t last_cue_observation_ns_ = 0;
    int cue_hold_frames_ = 0;
    bool auto_fire_holding_ = false;
    int auto_fire_miss_frames_ = 0;
    std::vector<Candidate> candidate_scratch_;
    static constexpr int kMotionTemplateWidth = 10;
    static constexpr int kMotionTemplateHeight = 10;
    static constexpr int kMotionTemplateSamples =
        kMotionTemplateWidth * kMotionTemplateHeight;
    std::array<float, kMotionTemplateSamples> motion_template_{};
    Rect motion_template_box_{};
    float motion_anchor_x_ = 0.0f;
    float motion_anchor_y_ = 0.0f;
    int motion_template_spacing_ = 1;
    int motion_anchor_misses_ = 0;
    bool has_motion_template_ = false;
};

} // namespace vision_native
