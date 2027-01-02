#include "Clock.h"
#include "WinMidi.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <thread>

using namespace syncthia;

namespace {
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "WinMidiTest line %d failed: %s\n", __LINE__, #condition); \
    std::exit(1); } } while (false)

struct Driver {
    struct Device { std::wstring path, name; WORD technology = MOD_MIDIPORT; };
    static inline std::vector<Device> devices;
    static inline UINT selected = 0;
    static inline int opens = 0, closes = 0;
    static inline bool replaceOnOpen = false, busy = false;
    static inline DWORD reject = 0;
    static inline DWORD words[32];
    static inline uint64_t submitted[32];
    static inline size_t used = 0;

    static UINT count() { return static_cast<UINT>(devices.size()); }
    static MMRESULT message(HMIDIOUT device, UINT code, DWORD_PTR buffer, DWORD_PTR bytes) {
        const auto index = reinterpret_cast<UINT_PTR>(device);
        CHECK(index < devices.size());
        const auto& path = devices[index].path;
        const auto size = static_cast<ULONG>((path.size() + 1) * sizeof(wchar_t));
        if (code == DRV_QUERYDEVICEINTERFACESIZE)
            *reinterpret_cast<ULONG*>(buffer) = path.empty() ? 0 : size;
        else {
            CHECK(code == DRV_QUERYDEVICEINTERFACE && bytes == size);
            std::memcpy(reinterpret_cast<void*>(buffer), path.c_str(), size);
        }
        return MMSYSERR_NOERROR;
    }
    static MMRESULT caps(UINT index, MIDIOUTCAPSW* data) {
        data->wTechnology = devices.at(index).technology;
        const auto& name = devices.at(index).name;
        CHECK(name.size() < std::size(data->szPname));
        std::copy(name.begin(), name.end(), data->szPname);
        return MMSYSERR_NOERROR;
    }
    static HMIDIOUT handle() { return reinterpret_cast<HMIDIOUT>(&selected); }
    static MMRESULT open(HMIDIOUT* port, UINT index) {
        if (busy) return MMSYSERR_ALLOCATED;
        ++opens;
        *port = handle();
        selected = index;
        if (replaceOnOpen) devices.at(index).path = L"replacement";
        return MMSYSERR_NOERROR;
    }
    static void close(HMIDIOUT port) { CHECK(port == handle()); ++closes; }
    static MMRESULT getID(HMIDIOUT port, UINT* index) {
        CHECK(port == handle());
        *index = selected;
        return MMSYSERR_NOERROR;
    }
    static MMRESULT shortMsg(HMIDIOUT port, DWORD word) {
        CHECK(port == handle() && used < std::size(words));
        if (word == reject) return MMSYSERR_ERROR;
        submitted[used] = hostNowNs();
        words[used++] = word;
        return MMSYSERR_NOERROR;
    }
};

void identity() {
    std::string error;
    Driver::devices = {{L"", L"Microsoft GS Wavetable Synth", MOD_SWSYNTH}};
    CHECK(win::destinations<Driver>(error).empty() && error.empty());
    Driver::devices = {{L"", L"USB MIDI", MOD_MIDIPORT}};
    CHECK(win::destinations<Driver>(error).empty() && !error.empty());
    Driver::devices = {{L"port-a", L"Synth"}, {L"PORT-A", L"Synth 2"}, {L"", L"No ID"}};
    CHECK(win::destinations<Driver>(error).empty() && !error.empty());
    CHECK(!win::open<Driver>("winmm:port-a", error) && Driver::opens == 0);
    Driver::devices = {{L"port-a", L"Clavé"}, {L"port-b", L"Clavé"}};
    const auto list = win::destinations<Driver>(error);
    CHECK(error.empty() && list.size() == 2 && list[0].port.name == u8"Clavé");
    CHECK(list[0].port.id != list[1].port.id);
    const auto id = list[1].port.id;
    std::swap(Driver::devices[0], Driver::devices[1]);
    auto output = win::open<Driver>(id, error);
    CHECK(output && Driver::selected == 0 && output->connected());
    Driver::devices[0].path = L"port-c";
    CHECK(!output->connected());
    Driver::devices[0].path = L"port-b";
    const uint8_t clock = 0xf8;
    CHECK(!output->connected() && !output->send(&clock, 1, 0) && !Driver::used);
    output.reset();
    Driver::busy = true;
    CHECK(!win::open<Driver>(id, error) && !error.empty());
    Driver::busy = false;
    Driver::replaceOnOpen = true;
    CHECK(!win::open<Driver>(id, error) && !error.empty());
    Driver::replaceOnOpen = false;
    CHECK(Driver::closes == 2 && Driver::opens == 2);
}

