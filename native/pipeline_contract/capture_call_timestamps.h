#pragma once

#include <cstdint>

namespace pipeline_contract {

// Host steady-clock boundaries. A zero pair means the API was not called.
struct CaptureCallTimestamps {
    std::uint64_t copy_begin_ns = 0;
    std::uint64_t copy_return_ns = 0;
    std::uint64_t flush_return_ns = 0;
    std::uint64_t release_begin_ns = 0;
    std::uint64_t release_return_ns = 0;
};

} // namespace pipeline_contract
