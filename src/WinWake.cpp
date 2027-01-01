#include "Platform.h"
#include "Wake.h"

#include <windows.h>
#include <avrt.h>

namespace syncthia {
namespace {
constexpr uint64_t second = 1'000'000'000;

// QPC has a fixed frequency for the lifetime of Windows. Resolve it at load,
// before any Audacity transport signal can arrive.
const uint64_t frequency = [] {
    LARGE_INTEGER value{};
    QueryPerformanceFrequency(&value);
    return static_cast<uint64_t>(value.QuadPart);
}();

struct WinWake final : Wake {
    // Auto-reset, initially unsignalled. A transport edge that arrives just
    // before the wait remains pending. The queue itself stores the edges.
    HANDLE changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                         TIMER_MODIFY_STATE | SYNCHRONIZE);
    HANDLE task = nullptr;

    ~WinWake() override {
        if (timer) CloseHandle(timer);
        if (changed) CloseHandle(changed);
    }

    bool prepareThread() noexcept override {
        DWORD index = 0;
        task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &index);
        if (!task) return false;
        if (AvSetMmThreadPriority(task, AVRT_PRIORITY_HIGH)) return true;
        finishThread();
        return false;
    }

    void finishThread() noexcept override {
        // MMCSS registration belongs to the calling thread.
        if (task) AvRevertMmThreadCharacteristics(task);
        task = nullptr;
    }

    bool signal() noexcept override { return SetEvent(changed) != FALSE; }

    bool waitUntil(uint64_t deadline) noexcept override {
        if (deadline == UINT64_MAX) return WaitForSingleObject(changed, INFINITE) == WAIT_OBJECT_0;
        const auto now = hostNowNs();
        if (deadline <= now) return true;
        // Negative 100 ns units use relative time, independent of wall-clock
        // adjustments. Always recompute from the absolute QPC deadline.
        LARGE_INTEGER due;
        due.QuadPart = -static_cast<LONGLONG>((deadline - now - 1) / 100 + 1);
        if (!SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0)) return false;
        const HANDLE handles[] = {changed, timer};
        const auto result = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
        return result == WAIT_OBJECT_0 || result == WAIT_OBJECT_0 + 1;
    }
};
} // namespace

uint64_t hostNowNs() noexcept {
    LARGE_INTEGER sample;
    QueryPerformanceCounter(&sample);
    const auto ticks = static_cast<uint64_t>(sample.QuadPart);
    return ticks / frequency * second + (ticks % frequency) * second / frequency;
}

std::unique_ptr<Wake> Wake::create() {
    auto wake = std::make_unique<WinWake>();
    if (!wake->changed || !wake->timer) return {};
    return wake;
}
} // namespace syncthia
