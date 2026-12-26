#include "audio/muffle_dsp.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

using LADSPA_Data = float;
using LADSPA_Handle = void *;

struct LADSPA_PortRangeHint {
    int HintDescriptor;
    LADSPA_Data LowerBound;
    LADSPA_Data UpperBound;
};

struct LADSPA_Descriptor {
    unsigned long UniqueID;
    const char *Label;
    int Properties;
    const char *Name;
    const char *Maker;
    const char *Copyright;
    unsigned long PortCount;
    const int *PortDescriptors;
    const char *const *PortNames;
    const LADSPA_PortRangeHint *PortRangeHints;
    void *ImplementationData;
    LADSPA_Handle (*instantiate)(const LADSPA_Descriptor *, unsigned long);
    void (*connect_port)(LADSPA_Handle, unsigned long, LADSPA_Data *);
    void (*activate)(LADSPA_Handle);
    void (*run)(LADSPA_Handle, unsigned long);
    void (*run_adding)(LADSPA_Handle, unsigned long);
    void (*set_run_adding_gain)(LADSPA_Handle, LADSPA_Data);
    void (*deactivate)(LADSPA_Handle);
    void (*cleanup)(LADSPA_Handle);
};

// Matches the proven LADSPA descriptor values used by other PipeWire filter
// plugins: audio input/output ports plus one bounded control port.
constexpr int kPortInput = 0x9;
constexpr int kPortOutput = 0xa;
constexpr int kPortControl = 0x5;
constexpr int kHintBoundedDefaultZero = 0x203;

struct PluginState {
    unsigned long sampleRate = 48000;
    const LADSPA_Data *inL = nullptr;
    const LADSPA_Data *inR = nullptr;
    LADSPA_Data *outL = nullptr;
    LADSPA_Data *outR = nullptr;
    const LADSPA_Data *duckPort = nullptr;
    Kivi::MuffleDsp::Processor dsp;
    std::string controlPath;
    bool active = false;
    bool haveControlStat = false;
    ino_t lastIno = 0;
    off_t lastSize = 0;
    long long lastSec = 0;
    long long lastNsec = 0;

    explicit PluginState(unsigned long rate) : sampleRate(rate), dsp(rate) {
        if (const char *path = std::getenv("KIVI_MUFFLE_CONTROL"); path && *path)
            controlPath = path;
    }
};

bool readControlByte(const std::string &path, bool *active) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    unsigned char byte = 0;
    const ssize_t n = ::read(fd, &byte, 1);
    ::close(fd);
    if (n <= 0)
        return false;
    *active = byte != 0;
    return true;
}

void updateControl(PluginState *state) {
    if (!state->controlPath.empty()) {
        struct stat st {};
        if (::stat(state->controlPath.c_str(), &st) == 0) {
            const long long sec = static_cast<long long>(st.st_mtim.tv_sec);
            const long long nsec = static_cast<long long>(st.st_mtim.tv_nsec);
            const bool changed = !state->haveControlStat || st.st_ino != state->lastIno
                                 || st.st_size != state->lastSize || sec != state->lastSec
                                 || nsec != state->lastNsec;
            if (changed) {
                state->haveControlStat = true;
                state->lastIno = st.st_ino;
                state->lastSize = st.st_size;
                state->lastSec = sec;
                state->lastNsec = nsec;
                bool active = false;
                if (readControlByte(state->controlPath, &active)) {
                    if (active) {
                        state->dsp.trigger();
                    } else {
                        state->dsp.release();
                    }
                    state->active = active;
                }
                return;
            } else {
                return;
            }
        }
    }

    const bool portActive = state->duckPort && *state->duckPort > 0.5f;
    if (portActive != state->active) {
        if (portActive)
            state->dsp.trigger();
        else
            state->dsp.release();
        state->active = portActive;
    }
}

LADSPA_Handle instantiate(const LADSPA_Descriptor *, unsigned long sampleRate) {
    void *memory = ::operator new(sizeof(PluginState), std::nothrow);
    if (!memory)
        return nullptr;
    auto *state = new (memory) PluginState(sampleRate);
    return state;
}

void connectPort(LADSPA_Handle handle, unsigned long port, LADSPA_Data *data) {
    auto *state = static_cast<PluginState *>(handle);
    if (!state)
        return;
    switch (port) {
    case 0:
        state->inL = data;
        break;
    case 1:
        state->inR = data;
        break;
    case 2:
        state->outL = data;
        break;
    case 3:
        state->outR = data;
        break;
    case 4:
        state->duckPort = data;
        break;
    default:
        break;
    }
}

void activate(LADSPA_Handle handle) {
    auto *state = static_cast<PluginState *>(handle);
    if (!state)
        return;
    state->dsp.reset();
    state->active = false;
    state->haveControlStat = false;
}

void run(LADSPA_Handle handle, unsigned long frames) {
    auto *state = static_cast<PluginState *>(handle);
    if (!state || !state->inL || !state->inR || !state->outL || !state->outR)
        return;
    updateControl(state);
    state->dsp.process(state->inL, state->inR, state->outL, state->outR, frames);
}

void deactivate(LADSPA_Handle) {}

void cleanup(LADSPA_Handle handle) {
    auto *state = static_cast<PluginState *>(handle);
    if (!state)
        return;
    state->~PluginState();
    ::operator delete(state);
}

const int kPortDescriptors[] = {kPortInput, kPortInput, kPortOutput, kPortOutput, kPortControl};
const char *const kPortNames[] = {"In L", "In R", "Out L", "Out R", "Duck"};
const LADSPA_PortRangeHint kPortRangeHints[] = {
    {0, 0.0f, 0.0f},
    {0, 0.0f, 0.0f},
    {0, 0.0f, 0.0f},
    {0, 0.0f, 0.0f},
    {kHintBoundedDefaultZero, 0.0f, 1.0f},
};

// No LADSPA_PROPERTY_HARD_RT_CAPABLE: the control file is checked with POSIX
// stat/read calls, so this plugin does not claim hard real-time safety.
const LADSPA_Descriptor kDescriptor = {
    1398230343UL,
    "kivi_muffle",
    0x0,
    "Kivi Muffle",
    "Kivi",
    "MIT",
    5,
    kPortDescriptors,
    kPortNames,
    kPortRangeHints,
    nullptr,
    instantiate,
    connectPort,
    activate,
    run,
    nullptr,
    nullptr,
    deactivate,
    cleanup,
};

} // namespace

extern "C" __attribute__((visibility("default")))
const LADSPA_Descriptor *ladspa_descriptor(unsigned long index) {
    return index == 0 ? &kDescriptor : nullptr;
}
