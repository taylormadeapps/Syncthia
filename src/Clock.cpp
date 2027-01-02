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

constexpr uint64_t pulsesPerSixteenth = 6;
constexpr unsigned maxSongPosition = 0x3fff;

enum class Activity { Idle, Waiting, Sending };

// The worker owns musical time. A seek changes the pulse number and origin,
// while a simple resume keeps the next pulse number in the song.
class Timeline {
public:
    explicit Timeline(MidiOutput& port) : output(port) {}

    Activity activity() const noexcept { return state; }
    uint64_t nextPulse() const noexcept {
        if (state == Activity::Idle) return UINT64_MAX;
        // Round the entire interval once, never the individual pulse period.
        return originNs + static_cast<uint64_t>((nextIndex - originIndex) * period + 0.5);
    }

    bool tick() noexcept {
        const auto due = nextPulse();
        uint8_t packet[5];
        size_t n = 0;
        if (state == Activity::Waiting) {
            const auto count = nextIndex / pulsesPerSixteenth;
            if (!continuing && count) {
                packet[n++] = spp;
                packet[n++] = count & 0x7f;
                packet[n++] = (count >> 7) & 0x7f;
            }
            packet[n++] = (continuing || count) ? continueByte : startByte;
            state = Activity::Sending; // Best-effort Stop on a partial send.
        }
        packet[n++] = pulse;
        if (!send(packet, n, due)) return false;
        ++nextIndex;
        return true;
    }

    bool stop(uint64_t due) noexcept {
        if (state == Activity::Sending && !send(&stopByte, 1, due)) return false;
        state = Activity::Idle;
        paused = false;
        return true;
    }

    bool accept(const Event& e, uint64_t due) noexcept {
        switch (e.type) {
        case EventType::Stop:
            return stop(due);
        case EventType::Pause:
            if (state == Activity::Idle) return true;
            // A pending launch has no MIDI clock count at the receiver yet.
            continuing = state == Activity::Sending;
            remainingNs = continuing ? 0 : nextPulse() - due;
            if (!stop(due)) return false;
            paused = true;
            return true;
        case EventType::Resume:
            if (!paused) return true;
            paused = false;
            return schedule(due, remainingNs);
        case EventType::Start:
            if (state != Activity::Idle) return true;
            if (!std::isfinite(e.bpm) || e.bpm <= 0) return false;
            tempo = e.bpm;
            period = minuteNs / (pulsesPerQuarter * tempo);
            if (period < minimumPeriodNs || period >= 1e18) return false;
            return locate(e.position, due);
        case EventType::Seek:
            if (state == Activity::Idle) return true;
            return stop(due) && locate(e.position, due);
        }
        return false;
    }

private:
    MidiOutput& output;
    Activity state = Activity::Idle;
    bool paused = false, continuing = false;
    uint64_t lastSent = 0, originNs = 0, remainingNs = 0;
    uint64_t originIndex = 0, nextIndex = 0;
    double tempo = 0, period = 0;

    bool send(const uint8_t* data, size_t count, uint64_t due) noexcept {
        // Never put a Stop before a pulse that the OS has already accepted.
        lastSent = std::max({lastSent, due, hostNowNs()});
        return output.send(data, count, lastSent);
    }

    bool locate(double position, uint64_t due) noexcept {
        if (!std::isfinite(position) || position < 0) return false;
        const double units = position * tempo / secondsPerSixteenthAtOneBpm;
        if (!std::isfinite(units)) return false;
        // At nanosecond resolution an exact grid point can land either side
        // of an integer after the seconds-to-sixteenths conversion.
        const double unitNs = pulsesPerSixteenth * period;
        const double nearest = std::round(units);
        const bool aligned = std::abs(units - nearest) * unitNs < 0.5;
        const double target = aligned ? nearest : std::ceil(units);
        if (target > maxSongPosition) return false;
        nextIndex = static_cast<uint64_t>(target) * pulsesPerSixteenth;
        continuing = paused = false;
        const auto wait = aligned ? 0 : static_cast<uint64_t>((target - units) * unitNs + 0.5);
        return schedule(due, wait);
    }

    bool schedule(uint64_t due, uint64_t wait) noexcept {
        if (wait >= UINT64_MAX - due) return false;
        originNs = due + wait;
        originIndex = nextIndex;
        state = Activity::Waiting;
        // The regular deadline loop also handles this first pulse. Stop,
        // Pause and a replacement Seek can cancel it before submission.
        return wait != 0 || tick();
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
    std::atomic<bool> exit{false}, fault{false};
    std::atomic<Activity> activity{Activity::Idle};

    // Single producer (Audacity model thread), single consumer (clock thread).
    std::array<Event, 512> queue{};
    std::atomic<size_t> read{0}, write{0};
    std::atomic<size_t> pendingEdges{0};
    static_assert(std::atomic<size_t>::is_always_lock_free && std::atomic<bool>::is_always_lock_free
                  && std::atomic<Activity>::is_always_lock_free);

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
        ++pendingEdges;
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
                activity = timeline.activity();
                --pendingEdges;
            } else {
                const bool first = timeline.activity() == Activity::Waiting;
                // A whole pulse was missed. Stop rather than firing a burst.
                if (!timeline.tick() || timeline.nextPulse() <= now) fault = true;
                if (first) activity = timeline.activity();
            }
        }
        if (!timeline.stop(hostNowNs())) fault = true;
        activity = Activity::Idle;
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
bool Clock::pending() const noexcept {
    return worker && !worker->fault.load()
        && (worker->pendingEdges.load() != 0 || worker->activity.load() == Activity::Waiting);
}
bool Clock::transmitting() const noexcept { return worker && worker->activity.load() == Activity::Sending; }
bool Clock::failed() const noexcept { return worker && worker->fault.load(); }

} // namespace syncthia
