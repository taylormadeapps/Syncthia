#pragma once

#include <cstdint>
#include <memory>

namespace syncthia {

// One wake can cover several queued events. A signal before a wait is
// retained. The deadline uses the MIDI host clock, UINT64_MAX means idle.
struct Wake {
    static std::unique_ptr<Wake> create();
    virtual ~Wake() = default;
    virtual bool prepareThread() noexcept = 0;
    virtual void finishThread() noexcept {}
    virtual bool signal() noexcept = 0;
    virtual bool waitUntil(uint64_t deadlineNs) noexcept = 0;
};

} // namespace syncthia
