#include "Clock.h"
#include "Wake.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <future>
#include <thread>

namespace syncthia {
namespace {

constexpr uint64_t minimumPeriodNs = 1'000'000;
constexpr uint8_t pulse = 0xf8, startByte = 0xfa, continueByte = 0xfb, stopByte = 0xfc, spp = 0xf2;
constexpr double minuteNs = 60e9;
constexpr double pulsesPerQuarter = 24;
constexpr double secondsPerSixteenthAtOneBpm = 15;

bool transportEdge(EventType type) noexcept {
    return type != EventType::Position && type != EventType::Tempo;
}

// The fixed delay shifts the entire timeline. Never sleep inside an individual
// command handler: a later Stop must remain queued even for a very short tap.
class Timeline {
public:
    explicit Timeline(MidiOutput& port) : output(port) {}
    uint64_t nextPulse() const noexcept {
        return running ? static_cast<uint64_t>(next + 0.5) : UINT64_MAX;
    }
    bool tick() noexcept {
        // Advance an absolute phase, not a rounded sleep duration.
        if (!send(&pulse, 1, nextPulse())) return false;
        next += period;
        return true;
    }
    bool stop(uint64_t due) noexcept {
        if (!running) return true;
        if (!send(&stopByte, 1, due)) return false;
        running = false;
        return true;
    }
    bool accept(const Event& e, uint64_t due) noexcept {
        switch (e.type) {
        case EventType::Stop:
        case EventType::Pause:
            return stop(due);
        case EventType::Start:
        case EventType::Resume:
            if (running) return true;
            return begin(e, due, e.type == EventType::Resume);
        case EventType::Position:
        case EventType::Tempo:
            if (!running) return true;
            break;
        }
        if (!valid(e)) return false;
        if (e.bpm != tempo) {
            const double fraction = std::clamp((next - due) / period, 0.0, 1.0);
            tempo = e.bpm;
            period = minuteNs / (pulsesPerQuarter * tempo);
            next = due + fraction * period;
        }
        if (e.type != EventType::Position) return true;

        // A cold host can emit its start late, then spend over a second
        // delivering the first position. A fixed offset is not a seek.
        // Detect steps in project time relative to elapsed host time.
        constexpr double stepSeconds = 0.150;
        constexpr double largeJumpSeconds = 0.500;
        const double elapsed = (due - previousNs) / 1e9;
        const double moved = e.position - previousPosition;
        const double jump = moved - elapsed;
        if (moved < -stepSeconds || jump > largeJumpSeconds)
            return stop(due) && begin(e, due, false);
        if (previousNs != originNs && std::abs(jump) > stepSeconds) {
            // Keep the last good sample until another update confirms a
            // smaller step. One stale report can be followed by a catch-up.
            if (jump * suspectJump > 0 && std::abs(jump - suspectJump) < stepSeconds)
                return stop(due) && begin(e, due, false);
            suspectJump = jump;
            return true;
        }
        suspectJump = 0;
        previousNs = due;
        previousPosition = e.position;

        // 4.0.2 can shift its display by ~40 ms during the first 230 ms.
        // The worker is already clocking. Only defer the drift estimate.
        if (due - originNs < 250000000) return true;
        const double expected = originSeconds + (due - originNs) / 1e9;
        const double error = e.position - expected;
        // Estimate the settled reporting bias. Cap phase corrections at 20 us.
        if (observations < 16) {
            bias += (error - bias) / ++observations;
        } else {
            filtered += (error - bias - filtered) / 64.0;
            const double nudge = std::clamp(filtered / 64.0, -20e-6, 20e-6);
            originSeconds += nudge;
            filtered -= nudge;
            next = std::max(double(due), next - nudge * 1e9);
        }
        return true;
    }

private:
    MidiOutput& output;
    bool running = false;
    uint64_t lastSent = 0, originNs = 0, previousNs = 0;
    double previousPosition = 0, suspectJump = 0;
    double originSeconds = 0, next = 0, tempo = 0, period = 0;
    unsigned observations = 0;
    double filtered = 0, bias = 0;

