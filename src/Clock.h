#pragma once

#include "Platform.h"

namespace syncthia {

// Only transport edges reach the clock. Seek means the playhead actually moved.
enum class EventType { Start, Stop, Pause, Resume, Seek };

struct Event {
    EventType type;
    uint64_t hostNs;
    double position; // Project seconds at observation.
    double bpm; // Latched at Start, including across pauses and seeks.
};

// The output must outlive this clock. The host thread owns start, shutdown and
// push. Only the worker sends MIDI. Delay is fixed for one armed session.
class Clock {
public:
    explicit Clock(MidiOutput& output);
    ~Clock();
    Clock(const Clock&) = delete;
    Clock& operator=(const Clock&) = delete;
    bool start(int delayTenthsMs);
    bool push(const Event&) noexcept;
    void shutdown() noexcept;
    bool pending() const noexcept; // Transport edges awaiting MIDI submission.
    bool transmitting() const noexcept;
    bool failed() const noexcept;

private:
    struct Worker;
    MidiOutput& output;
    std::unique_ptr<Worker> worker;
};

} // namespace syncthia
