#include "Platform.h"
#include "Wake.h"

#include <cerrno>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <mach/thread_act.h>
#include <mach/thread_policy.h>
#include <pthread.h>
#include <sys/event.h>
#include <unistd.h>

namespace syncthia {
namespace {
const mach_timebase_info_data_t scale = [] {
    mach_timebase_info_data_t info{};
    mach_timebase_info(&info);
    return info;
}();

// Multiplication of the whole tick count can overflow on long uptimes.
uint64_t convert(uint64_t value, uint64_t num, uint64_t den) noexcept {
    return value / den * num + value % den * num / den;
}

struct MacWake final : Wake {
    int queue = kqueue();

    ~MacWake() override { if (queue >= 0) close(queue); }
    bool prepareThread() noexcept override {
        pthread_setname_np("Syncthia MIDI Clock");
        // Deadlines are irregular (tempo, position and transport). Ask Mach
        // for a short, preemptible slice inside the 1 ms MIDI submission lead.
        // Only the worker uses this policy. It blocks in kevent between events.
        const auto ticks = [](uint64_t ns) {
            return static_cast<uint32_t>(convert(ns, scale.denom, scale.numer));
        };
        thread_time_constraint_policy_data_t policy{0, ticks(250000), ticks(500000), true};
        return thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                                 reinterpret_cast<thread_policy_t>(&policy),
                                 THREAD_TIME_CONSTRAINT_POLICY_COUNT) == KERN_SUCCESS;
    }
    bool userEvent(bool add) noexcept {
        struct kevent event{};
        EV_SET(&event, 1, EVFILT_USER, add ? (EV_ADD | EV_CLEAR) : 0,
               add ? 0 : NOTE_TRIGGER, 0, nullptr);
        int result;
        do {
            result = kevent(queue, &event, 1, nullptr, 0, nullptr);
        } while (result < 0 && errno == EINTR);
        return result == 0;
    }
    bool signal() noexcept override { return userEvent(false); }
    bool waitUntil(uint64_t deadline) noexcept override {
        struct kevent event{}, timer{};
        const bool armed = deadline != UINT64_MAX;
        if (armed) {
            // Relative waits can be coalesced by several milliseconds. Arm one
            // critical absolute deadline alongside the transport wake source.
            const auto ticks = convert(deadline, scale.denom, scale.numer);
            EV_SET(&timer, 2, EVFILT_TIMER, EV_ADD | EV_ONESHOT,
                   NOTE_MACHTIME | NOTE_ABSOLUTE | NOTE_CRITICAL, ticks, nullptr);
        }
        const int n = kevent(queue, armed ? &timer : nullptr, armed ? 1 : 0, &event, 1, nullptr);
        return n < 0 ? errno == EINTR : n == 1 && !(event.flags & EV_ERROR);
    }
};
} // namespace

uint64_t hostNowNs() noexcept {
    return convert(mach_absolute_time(), scale.numer, scale.denom);
}

std::unique_ptr<Wake> Wake::create() {
    auto wake = std::make_unique<MacWake>();
    if (wake->queue < 0 || fcntl(wake->queue, F_SETFD, FD_CLOEXEC) < 0 || !wake->userEvent(true))
        return {};
    return wake;
}

} // namespace syncthia
