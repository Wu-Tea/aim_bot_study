#pragma once
#include <algorithm>
#include <cmath>

namespace vision_native {
enum class LocalizationOwner { None, Person, Cue };
struct PersonCueEvidence {
    bool person_fresh=false;
    bool person_observed=false;
    bool person_geometry_coherent=false;
    float person_confidence=0;
    bool cue_fresh=false;
    bool cue_has_reference=false;
    float cue_confidence=0;
};
struct LocalizationWeights {
    float person=0, cue=0;
    LocalizationOwner owner=LocalizationOwner::None;
};
// Evidence priority, not output force or a probability. A current admitted
// coherent person occupies the upper band; cue support cannot outvote it.
// Confidence in the person class does not establish anatomical completeness.
inline LocalizationWeights weigh_person_cue(const PersonCueEvidence& evidence) noexcept {
    const auto confidence=[](float value) {
        return std::isfinite(value) ? std::clamp(value,0.f,1.f) : 0.f;
    };
    LocalizationWeights weights;
    if(evidence.person_fresh && evidence.person_geometry_coherent) {
        const float score=confidence(evidence.person_confidence);
        if(score>0) weights.person=evidence.person_observed ? .75f+.25f*score : .25f*score;
    }
    if(evidence.cue_fresh && evidence.cue_has_reference)
        weights.cue=.5f*confidence(evidence.cue_confidence);
    if(weights.person>0 && weights.person>=weights.cue) weights.owner=LocalizationOwner::Person;
    else if(weights.cue>0) weights.owner=LocalizationOwner::Cue;
    return weights;
}
}
