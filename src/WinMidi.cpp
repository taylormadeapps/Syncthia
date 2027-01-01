#include "WinMidi.h"

namespace syncthia {
namespace {
struct WinMM {
    static UINT count() { return midiOutGetNumDevs(); }
    static MMRESULT message(HMIDIOUT device, UINT code, DWORD_PTR buffer, DWORD_PTR bytes) {
        return midiOutMessage(device, code, buffer, bytes);
    }
    static MMRESULT caps(UINT index, MIDIOUTCAPSW* data) {
        return midiOutGetDevCapsW(index, data, sizeof(*data));
    }
    static MMRESULT open(HMIDIOUT* handle, UINT index) {
        return midiOutOpen(handle, index, 0, 0, CALLBACK_NULL);
    }
    static void close(HMIDIOUT port) { midiOutClose(port); }
    static MMRESULT getID(HMIDIOUT port, UINT* index) { return midiOutGetID(port, index); }
    static MMRESULT shortMsg(HMIDIOUT port, DWORD word) { return midiOutShortMsg(port, word); }
};
}

std::vector<Port> midiPorts(std::string& error) {
    std::vector<Port> ports;
    for (auto& device : win::destinations<WinMM>(error))
        ports.push_back(std::move(device.port));
    return ports;
}

std::unique_ptr<MidiOutput> openMidi(const std::string& id, std::string& error) {
    return win::open<WinMM>(id, error);
}
} // namespace syncthia
