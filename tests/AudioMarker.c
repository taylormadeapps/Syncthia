/* A separate test process. Observe a single probe48.wav marker on the first
   input of BlackHole 16ch. Never choose a default or change a device setting. */
#include <CoreAudio/CoreAudio.h>
#include <CoreAudio/HostTime.h>
#include <math.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t done;
static atomic_uint frames;
static atomic_bool invalid;
static unsigned offset, block;
static uint64_t first_host;
static unsigned marker_window;

static void finish(int signal_number) {
    (void)signal_number;
    done = 1;
}

static AudioDeviceID blackhole(void) {
    AudioObjectPropertyAddress property = {kAudioHardwarePropertyDevices,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 bytes = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &property, 0, NULL, &bytes))
        return kAudioObjectUnknown;
    AudioDeviceID *devices = malloc(bytes);
    AudioDeviceID target = kAudioObjectUnknown;
    if (devices && !AudioObjectGetPropertyData(kAudioObjectSystemObject, &property, 0, NULL,
                                               &bytes, devices)) {
        property.mSelector = kAudioObjectPropertyName;
        for (size_t i = 0; i < bytes / sizeof(*devices); ++i) {
            CFStringRef name = NULL;
            UInt32 size = sizeof(name);
            if (AudioObjectGetPropertyData(devices[i], &property, 0, NULL, &size, &name) || !name)
                continue;
            const int match = CFEqual(name, CFSTR("BlackHole 16ch"));
            CFRelease(name);
            if (match) {
                if (target != kAudioObjectUnknown) {
                    target = kAudioObjectUnknown;
                    break;
                }
                target = devices[i];
            }
        }
    }
    free(devices);
    return target;
}

static OSStatus observe(AudioDeviceID device, const AudioTimeStamp *now,
                        const AudioBufferList *input, const AudioTimeStamp *when,
                        AudioBufferList *output, const AudioTimeStamp *out_time, void *data) {
    (void)device; (void)now; (void)out_time; (void)data;
    // Supply silence on this client's output buffers. Never route input to output.
    if (output) {
        for (UInt32 i = 0; i < output->mNumberBuffers; ++i) {
            AudioBuffer *buffer = &output->mBuffers[i];
            if (buffer->mData) memset(buffer->mData, 0, buffer->mDataByteSize);
        }
    }
    if (!input || !input->mNumberBuffers) return noErr;
    const AudioBuffer *buffer = &input->mBuffers[0];
    if (!buffer->mNumberChannels || !buffer->mData || !when ||
        !(when->mFlags & kAudioTimeStampHostTimeValid)) {
        atomic_store(&invalid, true);
        return noErr;
    }
    const float *samples = buffer->mData;
    const unsigned count = buffer->mDataByteSize / sizeof(float) / buffer->mNumberChannels;
    atomic_store(&frames, count);
    for (unsigned i = 0; i < count; ++i) {
        if (fabsf(samples[(size_t)i * buffer->mNumberChannels]) > 0.02f) {
            if (!first_host) {
                first_host = when->mHostTime;
                offset = i;
                block = count;
                marker_window = 48; // One ms covers the 24-frame marker and its boundary.
            } else if (!marker_window) {
                atomic_store(&invalid, true);
            }
        }
        if (marker_window) --marker_window;
    }
    return noErr;
}

int main(int argc, char **argv) {
    if (argc != 2 || strcmp(argv[1], "--blackhole-16ch")) {
        fputs("usage: audio_marker --blackhole-16ch\n", stderr);
        return 2;
    }
    const AudioDeviceID device = blackhole();
    AudioObjectPropertyAddress property = {kAudioDevicePropertyStreamFormat,
        kAudioObjectPropertyScopeInput, kAudioObjectPropertyElementMain};
    AudioStreamBasicDescription fmt;
    UInt32 size = sizeof(fmt);
    if (device == kAudioObjectUnknown ||
        AudioObjectGetPropertyData(device, &property, 0, NULL, &size, &fmt) ||
        fmt.mFormatID != kAudioFormatLinearPCM || fmt.mSampleRate != 48000 ||
        fmt.mBitsPerChannel != 32 || !(fmt.mFormatFlags & kAudioFormatFlagIsFloat)) {
        fputs("Need one BlackHole 16ch input at 48000 Hz, float32. No settings changed.\n", stderr);
        return 1;
    }
    signal(SIGINT, finish);
    signal(SIGTERM, finish);
    AudioDeviceIOProcID callback = NULL;
    if (AudioDeviceCreateIOProcID(device, observe, NULL, &callback)) {
        fputs("Cannot register the BlackHole observer.\n", stderr);
        return 1;
    }
    int failed = AudioDeviceStart(device, callback) != noErr;
    if (!failed) {
        for (int i = 0; !done && i < 500 && !atomic_load(&frames); ++i) usleep(10000);
        const unsigned observed = atomic_load(&frames);
        if (observed) {
            fprintf(stderr, "READY BlackHole 16ch, 48000 Hz, %u frames%s\n", observed,
                    observed == 128 ? "" : " (differs from 128-frame baseline)");
            for (int i = 0; !done && !atomic_load(&invalid) && i < 12000; ++i) usleep(10000);
        }
        failed = AudioDeviceStop(device, callback) != noErr;
    }
    if (AudioDeviceDestroyIOProcID(device, callback) || failed || !first_host || atomic_load(&invalid)) {
        fputs("Capture failed. Check Core Audio access, input format and marker isolation.\n", stderr);
        return 1;
    }
    // Read callback-owned fields only after teardown. The wall clock is diagnostic.
    const uint64_t marker = AudioConvertHostTimeToNanos(first_host) +
                            ((uint64_t)offset * 1000000000 + 24000) / 48000;
    const uint64_t now = AudioConvertHostTimeToNanos(AudioGetCurrentHostTime());
    const uint64_t wall = clock_gettime_nsec_np(CLOCK_REALTIME) - (now - marker);
    fprintf(stderr, "Marker observed in a %u-frame block.\n", block);
    puts("marker_monotonic_ns,marker_wall_ns,observer_frames");
    printf("%llu,%llu,%u\n", marker, wall, block);
    return fflush(stdout) || ferror(stdout) ? 1 : 0;
}
