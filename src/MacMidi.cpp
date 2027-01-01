#include "Platform.h"

#include <CoreAudio/HostTime.h>
#include <CoreMIDI/CoreMIDI.h>
#include <atomic>
#include <charconv>

namespace syncthia {
namespace {

// Main thread only. Apple recommends keeping a client for the life of the
// process. CoreMIDI disposes it at exit. Each armed output owns its own port.
MIDIClientRef client(std::string& error) {
    static MIDIClientRef ref = 0;
    error.clear();
    if (!ref) {
        MIDIClientRef created = 0;
        const auto status = MIDIClientCreate(CFSTR("Syncthia"), nullptr, nullptr, &created);
        if (status != noErr) {
            error = "CoreMIDI unavailable (" + std::to_string(status) + ")";
            return 0;
        }
        ref = created;
    }
    return ref;
}

bool online(MIDIEndpointRef ep) {
    SInt32 offline = 0;
    const auto status = MIDIObjectGetIntegerProperty(ep, kMIDIPropertyOffline, &offline);
    // Some virtual destinations do not have an owning device.
    return (status == noErr && !offline) || status == kMIDIUnknownProperty;
}

MIDIEndpointRef resolve(MIDIUniqueID id) {
    MIDIObjectRef endpoint = 0;
    MIDIObjectType type = kMIDIObjectType_Other;
    if (!id || MIDIObjectFindByUniqueID(id, &endpoint, &type) != noErr
        || type != kMIDIObjectType_Destination || !endpoint || !online(endpoint))
        return 0;
    return endpoint;
}

std::string nameOf(MIDIEndpointRef endpoint, CFStringRef key) {
    CFStringRef value = nullptr;
    if (MIDIObjectGetStringProperty(endpoint, key, &value) != noErr || !value) return {};
    const std::unique_ptr<const __CFString, decltype(&CFRelease)> name(value, CFRelease);
    const auto capacity = CFStringGetMaximumSizeForEncoding(CFStringGetLength(value), kCFStringEncodingUTF8);
    if (capacity <= 0) return {};
    std::string text(static_cast<size_t>(capacity) + 1, '\0');
    if (!CFStringGetCString(value, text.data(), text.size(), kCFStringEncodingUTF8)) return {};
    text.resize(std::char_traits<char>::length(text.c_str()));
    return text;
}

class MacOutput final : public MidiOutput {
public:
    MacOutput(MIDIUniqueID id, MIDIEndpointRef dest) : uid(id), endpoint(dest) {}
    ~MacOutput() override { if (port) MIDIPortDispose(port); }

    OSStatus open(MIDIClientRef ref) {
        return MIDIOutputPortCreate(ref, CFSTR("Syncthia Clock"), &port);
    }

    // Poll off the clock thread. Never switch to a different endpoint if a
    // destination disappears and returns under the same name or unique ID.
    bool connected() const noexcept override {
        if (!lost.load() && resolve(uid) != endpoint) lost.store(true);
        return !lost.load();
    }

    // Core MIDI honours host timestamps. Submit up to 1 ms early.
    uint64_t submissionLeadNs() const noexcept override { return 1'000'000; }

    bool send(const uint8_t* bytes, size_t count, uint64_t hostNs) noexcept override {
        if (!bytes || !count || count > 8 || lost.load()) return false;
        MIDIEventList list;
        auto* packet = MIDIEventListInit(&list, kMIDIProtocol_1_0);
        const auto when = hostNs ? AudioConvertNanosToHostTime(hostNs) : 0;
        // Package co-timed messages (such as SPP, Continue and Clock) in
        // one submission, preserving their byte order.
        for (size_t i = 0; i < count;) {
            const auto status = bytes[i++];
            uint8_t a = 0, b = 0;
            if (status == kMIDIStatusSongPosPointer) {
                if (count - i < 2) return false;
                a = bytes[i++];
                b = bytes[i++];
                if ((a | b) & 0x80) return false;
            } else if (status != kMIDIStatusStart && status != kMIDIStatusContinue
                       && status != kMIDIStatusStop && status != kMIDIStatusTimingClock) {
                return false;
            }
            const UInt32 word = MIDI1UPSystemCommon(0, status, a, b);
            packet = MIDIEventListAdd(&list, sizeof(list), packet, when, 1, &word);
            if (!packet) return false;
        }
        if (MIDISendEventList(port, endpoint, &list) == noErr) return true;
        lost.store(true);
        return false;
    }

private:
    MIDIUniqueID uid;
    MIDIEndpointRef endpoint;
    MIDIPortRef port = 0;
    mutable std::atomic<bool> lost{false};
};

} // namespace

std::vector<Port> midiPorts(std::string& error) {
    if (!client(error)) return {};
    std::vector<Port> ports;
    const auto count = MIDIGetNumberOfDestinations();
    for (ItemCount i = 0; i < count; ++i) {
        const auto ep = MIDIGetDestination(i);
        MIDIUniqueID id = 0;
        if (!ep || MIDIObjectGetIntegerProperty(ep, kMIDIPropertyUniqueID, &id) != noErr
            || resolve(id) != ep) continue;
        auto name = nameOf(ep, kMIDIPropertyDisplayName);
        if (name.empty()) name = nameOf(ep, kMIDIPropertyName);
        if (name.empty()) name = "MIDI output " + std::to_string(id);
        ports.push_back({std::to_string(id), std::move(name)});
    }
    return ports;
}

std::unique_ptr<MidiOutput> openMidi(const std::string& id, std::string& error) {
    const auto ref = client(error);
    if (!ref) return {};
    MIDIUniqueID uid = 0;
    const auto end = id.data() + id.size();
    const auto parsed = std::from_chars(id.data(), end, uid);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !uid) {
        error = "Select a MIDI output.";
        return {};
    }
    const auto endpoint = resolve(uid);
    if (!endpoint) {
        error = "MIDI destination unavailable. Check the connection.";
        return {};
    }
    auto output = std::make_unique<MacOutput>(uid, endpoint);
    const auto status = output->open(ref);
    if (status != noErr) {
        error = "Could not open MIDI output (" + std::to_string(status) + ")";
        return {};
    }
    if (!output->connected()) {
        error = "MIDI destination disconnected during setup.";
        return {};
    }
    return output;
}
} // namespace syncthia
