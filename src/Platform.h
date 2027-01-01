#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace syncthia {
struct Port {
    std::string id;
    std::string name;
};

class MidiOutput {
public:
    virtual ~MidiOutput() = default;
    // An immediate output must never receive a future packet.
    virtual uint64_t submissionLeadNs() const noexcept { return 0; }
    // Host-clock nanoseconds, or zero for immediate delivery.
    virtual bool send(const uint8_t* bytes, size_t count, uint64_t hostNs) noexcept = 0;
    virtual bool connected() const noexcept { return true; }
};

uint64_t hostNowNs() noexcept;
std::vector<Port> midiPorts(std::string& error);
std::unique_ptr<MidiOutput> openMidi(const std::string& id, std::string& error);
}
