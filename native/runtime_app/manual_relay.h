#pragma once

#include "controller_native/control_frame.h"
#include "controller_native/manual_output.h"
#include "controller_native/output_composer.h"
#include "runtime_timing.h"

#include <atomic>
#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

namespace runtime_app {

// One owner for physical reads and device writes. The algorithm may wait for
// a delivery receipt; this lane never waits for the algorithm. On a missed
// two-period delivery budget it sends fresh physical input, not cached AI.
class ManualRelay {
public:
    using Clock = std::chrono::steady_clock;
    struct Sample {
        controller_native::PhysicalGamepadState physical{};
        std::uint64_t sequence = 0;
        std::uint64_t scope_revision = 0;
        Clock::time_point read_at{};
    };
    struct Receipt {
        controller_native::VirtualGamepadUpdateResult output{};
        bool continuity_broken = false;
        std::uint64_t dequeued_ns = 0, device_begin_ns = 0, device_end_ns = 0;
        bool request_accepted = false, input_current = false, visual_fresh = false;
    };
    struct Delivery {
        controller_native::VirtualGamepadUpdateResult output;
        bool manual = false;
    };
    struct Deliveries {
        std::array<Delivery, 64> values;
        std::size_t count = 0;
        bool overflow = false;
    };
    // The device owner reports every write, including fallback passthrough.
    // A rejected proposal is not a failed device write. Overflow is genuinely
    // unknown camera work and is the only journal condition that loses history.
    Deliveries take_deliveries() {
        Deliveries result;
        std::lock_guard<std::mutex> lock(mutex_);
        result.count = deliveries_.count;
        result.overflow = deliveries_.overflow;
        std::copy_n(deliveries_.values.begin(), result.count, result.values.begin());
        deliveries_.count = 0;
        deliveries_.overflow = false;
        return result;
    }
    using Reader = std::function<controller_native::PhysicalGamepadState()>;
    using Writer = std::function<controller_native::VirtualGamepadUpdateResult(
        const controller_native::GamepadOutputState&)>;

