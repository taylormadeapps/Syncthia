#pragma once

#include "Platform.h"
#include <windows.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <algorithm>
#include <atomic>
#include <iterator>
#include <utility>

namespace syncthia::win {

// Only WinMM device numbers can receive these messages. They can change at
// any enumeration, so never store a number as the musician's selection.
template<class Driver>
std::wstring interfaceName(UINT index) {
    const auto device = reinterpret_cast<HMIDIOUT>(static_cast<UINT_PTR>(index));
    ULONG bytes = 0;
    if (Driver::message(device, DRV_QUERYDEVICEINTERFACESIZE, reinterpret_cast<DWORD_PTR>(&bytes), 0)
            != MMSYSERR_NOERROR || bytes < 2 * sizeof(wchar_t) || bytes % sizeof(wchar_t)
            || bytes > 32768 * sizeof(wchar_t)) return {};
    std::wstring path(bytes / sizeof(wchar_t), L'\0');
    if (Driver::message(device, DRV_QUERYDEVICEINTERFACE, reinterpret_cast<DWORD_PTR>(path.data()), bytes)
            != MMSYSERR_NOERROR || path.find(L'\0') != path.size() - 1) return {};
    path.pop_back();
    return path;
}

inline std::string utf8(const std::wstring& text) {
    const int n = static_cast<int>(text.size());
    const auto bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), n, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string out(static_cast<size_t>(bytes), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), n, out.data(), bytes, nullptr, nullptr))
        return {};
    return out;
}

inline bool samePath(const std::wstring& a, const std::wstring& b) noexcept {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

struct Destination {
    UINT index;
    std::wstring path;
    Port port;
};

template<class Driver>
std::vector<Destination> destinations(std::string& error) {
    error.clear();
    const auto n = Driver::count();
    std::vector<std::wstring> paths;
    for (UINT i = 0; i < n; ++i) paths.push_back(interfaceName<Driver>(i));
    bool unidentified = false;
    std::vector<Destination> result;
    for (UINT i = 0; i < n; ++i) {
        const auto& path = paths[i];
        // Some drivers report the same parent interface for several ports.
        // Never choose the first match, even if the display names differ.
        MIDIOUTCAPSW caps{};
        if (Driver::caps(i, &caps) != MMSYSERR_NOERROR) {
            unidentified = true;
            continue;
        }
        // A stock Windows install can have just the GS software synth.
        // Its empty path means no MIDI port, not a broken driver.
        if (path.empty() && caps.wTechnology == MOD_SWSYNTH) continue;
        if (path.empty() || std::count_if(paths.begin(), paths.end(),
                [&](const auto& p) { return samePath(path, p); }) != 1) {
            unidentified = true;
            continue;
        }
        auto id = utf8(path);
        auto name = utf8({caps.szPname, std::find(std::begin(caps.szPname), std::end(caps.szPname), L'\0')});
        if (!id.empty() && !name.empty())
            result.push_back({i, path, {"winmm:" + id, std::move(name)}});
    }
    if (unidentified && result.empty()) error = "No MIDI outputs expose a unique Windows device interface.";
    return result;
}

// Bind to the real WinMM entry points at compile time. Tests use the same
// code with a synthetic driver and cannot open a physical destination.
template<class Driver>
class Output final : public MidiOutput {
public:
    explicit Output(std::wstring path) : selected(std::move(path)) {}
    ~Output() override { if (port) Driver::close(port); }

    bool open(UINT index, std::string& error) {
        HMIDIOUT handle = nullptr;
        const auto result = Driver::open(&handle, index);
        if (result != MMSYSERR_NOERROR || !handle) {
            error = "Could not open Windows MIDI output (" + std::to_string(result) + ").";
            return false;
        }
        port = handle;
        if (connected()) return true;
        error = "MIDI outputs changed while opening. Refresh the list and try again.";
        return false;
    }

    // Main-thread port check after open and on the service health timer.
    // A lost handle stays lost, even if another device reuses its index.
    bool connected() const noexcept override {
        if (lost.load()) return false;
        try {
            UINT current = 0;
            if (Driver::getID(port, &current) == MMSYSERR_NOERROR) {
                const auto n = Driver::count();
                bool found = false;
                for (UINT i = 0; i < n; ++i) {
                    if (!samePath(selected, interfaceName<Driver>(i))) continue;
                    if (i != current) { lost = true; return false; }
                    found = true;
                }
                if (found) return !lost.load();
            }
        } catch (...) {
            // Failure to resolve the endpoint must disarm the service.
        }
        lost = true;
        return false;
    }

    // WinMM short messages have no timestamps. The clock worker calls this
    // at the deadline. Validate the whole packet before the first device call.
    bool send(const uint8_t* bytes, size_t count, uint64_t) noexcept override {
        DWORD words[5];
        if (!bytes || !count || count > std::size(words) || lost.load()) return false;
        size_t length = 0;
        for (size_t i = 0; i < count;) {
            DWORD word = bytes[i++];
            if (word == 0xf2) {
                if (count - i < 2 || ((bytes[i] | bytes[i + 1]) & 0x80)) return false;
                word |= DWORD(bytes[i]) << 8 | DWORD(bytes[i + 1]) << 16;
                i += 2;
            } else if (word != 0xf8 && word != 0xfa && word != 0xfb && word != 0xfc) {
                return false;
            }
            words[length++] = word;
        }
        for (size_t i = 0; i < length; ++i) {
            if (lost.load() || Driver::shortMsg(port, words[i]) != MMSYSERR_NOERROR) {
                lost = true;
                return false;
            }
        }
        return true;
    }

private:
    std::wstring selected;
    HMIDIOUT port = nullptr;
    mutable std::atomic<bool> lost{false};
};

template<class Driver>
std::unique_ptr<MidiOutput> open(const std::string& id, std::string& error) {
    for (auto& device : destinations<Driver>(error)) {
        if (device.port.id != id) continue;
        auto output = std::make_unique<Output<Driver>>(std::move(device.path));
        if (!output->open(device.index, error)) return {};
        return output;
    }
    if (error.empty()) error = "Selected MIDI output is unavailable. Refresh the list and reselect it.";
    return {};
}

} // namespace syncthia::win
