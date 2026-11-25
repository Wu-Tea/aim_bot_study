#include "controller_native/incident_fixture_support.h"
#include "controller_native/manual_stick_translation.h"
#include "controller_native/output_composer.h"
#include "runtime_app/live_control_policy.h"
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <unordered_map>
using namespace controller_native;
int main(int argc, char **argv)
{
    if (argc != 5)
        return 2;
    std::unordered_map<uint64_t, pipeline_contract::SceneMotionX> motion;
    std::ifstream scenes(argv[4]);
    if (!scenes.is_open())
        return 2;
    uint64_t id;
    pipeline_contract::SceneMotionX scene;
    while (scenes >> id >> scene.previous_frame >> scene.scale_delta >> scene.cross_axis >> scene.translation)
        motion[id] = scene;
    const auto cfg = runtime_app::live_control_config(load_runtime_config(argv[1])).gamepad;
    std::ifstream f(argv[2]);
    std::ofstream out(argv[3]);
    if (!f || !out || !scenes.eof())
        return 2;
    out << "edge,ms,mode,error,rate,reserve,motion,camera,requested,final,manual,exit,used\n" << std::setprecision(9);
    int i, prev = -1, kind;
    uint64_t frame, gen, oid, marker, tick = 0, last_gen = 0;
    double t, edge, now = 10, cap;
    float l2, r2, rx, ry, lx, ly, ox, oy, x, y, w, h, cx, cy, score, mx, my;
    std::unique_ptr<NativeGamepadController> c;
    OutputComposer composer(cfg.output_transfer, controller_response_curve(cfg));
    while (f >> i >> t >> edge >> l2 >> r2 >> rx >> ry >> lx >> ly >> ox >> oy >> frame >> kind >> gen >> oid >> cap >>
           x >> y >> w >> h >> cx >> cy >> score >> marker >> mx >> my)
    {
        now = 10 + t;
        if (prev != i)
        {
            c = std::make_unique<NativeGamepadController>(cfg, &now);
            last_gen = 0;
            prev = i;
        }
        auto raw = incident_fixture::ads_input(rx, ry);
        raw.left_trigger = l2;
        raw.right_trigger = r2;
        raw.left_x = lx;
        raw.left_y = ly;
        c->begin_tick(raw, ++tick);
        if (frame)
        {
            incident_fixture::TargetSpec z;
            z.body_width = w;
            z.body_height = h;
            z.aim_height_ratio = .3f;
            z.observation_id = oid;
            z.selector_generation = gen;
            auto s = kind == 1   ? incident_fixture::observed_snapshot(z, frame, 10 + cap, x, y, last_gen != gen)
                     : kind == 2 ? incident_fixture::cue_snapshot(z, frame, 10 + cap, x, y)
                                 : incident_fixture::empty_snapshot(z, frame, 10 + cap);
            s.scene_motion = motion[frame];
            s.ready_time_seconds = now;
            s.motion_cue_id = marker;
            s.motion_cue_px = {mx, my};
            if (!s.candidates.empty())
            {
                auto &a = s.candidates[0];
                a.has_motion_anchor = score > 0;
                a.motion_anchor_px = {cx, cy};
                a.motion_anchor_score = score;
            }
            last_gen = gen;
            c->submit_vision_snapshot(s);
        }
        auto fr = c->resolve_control_frame();
        if (composer.compose(fr) != OutputComposeStatus::Ok)
            return 3;
        auto emitted = *composer.finalized_output();
        c->observe_composed_output(emitted);
        // Compare candidate proposals under the same recorded camera history.
        // Feeding back the candidate here would simulate motion absent from the video.
        emitted.right_x = ox;
        emitted.right_y = oy;
        c->observe_delivered_output(emitted, true, now);
        auto &p = c->last_target_plan();
        auto &v = c->last_output_components();
        out << i << ',' << (t - edge) * 1000 << ',' << int(p.mode) << ',' << p.error_px.x << ','
            << p.error_rate_px_per_sec.x << ',' << p.position_stopping_reserve_px.x << ','
            << p.bodylock_target_motion_px_per_sec.x << ',' << p.bodylock_aligned_delivered_stick.x << ','
            << v.requested_assist_stick.x << ',' << composer.finalized_output()->right_x << ',' << rx << ','
            << p.manual_exit_requested << ',' << v.scene_motion_x_used << '\n';
    }
    return !f.eof() || !out.good();
}