    ManualRelay(Reader read, Writer write, int hz,
                const controller_native::GamepadRuntimeConfig& config,
                std::function<void()> close = {}, bool trace_timing = false)
        : read_(std::move(read)), write_(std::move(write)), config_(config),
          manual_composer_(controller_native::final_stick_transfer(config)),
          period_(std::chrono::nanoseconds(1'000'000'000ll / std::max(1, hz))),
          close_(std::move(close)), trace_timing_(trace_timing) {}
    ~ManualRelay() { stop(); }
    // Standalone translation owns both endpoints on the calling thread.
    // There is no algorithm worker or delivery journal in this mode.
    void translate_once(std::uint64_t sequence) {
        sample_.physical = read_();
        sample_.sequence = sequence;
        write_manual(sample_);
    }
    // Only the device owner changes the mapping. Acknowledge after installation
    // so a subsequent fallback cannot use the previous mapping.
    void reconfigure(const controller_native::GamepadRuntimeConfig& config) {
        auto next = std::make_unique<controller_native::GamepadRuntimeConfig>(config);
        if (!worker_.joinable()) {
            install_config(std::move(*next), sample_.physical);
            return;
        }
        std::unique_lock<std::mutex> lock(mutex_);
        pending_config_ = std::move(next);
        lock.unlock();
        wake_.notify();
        lock.lock();
        finished_.wait(lock, [&] { return !pending_config_ || failure_ || stop_; });
        if (failure_) std::rethrow_exception(failure_);
        if (pending_config_) throw std::runtime_error("manual relay stopped during reload");
    }
    void start() {
        worker_ = std::thread([this] { run(); });
        std::unique_lock<std::mutex> lock(mutex_);
        finished_.wait(lock, [&] { return sample_.sequence != 0 || failure_; });
        if (failure_) std::rethrow_exception(failure_);
    }
    void stop() noexcept {
        stop_.store(true);
        wake_.notify();
        finished_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    Sample latest() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (failure_) std::rethrow_exception(failure_);
        return sample_;
    }
    Sample wait_next(std::uint64_t after_sequence) {
        std::unique_lock<std::mutex> lock(mutex_);
        finished_.wait(lock, [&] { return sample_.sequence > after_sequence || failure_ || stop_; });
        if (failure_) std::rethrow_exception(failure_);
        return sample_;
    }
    std::uint64_t discontinuity_sequence() const noexcept {
        return discontinuity_sequence_.load(std::memory_order_acquire);
    }
    Receipt submit(const controller_native::GamepadOutputState& output,
                   const Sample& sample, double visual_deadline_seconds) {
        std::unique_lock<std::mutex> lock(mutex_);
        if (failure_) std::rethrow_exception(failure_);
        if (stop_) return {};
        const auto id = ++request_id_;
        pending_ = Pending{output, sample.sequence, id, visual_deadline_seconds};
        lock.unlock();
        wake_.notify();
        lock.lock();
        finished_.wait(lock, [&] { return completed_id_ == id || failure_ || stop_; });
        if (failure_) std::rethrow_exception(failure_);
        return completed_id_ == id ? receipt_ : Receipt{};
    }
private:
    void install_config(controller_native::GamepadRuntimeConfig&& next,
                        const controller_native::PhysicalGamepadState& physical) {
        const auto& old = config_.touch_sequence;
        const auto& updated = next.touch_sequence;
        const auto regions = controller_native::touch_sequence_regions(physical);
        // Discard a now-invalid step index. Held fingers must leave and re-enter
        // before triggering a replacement sequence on the same region.
        if (old.upper != updated.upper || old.upper_repeat != updated.upper_repeat || old.gap_ms != updated.gap_ms)
            upper_sequence_.reset(regions & 1);
        if (old.lower != updated.lower || old.lower_repeat != updated.lower_repeat || old.gap_ms != updated.gap_ms)
            lower_sequence_.reset(regions & 2);
        config_ = std::move(next);
        manual_composer_ = controller_native::OutputComposer(controller_native::final_stick_transfer(config_));
    }
    void record_delivery(const controller_native::VirtualGamepadUpdateResult& output, bool manual) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (deliveries_.count == deliveries_.values.size()) {
            // No allocations or waiting for the algorithm. Restart a bounded
            // suffix and make the lost interval explicit to its consumer.
            deliveries_.count = 0;
            deliveries_.overflow = true;
        }
        deliveries_.values[deliveries_.count++] = {output, manual};
    }
    struct Pending {
        controller_native::GamepadOutputState output;
        std::uint64_t sample_sequence, id;
        double visual_deadline_seconds;
    };
    controller_native::VirtualGamepadUpdateResult write_manual(const Sample& sample) {
        return write_with_sequence(sample.physical,
            controller_native::compose_manual_output(sample.physical, sample.sequence, config_, manual_composer_));
    }
    controller_native::VirtualGamepadUpdateResult write_with_sequence(
        const controller_native::PhysicalGamepadState& physical, const controller_native::GamepadOutputState& base) {
        const auto& sequences = config_.touch_sequence;
        if (!sequences.configured() || config_.ai_aim.adapter_direct_mouse_manual) return write_(base);
        if (!physical.connected) {
            upper_sequence_ = {};
            lower_sequence_ = {};
            return write_(base);
        }
        auto output = base;
        const auto regions = controller_native::touch_sequence_regions(physical);
        const auto now = Clock::now();
        upper_sequence_.apply(sequences.upper, regions & 1, sequences.gap_ms, now, output,
                              sequences.upper_repeat);
        lower_sequence_.apply(sequences.lower, regions & 2, sequences.gap_ms, now, output,
                              sequences.lower_repeat);
        return write_(output);
    }
    void send_manual(const Sample& sample) {
        record_delivery(write_manual(sample), true);
        continuity_broken_ = true;
        discontinuity_sequence_.fetch_add(1, std::memory_order_release);
    }
    void run() noexcept {
        (void)set_current_thread_priority(RuntimeThreadPriority::Highest);
        auto next_read = Clock::now();
        auto last_delivery = Clock::time_point{};
        double active_visual_deadline = 0;
        Sample current;
        try {
            while (!stop_.load()) {
                auto now = Clock::now();
                const bool visual_due = active_visual_deadline != 0 &&
                    std::chrono::duration<double>(now.time_since_epoch()).count() >= active_visual_deadline;
                bool read_due = now >= next_read || visual_due;
                bool manual_sent_this_read = false;
                if (read_due) {
                    const auto previous = current.physical;
                    current.physical = read_();
                    current.read_at = Clock::now();
                    ++current.sequence;
                    const bool scope_changed = previous.connected != current.physical.connected ||
                        previous.left_trigger != current.physical.left_trigger ||
                        previous.right_trigger != current.physical.right_trigger ||
                        previous.rb != current.physical.rb || previous.lb != current.physical.lb ||
                        previous.touchpad != current.physical.touchpad ||
                        previous.touchpad_fingers[0].active != current.physical.touchpad_fingers[0].active ||
                        previous.touchpad_fingers[1].active != current.physical.touchpad_fingers[1].active;
                    if (scope_changed) ++current.scope_revision;
                    if (next_read <= current.read_at) {
                        const auto elapsed_slots = (current.read_at - next_read) / period_ + 1;
                        next_read += period_ * elapsed_slots;
                    }
                    // Physical activation/release edges revoke cached digital
                    // actions immediately, even while the algorithm is stuck.
                    const bool delivery_overdue = last_delivery == Clock::time_point{} ||
                        current.read_at - last_delivery >= period_ * 2;
                    const bool region_changed = config_.touch_sequence.configured() &&
                        controller_native::touch_sequence_regions(previous) != controller_native::touch_sequence_regions(current.physical);
                    if (scope_changed || region_changed || delivery_overdue || visual_due) {
                        send_manual(current);
                        manual_sent_this_read = true;
                        last_delivery = {};
                        active_visual_deadline = 0;
                    }
                    // Publish only after any fallback receipt boundary, so
                    // resumed learning cannot cross unobserved manual work.
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        sample_ = current;
                    }
                    finished_.notify_all();
                }
                std::optional<Pending> request;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (pending_config_) {
                        install_config(std::move(*pending_config_), current.physical);
                        pending_config_.reset();
                        finished_.notify_all();
                    }
                    request = std::move(pending_);
                    pending_.reset();
                }
                now = Clock::now();
                const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
                if (request) {
                    Receipt receipt;
                    if (trace_timing_) receipt.dequeued_ns = steady_time_point_ns(now);
                    receipt.continuity_broken = continuity_broken_;
                    const bool current_input = current.physical.connected && current.sequence != 0 &&
                        request->sample_sequence == current.sequence &&
                        now - current.read_at < period_ * 2;
                    const bool fresh_visual = request->visual_deadline_seconds == 0 ||
                        (std::isfinite(request->visual_deadline_seconds) &&
                         seconds < request->visual_deadline_seconds);
                    receipt.input_current = current_input;
                    receipt.visual_fresh = fresh_visual;
                    receipt.request_accepted = current_input && fresh_visual;
                    if (receipt.request_accepted) {
                        if (trace_timing_) receipt.device_begin_ns = steady_time_point_ns(Clock::now());
                        receipt.output = write_with_sequence(current.physical, request->output);
                        record_delivery(receipt.output, false);
                        if (trace_timing_) receipt.device_end_ns = steady_time_point_ns(Clock::now());
                        last_delivery = Clock::now();
                        active_visual_deadline = request->visual_deadline_seconds;
                        continuity_broken_ = false;
                    } else {
                        // A computation for superseded input cannot restore
                        // an old button hold or an expired AI instruction.
                        send_manual(current);
                        active_visual_deadline = 0;
                        receipt.continuity_broken = true;
                    }
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        receipt_ = receipt;
                        completed_id_ = request->id;
                    }
                    finished_.notify_one();
                }
                if (!request && read_due && !manual_sent_this_read &&
                    (last_delivery == Clock::time_point{} || now - last_delivery >= period_ * 2 ||
                     (active_visual_deadline != 0 && seconds >= active_visual_deadline))) {
                    send_manual(current);
                    active_visual_deadline = 0;
                }
                auto due = next_read;
                if (active_visual_deadline != 0) {
                    const auto expiry = Clock::time_point(std::chrono::duration_cast<Clock::duration>(
                        std::chrono::duration<double>(active_visual_deadline)));
                    due = std::min(due, expiry);
                }
                wake_.wait_until(due);
            }
        } catch (...) {
            const auto failure = std::current_exception();
            try { (void)write_({}); } catch (...) {}
            std::lock_guard<std::mutex> lock(mutex_);
            failure_ = failure;
        }
        if (close_) {
            try { close_(); }
            catch (...) {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!failure_) failure_ = std::current_exception();
            }
        }
        finished_.notify_all();
    }
    Reader read_;
    Writer write_;
    controller_native::GamepadRuntimeConfig config_;
    std::unique_ptr<controller_native::GamepadRuntimeConfig> pending_config_;
    controller_native::OutputComposer manual_composer_;
    controller_native::TouchSequencePlayer upper_sequence_, lower_sequence_;
    Clock::duration period_;
    std::function<void()> close_;
    bool trace_timing_ = false;
    std::mutex mutex_;
    std::condition_variable finished_;
    Sample sample_;
    std::optional<Pending> pending_;
    Receipt receipt_;
    Deliveries deliveries_;
    std::uint64_t request_id_ = 0, completed_id_ = 0;
    bool continuity_broken_ = false;
    std::exception_ptr failure_;
    std::atomic<bool> stop_{false};
    std::atomic<std::uint64_t> discontinuity_sequence_{0};
    InterruptibleDeadlineWait wake_;
    std::thread worker_;
};

} // namespace runtime_app
