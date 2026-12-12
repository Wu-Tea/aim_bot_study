#pragma once

#include "pipeline_contract/user_aim_intent.h"

#include <cstdint>
#include <limits>
#include <optional>

namespace vision_native {
inline constexpr float kSelectorIntentMinStrength=.05f;

struct TargetRect { float left=0, top=0, right=0, bottom=0; };
struct TargetCandidate {
    bool has_source_detection = false;
    std::uint32_t source_detection_index = 0;
    float target_x=0, target_y=0, conf=0, color_bonus=0;
    bool has_cue = false;
    float cue_x=0, cue_y=0, cue_score=0;
    TargetRect body_box, aim_region, fire_zone;
    bool has_body_geometry = true;
    const char* source = "observed";
};
struct ScoredTargetCandidate {
    TargetCandidate candidate;
    float score = 0;
    bool has_tracking_distance = false;
    float tracking_distance = 0;
    bool intent_applied = false;
    const char* intent_decision = "none";
    float intent_score = 0;
};

enum class TargetDecisionAction : unsigned char { None, Acquire, Keep, Switch, Release };
enum class TargetDecisionReason : unsigned char {
    NotEvaluated, NoEligibleCandidate, WeakContinuation, ProximityRanking,
    TrackingContinuity, ManualTransfer, AmbiguousAssociation, NewAcquisition,
    SameIdentity, CurrentTargetCorrection, UnalignedChallenger, MissingCurrentTarget,
    ExecutionContinuity, ManualDirectionUnavailable
};
const char* target_decision_action_name(TargetDecisionAction action) noexcept;
const char* target_decision_reason_name(TargetDecisionReason reason) noexcept;

struct TargetDecisionContext {
    float center_x=0, center_y=0, proximity_margin=0;
    bool has_identity=false, predict_association=false;
    // Borrow the selector's existing identity geometry for this decision only.
    // Missing current pixels never turn this into a selectable observation.
    const TargetCandidate* retained_target=nullptr;
    // Existing association prediction for this capture, never stored as identity.
    common_native::Vec2f association_motion_px{};
    // A frame-local copy, not another intent tracker.
    pipeline_contract::UserAimIntent intent{};
    // Validated by the selector against its generation and capture clock.
    bool executing = false;
    float tracking_radius = 0;
};
struct TargetCandidateEvidence {
    bool active_match=false, within_pickup=false;
    // Supplied by the selector's existing identity association, not re-estimated.
    float association_distance=0;
};
struct TargetRankingDecision {
    std::optional<ScoredTargetCandidate> chosen, active;
    bool single_eligible_candidate=false;
    TargetDecisionReason reason=TargetDecisionReason::NoEligibleCandidate;
};
struct TargetTransitionDecision {
    TargetDecisionAction action=TargetDecisionAction::None;
    TargetDecisionReason reason=TargetDecisionReason::NotEvaluated;
};

// Frame-local policy. O(N) candidate evaluation, fixed storage, no timers,
// allocation, output forces, identity history or diagnostic-buffer dependency.
// Eligibility/association are facts owned by Vision; this class owns selection.
class TargetDecisionPolicy {
public:
    explicit TargetDecisionPolicy(TargetDecisionContext context) noexcept : context_(context) {}
    void consider(const ScoredTargetCandidate& candidate, TargetCandidateEvidence evidence) noexcept;
    bool has_active_match() const noexcept { return active_.has_value(); }
    void use_weak_active(const ScoredTargetCandidate& candidate) noexcept;
    TargetRankingDecision rank() const noexcept;
    TargetTransitionDecision transition(const TargetCandidate& active, bool has_active,
        bool chosen_matches_active, bool chosen_has_intent) const noexcept;
    static bool outward_transfer(const TargetCandidate& active, float center_x, float center_y,
        const pipeline_contract::UserAimIntent* intent) noexcept;
private:
    bool prefer(const std::optional<ScoredTargetCandidate>& current,
        const ScoredTargetCandidate& challenger) const noexcept;
    float point_distance(const TargetCandidate& candidate) const noexcept;
    bool explicit_handover() const noexcept;
    bool manual_choice_allowed(const TargetCandidate* active) const noexcept;
    TargetDecisionContext context_;
    std::optional<ScoredTargetCandidate> best_, tracked_, alternative_, active_, executing_;
    float execution_distance_=std::numeric_limits<float>::max();
    std::size_t eligible_count_=0;
    float active_distance_=0, second_active_distance_=std::numeric_limits<float>::max();
};
} // namespace vision_native