    static bool valid(const Event& e) noexcept {
        return std::isfinite(e.position) && e.position >= 0 && std::isfinite(e.bpm)
            && e.bpm > 0 && minuteNs / (pulsesPerQuarter * e.bpm) >= minimumPeriodNs
            && minuteNs / (pulsesPerQuarter * e.bpm) < 1e18;
    }
    bool send(const uint8_t* data, size_t count, uint64_t due) noexcept {
        // Never put a Stop before a pulse that the OS has already accepted.
        lastSent = std::max({lastSent, due, hostNowNs()});
        return output.send(data, count, lastSent);
    }
    bool begin(const Event& e, uint64_t due, bool resume) noexcept {
        if (!valid(e)) return false;
        tempo = e.bpm;
        period = minuteNs / (pulsesPerQuarter * tempo);
        next = due + period;
        previousNs = originNs = due;
        previousPosition = originSeconds = e.position;
        suspectJump = 0;
        observations = 0;
        filtered = bias = 0;

        // MIDI SPP counts whole sixteenths in two little-endian 7-bit bytes.
        // A simple pause/resume preserves the device's current clock count.
        uint8_t packet[5];
        size_t n = 0;
        if (!resume && e.position > 0) {
            const auto count = std::floor(e.position * tempo / secondsPerSixteenthAtOneBpm);
            if (count > 16383) return false;
            packet[n++] = spp;
            packet[n++] = static_cast<unsigned>(count) & 0x7f;
            packet[n++] = static_cast<unsigned>(count) >> 7;
        }
        packet[n++] = (resume || e.position > 0) ? continueByte : startByte;
        packet[n++] = pulse;
        running = true; // Allow a best-effort Stop if the port fails mid-packet.
        return send(packet, n, due);
    }
};
} // namespace

struct Clock::Worker {
    explicit Worker(MidiOutput& port, int tenths)
        : timeline(port), delayNs(static_cast<uint64_t>(tenths) * 100000),
          lookAheadNs(port.submissionLeadNs()) {}

    Timeline timeline;
    const uint64_t delayNs, lookAheadNs;
    std::unique_ptr<Wake> wake = Wake::create();
    std::thread thread;
    std::atomic<bool> exit{false}, fault{false}, transmitting{false};

    // Single producer (Audacity model thread), single consumer (clock thread).
    // The largest delay normally holds about 16 position reports at 60 Hz.
    std::array<Event, 512> queue{};
    std::atomic<size_t> read{0}, write{0};
    std::atomic<size_t> pendingEdges{0};
    static_assert(std::atomic<size_t>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

    bool push(const Event& event) noexcept {
        if (fault.load() || exit.load()) return false;
        const auto index = write.load(std::memory_order_relaxed);
        const auto next = (index + 1) % queue.size();
        if (next == read.load(std::memory_order_acquire) || event.hostNs > UINT64_MAX - delayNs) {
            fault = true;
            wake->signal();
            return false;
        }
        queue[index] = event;
        if (transportEdge(event.type)) ++pendingEdges;
        write.store(next, std::memory_order_release);
        if (wake->signal()) return true;
        fault = true;
        return false;
    }
    void run() noexcept {
        while (!exit.load() && !fault.load()) {
            const auto index = read.load(std::memory_order_relaxed);
            const bool pending = index != write.load(std::memory_order_acquire);
            const auto command = pending ? queue[index].hostNs + delayNs : UINT64_MAX;
            const auto pulseTime = timeline.nextPulse();
            const auto deadline = std::min(command, pulseTime);
            const auto now = hostNowNs();
            if (deadline == UINT64_MAX || deadline > now + lookAheadNs) {
                if (!wake->waitUntil(deadline == UINT64_MAX ? deadline : deadline - lookAheadNs))
                    fault = true;
                continue;
            }
            if (command <= pulseTime) {
                const Event event = queue[index];
                read.store((index + 1) % queue.size(), std::memory_order_release);
                if (!timeline.accept(event, command)) fault = true;
                transmitting = timeline.nextPulse() != UINT64_MAX && !fault.load();
                if (transportEdge(event.type)) --pendingEdges;
            } else if (!timeline.tick()) {
                fault = true;
            } else if (timeline.nextPulse() <= now) {
                // A whole pulse was missed. Stop rather than firing a burst.
                fault = true;
            }
        }
        if (!timeline.stop(hostNowNs())) fault = true;
        transmitting = false;
    }
};

Clock::Clock(MidiOutput& port) : output(port) {}
Clock::~Clock() { shutdown(); }

bool Clock::start(int tenths) {
    if (tenths < 0 || tenths > 2500 || worker) return false;
    try {
        auto ready = std::promise<bool>();
        auto prepared = ready.get_future();
        auto state = std::make_unique<Worker>(output, tenths);
        if (!state->wake) return false;
        worker = std::move(state);
        worker->thread = std::thread([w = worker.get(), ready = std::move(ready)]() mutable {
            const bool ok = w->wake->prepareThread();
            ready.set_value(ok);
            if (ok) {
                w->run();
                w->wake->finishThread();
            }
        });
        if (prepared.get()) return true;
    } catch (const std::exception&) {
        // Allocation or thread creation failed. No half-armed worker survives.
    }
    shutdown();
    return false;
}

void Clock::shutdown() noexcept {
    if (!worker) return;
    worker->exit = true;
    worker->wake->signal();
    if (worker->thread.joinable()) worker->thread.join();
    worker.reset();
}
bool Clock::push(const Event& event) noexcept { return worker && worker->push(event); }
bool Clock::pending() const noexcept { return worker && !worker->fault.load() && worker->pendingEdges.load() != 0; }
bool Clock::transmitting() const noexcept { return worker && worker->transmitting.load(); }
bool Clock::failed() const noexcept { return worker && worker->fault.load(); }

} // namespace syncthia
