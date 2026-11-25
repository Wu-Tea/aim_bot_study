#include "vision_native/target_selector.h"
#include <fcntl.h>
#include <fstream>
#include <io.h>
#include <iostream>
using namespace vision_native;
int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    std::ifstream f(argv[1]);
    if (!f)
        return 2;
    _setmode(_fileno(stdin), _O_BINARY);
    VisionTargetSelector selector(640, 512, 150, true, .3f, std::stof(argv[2]));
    selector.set_cue_identity_enabled(true);
    std::vector<uint8_t> pixels(640 * 512 * 4);
    VisionTargetSelector::ColorFrameView view{pixels.data(), 640, 512, 640 * 4, 0, 0, 640, 512, PixelFormat::BGRA8};
    uint64_t id, ns;
    int n;
    std::cout << "frame,source,x,y,score,generation,selected,reason,admitted,changed\n";
    while (f >> id >> ns >> n)
    {
        if (!std::cin.read(reinterpret_cast<char *>(pixels.data()), pixels.size()))
            return 3;
        DetectionBatch b;
        b.frame_width = 640;
        b.frame_height = 512;
        b.frame_id = id;
        b.captured_at_ns = ns;
        for (int j = 0; j < n; ++j)
        {
            Detection d;
            if (!(f >> d.x1 >> d.y1 >> d.x2 >> d.y2 >> d.conf >> d.class_id))
                return 3;
            b.detections.push_back(d);
        }
        auto r = selector.select_with_frame(b, view);
        std::cout << id << ',' << r.target_source << ',' << r.target_x << ',' << r.target_y << ','
                  << (r.has_selected_detection ? r.detections[r.selected_detection_index].motion_anchor_score : 0)
                  << ',' << r.selector_target_generation << ',' << r.selection_diagnostics.selected_index << ','
                  << r.selection_diagnostics.transition_reason << ',' << r.selection_diagnostics.admitted << ','
                  << r.selector_target_changed << '\n';
    }
    return f.eof() && std::cout.good() ? 0 : 3;
}
