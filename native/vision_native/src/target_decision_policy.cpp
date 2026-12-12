#include "vision_native/target_decision_policy.h"
#include <algorithm>
#include <cmath>

namespace vision_native {
namespace {
// Existing selector values, consolidated here without new tuning parameters.
constexpr float kTrackingSwitchMargin=80.f, kMinScore=-50000.f;
constexpr float kCapturedRadius=24.f, kActiveIntentRatio=.75f;
}
const char* target_decision_action_name(TargetDecisionAction action) noexcept {
    switch(action) {
    case TargetDecisionAction::None: return "none";
    case TargetDecisionAction::Acquire: return "acquire";
    case TargetDecisionAction::Keep: return "keep";
    case TargetDecisionAction::Switch: return "switch";
    case TargetDecisionAction::Release: return "release";
    }
    return "none";
}
const char* target_decision_reason_name(TargetDecisionReason reason) noexcept {
    switch(reason) {
    case TargetDecisionReason::NotEvaluated: return "not_evaluated";
    case TargetDecisionReason::NoEligibleCandidate: return "no_eligible_candidate";
    case TargetDecisionReason::WeakContinuation: return "weak_continuation";
    case TargetDecisionReason::ProximityRanking: return "proximity_ranking";
    case TargetDecisionReason::TrackingContinuity: return "tracking_continuity";
    case TargetDecisionReason::ManualTransfer: return "manual_transfer";
    case TargetDecisionReason::AmbiguousAssociation: return "ambiguous_association";
    case TargetDecisionReason::NewAcquisition: return "new_acquisition";
    case TargetDecisionReason::SameIdentity: return "same_identity";
    case TargetDecisionReason::CurrentTargetCorrection: return "current_target_correction";
    case TargetDecisionReason::UnalignedChallenger: return "unaligned_challenger";
    case TargetDecisionReason::MissingCurrentTarget: return "missing_current_target";
    case TargetDecisionReason::ExecutionContinuity: return "execution_continuity";
    case TargetDecisionReason::ManualDirectionUnavailable: return "manual_direction_unavailable";
    }
    return "not_evaluated";
}
float TargetDecisionPolicy::point_distance(const TargetCandidate& candidate) const noexcept {
    return std::hypot(candidate.target_x-context_.center_x,candidate.target_y-context_.center_y);
}
bool TargetDecisionPolicy::prefer(const std::optional<ScoredTargetCandidate>& current,
    const ScoredTargetCandidate& challenger) const noexcept {
    if(!current) return true;
    const auto region_distance=[this](const TargetCandidate& c) {
        return std::hypot(std::clamp(context_.center_x,c.aim_region.left,c.aim_region.right)-context_.center_x,
            std::clamp(context_.center_y,c.aim_region.top,c.aim_region.bottom)-context_.center_y);
    };
    const float a=region_distance(current->candidate), b=region_distance(challenger.candidate);
    if(b<a-context_.proximity_margin) return true;
    if(a<b-context_.proximity_margin) return false;
    const float pa=point_distance(current->candidate), pb=point_distance(challenger.candidate);
    if(pb<pa-context_.proximity_margin) return true;
    if(pa<pb-context_.proximity_margin) return false;
    return challenger.score>current->score;
}
bool TargetDecisionPolicy::explicit_handover() const noexcept {
    const auto& i=context_.intent;
    return i.valid && i.aiming && i.purpose==pipeline_contract::UserAimIntentPurpose::HandoverTarget;
}
bool TargetDecisionPolicy::manual_choice_allowed(const TargetCandidate* active) const noexcept {
    const auto& i=context_.intent;
    if(!i.valid || !i.aiming || i.strength<kSelectorIntentMinStrength || (!i.has_direction && !i.has_point)) return false;
    if(explicit_handover()) return true;
    if(!active && (!context_.has_identity || !i.independent_axes))
        return i.independent_axes || i.purpose!=pipeline_contract::UserAimIntentPurpose::CorrectCurrentTarget;
    if(active) return outward_transfer(*active,context_.center_x,context_.center_y,&i);
    // Identity retention does not freeze its departure geometry. Express the
    // reticle in the last observation's coordinates using the existing motion
    // estimate; current observations above always own their actual geometry.
    const auto& motion=context_.association_motion_px;
    return context_.retained_target && outward_transfer(*context_.retained_target,
        context_.center_x-motion.x,context_.center_y-motion.y,&i);
}
bool TargetDecisionPolicy::outward_transfer(const TargetCandidate& active,float cx,float cy,
    const pipeline_contract::UserAimIntent* intent) noexcept {
    if(!intent || !intent->independent_axes || !intent->valid || !intent->aiming ||
        !intent->has_direction || intent->strength<kSelectorIntentMinStrength) return false;
    const auto& r=active.aim_region;
    return (cx-std::clamp(cx,r.left,r.right))*intent->direction.x +
        (cy-std::clamp(cy,r.top,r.bottom))*intent->direction.y>0.f;
}
void TargetDecisionPolicy::consider(const ScoredTargetCandidate& scored,TargetCandidateEvidence evidence) noexcept {
    // Outside-range alternatives can release manual friction downstream;
    // they never acquire AI ownership through this ranking policy.
    if(!evidence.active_match && !evidence.within_pickup) return;
    ++eligible_count_;
    if(prefer(best_,scored)) best_=scored;
    if(context_.executing) {
        const auto& point=context_.intent.execution.source_point_px;
        const float distance=std::hypot(scored.candidate.target_x-point.x,scored.candidate.target_y-point.y);
        if(distance<context_.tracking_radius && (distance<execution_distance_ ||
            (distance==execution_distance_ && prefer(executing_,scored)))) {
            executing_=scored;execution_distance_=distance;
        }
    }
    if(scored.has_tracking_distance && (!tracked_ || scored.tracking_distance<tracked_->tracking_distance ||
        (std::fabs(scored.tracking_distance-tracked_->tracking_distance)<.001f && scored.score>tracked_->score)))
        tracked_=scored;
    if(!evidence.active_match && scored.intent_applied && scored.intent_score>0.f &&
        (!alternative_ || scored.intent_score>alternative_->intent_score ||
         (std::fabs(scored.intent_score-alternative_->intent_score)<.001f && prefer(alternative_,scored))))
        alternative_=scored;
    if(!evidence.active_match) return;
    const bool different_box=active_ && (scored.candidate.body_box.left!=active_->candidate.body_box.left ||
        scored.candidate.body_box.top!=active_->candidate.body_box.top);
    if(!active_ || evidence.association_distance<active_distance_ ||
        (std::fabs(evidence.association_distance-active_distance_)<.001f && scored.score>active_->score)) {
        if(different_box) second_active_distance_=std::min(second_active_distance_,active_distance_);
        active_=scored; active_distance_=evidence.association_distance;
    } else if(different_box) second_active_distance_=std::min(second_active_distance_,evidence.association_distance);
}
void TargetDecisionPolicy::use_weak_active(const ScoredTargetCandidate& candidate) noexcept {
    if(!active_) {active_=candidate; active_distance_=0;}
}
TargetRankingDecision TargetDecisionPolicy::rank() const noexcept {
    if(!best_ || best_->score<=kMinScore)
        return {active_,active_,false,active_?TargetDecisionReason::WeakContinuation:TargetDecisionReason::NoEligibleCandidate};
    auto chosen=best_;
    auto reason=TargetDecisionReason::ProximityRanking;
    if(!context_.has_identity && tracked_ &&
        (chosen->candidate.target_x!=tracked_->candidate.target_x || chosen->candidate.target_y!=tracked_->candidate.target_y) &&
        chosen->score<tracked_->score+kTrackingSwitchMargin) {
        chosen=tracked_; reason=TargetDecisionReason::TrackingContinuity;
    }
    if(!context_.has_identity && executing_) {
        chosen=executing_;reason=TargetDecisionReason::ExecutionContinuity;
    }
    // Reacquisition is part of the same manual transfer. A one-frame loss of
    // the aligned person cannot grant a new lock to the opposite person.
    if(!active_ && context_.intent.independent_axes && context_.intent.has_direction &&
        manual_choice_allowed(nullptr) && !alternative_ &&
        (chosen->candidate.target_x-context_.center_x)*context_.intent.direction.x+
        (chosen->candidate.target_y-context_.center_y)*context_.intent.direction.y<0)
        return {{},{},false,TargetDecisionReason::ManualDirectionUnavailable};
    if(manual_choice_allowed(active_ ? &active_->candidate : nullptr) && alternative_) {
        const float active_intent=active_ && active_->intent_applied?active_->intent_score:0.f;
        if(!active_ || point_distance(active_->candidate)<=kCapturedRadius || active_intent<=alternative_->intent_score*kActiveIntentRatio) {
            chosen=alternative_; reason=TargetDecisionReason::ManualTransfer;
        }
    }
    // Ambiguous correspondence to A cannot veto a qualified departure to an
    // independent B. Without that replacement, keep the association safeguard.
    if(context_.predict_association && active_ && reason!=TargetDecisionReason::ManualTransfer &&
        std::fabs(second_active_distance_-active_distance_)<.001f)
        return {{},{},false,TargetDecisionReason::AmbiguousAssociation};
    return {chosen,active_,eligible_count_==1,reason};
}
TargetTransitionDecision TargetDecisionPolicy::transition(const TargetCandidate& active,bool has_active,
    bool chosen_matches_active,bool chosen_has_intent) const noexcept {
    if(!context_.has_identity) return {TargetDecisionAction::Acquire,TargetDecisionReason::NewAcquisition};
    if(has_active) {
        if(chosen_matches_active) return {TargetDecisionAction::Keep,TargetDecisionReason::SameIdentity};
        const bool allowed=manual_choice_allowed(&active);
        if(!allowed) return {TargetDecisionAction::Keep,TargetDecisionReason::CurrentTargetCorrection};
        if(!chosen_has_intent) return {TargetDecisionAction::Keep,TargetDecisionReason::UnalignedChallenger};
        return {TargetDecisionAction::Switch,TargetDecisionReason::ManualTransfer};
    }
    if(manual_choice_allowed(nullptr) && chosen_has_intent) return {TargetDecisionAction::Switch,TargetDecisionReason::ManualTransfer};
    return {TargetDecisionAction::Release,TargetDecisionReason::MissingCurrentTarget};
}
} // namespace vision_native