void packets() {
    std::string error;
    auto output = win::open<Driver>("winmm:port-a", error);
    CHECK(output);
    const uint8_t invalid[] = {0xfa, 0xf2, 0, 0x80};
    CHECK(!output->send(invalid, 4, 0));
    CHECK(!output->send(invalid, 3, 0));
    const uint8_t note[] = {0x90, 60, 127};
    CHECK(!output->send(note, 3, 0) && !Driver::used);
    const uint8_t seek[] = {0xf2, 3, 1, 0xfb, 0xf8};
    CHECK(output->send(seek, 5, 0));
    CHECK(Driver::used == 3 && Driver::words[0] == 0x0103f2 &&
          Driver::words[1] == 0xfb && Driver::words[2] == 0xf8);
    Driver::reject = 0xfb;
    CHECK(!output->send(seek, 5, 0) && Driver::used == 4);
    Driver::reject = 0;
    CHECK(!output->connected() && !output->send(seek, 5, 0) && Driver::used == 4);
}

struct Submission {
    DWORD word;
    uint64_t offsetNs;
};

// Observe the WinMM calls after the real worker has drained and joined.
// Unlike a timestamped Core MIDI packet, each short message must wait until due.
void checkSubmissions(Clock& clock, uint64_t origin, std::initializer_list<Submission> expected) {
    const auto limit = origin + 2'000'000'000;
    while (clock.pending() && hostNowNs() < limit)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(!clock.pending() && !clock.failed());
    clock.shutdown();
    CHECK(Driver::used == expected.size());
    size_t i = 0;
    for (const auto& message : expected) {
        CHECK(Driver::words[i] == message.word);
        CHECK(Driver::submitted[i] >= origin + message.offsetNs);
        ++i;
    }
}

void delayedWorker() {
    Driver::used = 0;
    std::string error;
    auto output = win::open<Driver>("winmm:port-a", error);
    CHECK(output);
    Clock clock(*output);
    CHECK(clock.start(250));
    const auto now = hostNowNs();
    CHECK(clock.push({EventType::Start, now, 0, 120}));
    CHECK(clock.push({EventType::Stop, now + 50000000, .05, 120}));
    // No message pump or position reports. The actual worker sends at
    // 25, 45.833 and 66.667 ms, then Stop at 75 ms, without any lookahead.
    checkSubmissions(clock, now, {
        {0xfa, 25'000'000}, {0xf8, 25'000'000}, {0xf8, 45'833'333},
        {0xf8, 66'666'667}, {0xfc, 75'000'000}
    });
}

void positionedWorker() {
    Driver::used = 0;
    std::string error;
    auto output = win::open<Driver>("winmm:port-a", error);
    CHECK(output && output->submissionLeadNs() == 0);
    Clock clock(*output);
    CHECK(clock.start(0));
    constexpr uint64_t ms = 1'000'000;
    const auto t = hostNowNs();
    // Stop before the first sixteenth. Nothing from this launch may escape.
    CHECK(clock.push({EventType::Start, t, 2.030, 120}));
    CHECK(clock.push({EventType::Stop, t + 10 * ms, 2.040, 120}));
    // 16.350 s at 120 BPM targets SPP 131 at 16.375 s (F2 03 01).
    CHECK(clock.push({EventType::Start, t + 20 * ms, 16.350, 120}));
    CHECK(clock.push({EventType::Pause, t + 76 * ms, 16.406, 120}));
    // A different reported position and tempo must not relocate a resume.
    CHECK(clock.push({EventType::Resume, t + 105 * ms, 1.0, 60}));
    // Only a confirmed seek relocates the clock, still at the original BPM.
    CHECK(clock.push({EventType::Seek, t + 135 * ms, 4.100, 60}));
    CHECK(clock.push({EventType::Stop, t + 190 * ms, 4.155, 60}));
    checkSubmissions(clock, t, {
        {0x0103f2, 45 * ms}, {0xfb, 45 * ms}, {0xf8, 45 * ms},
        {0xf8, 65'833'333}, {0xfc, 76 * ms},
        {0xfb, 105 * ms}, {0xf8, 105 * ms}, {0xf8, 125'833'333}, {0xfc, 135 * ms},
        {0x0021f2, 160 * ms}, {0xfb, 160 * ms}, {0xf8, 160 * ms},
        {0xf8, 180'833'333}, {0xfc, 190 * ms}
    });
}
}

int main() {
    identity();
    packets();
    delayedWorker();
    positionedWorker();
    CHECK(Driver::closes == Driver::opens);
    // Exercise WinMM enumeration without ever opening a real device.
    std::string error;
    const auto ports = midiPorts(error);
    for (const auto& port : ports) CHECK(!port.id.empty() && !port.name.empty());
    std::printf("PASS WinMM adapter, synthetic sends, %zu selectable outputs, no hardware opened. %s\n",
                ports.size(), error.c_str());
}
