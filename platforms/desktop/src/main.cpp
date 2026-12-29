// What the app calls. All functions are called from one thread.
#include "PlatformDesktop.h"
#include "Tracker.h"
#include "config.h"
#include "fileManager.h"

#include <algorithm>
#include <emscripten.h>
#include <math.h>
#include <stdarg.h>
#include <string.h>

void onPotChange(uint8_t n, int16_t value);
void onButtonPush(uint8_t n);
void onButtonRelease(uint8_t n);
void onButtonHold(uint8_t n);
void onPadPush(uint8_t n);
void onPadRelease(uint8_t n);
void onPadHold(uint8_t n);

static constexpr int kAudioBlockSamples = 128;
static PlatformDesktop* platform;
static Tracker* tracker;
static bool outputEnabled = true;

//=======================================================================
// Called by the Tracker code
//=======================================================================
void enableAudioInterrupt() {}
void disableAudioInterrupt() {}
void muteAudioOutByKey()
{
    outputEnabled = false;
}
void unmuteAudioOutByKey()
{
    outputEnabled = true;
}
uint8_t isAudioOutMuted()
{
    return !outputEnabled;
}

int16_t sin_q15(int16_t x) // a full turn is 32768, as arm_sin_q15
{
    float value = sinf(x * (float)(2 * M_PI / 32768)) * 32768;
    return (int16_t)std::clamp(lrintf(value), -32768l, 32767l);
}

void _debuglog(const char* msg)
{
    printf("%s\n", msg);
}
void _debuglogf(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
}

//=======================================================================
// Called by the app
//=======================================================================
extern "C"
{
    EMSCRIPTEN_KEEPALIVE void td_init(const char* folder)
    {
        platform = new PlatformDesktop;
        platform->files.init(folder);
        platform->display.chip.enableMirror(0, true);

        tracker = Tracker::getInstance();
        tracker->getStartDisplayFunc()(platform);

        platform->buttons.setActionCallback(SwitchGroup::kPress, onButtonPush);
        platform->buttons.setActionCallback(SwitchGroup::kRelease, onButtonRelease);
        platform->buttons.setActionCallback(SwitchGroup::kHold, onButtonHold);
        platform->pads.setActionCallback(SwitchGroup::kPress, onPadPush);
        platform->pads.setActionCallback(SwitchGroup::kRelease, onPadRelease);
        platform->pads.setActionCallback(SwitchGroup::kHold, onPadHold);
        tracker->init(platform);
    }

    // One turn of the main loop. Returns 1 to quit the app, 2 to start the Tracker again.
    EMSCRIPTEN_KEEPALIVE int td_update()
    {
        platform->buttons.update();
        platform->pads.update();
        tracker->update();
        return platform->quitRequested ? 1 : platform->restartRequested ? 2 : 0;
    }

    // Saves the work in progress to the Workspace folder, as the Tracker does when it is turned off.
    // Call between two updates until it returns 1.
    EMSCRIPTEN_KEEPALIVE int td_save_work()
    {
        if (newFileManager.getStatus() != fmIdle)
        {
            return 0; // still saving, or busy with something else
        }
        return !newFileManager.saveProjectToWorkspace(); // false: nothing left to save
    }

    // Makes 128 samples: left, right, left, right... input holds the same number, or is null
    EMSCRIPTEN_KEEPALIVE const int16_t* td_audio(const int16_t* input)
    {
        static int16_t left[kAudioBlockSamples], right[kAudioBlockSamples];
        static int16_t out[2 * kAudioBlockSamples], in[2 * kAudioBlockSamples];
        static uint32_t usbInput[kAudioBlockSamples];

        memset(left, 0, sizeof(left));
        memset(right, 0, sizeof(right));
        tracker->updateAudioBuffers(left, right, kAudioBlockSamples);
        platform->codec.process(left, right, kAudioBlockSamples);
        if (input)
        {
            memcpy(in, input, sizeof(in));
        }
        else
        {
            memset(in, 0, sizeof(in));
        }
        tracker->updateInputAudioBuffers(in, usbInput, kAudioBlockSamples);

        for (int i = 0; i < kAudioBlockSamples; i++)
        {
            out[2 * i] = outputEnabled ? left[i] : 0;
            out[2 * i + 1] = outputEnabled ? right[i] : 0;
        }
        return out;
    }

    // kind, index and value as in DesktopLink::InputKind; state 0 release, 1 press
    EMSCRIPTEN_KEEPALIVE void td_input(int kind, int index, int state, int value)
    {
        switch (kind)
        {
            case 0: platform->pads.set(index, state != 0); break;
            case 1: platform->buttons.set(index, state != 0); break;
            case 2: onPotChange(index, value); break;
        }
    }

    EMSCRIPTEN_KEEPALIVE void td_release_all()
    {
        platform->pads.releaseAll();
        platform->buttons.releaseAll();
    }

    // Display commands for the window (0) or the Tracker+ (1). Turning a mirror on sends everything.
    EMSCRIPTEN_KEEPALIVE void td_mirror_enable(int index, int enabled)
    {
        platform->display.chip.enableMirror(index, enabled != 0);
    }
    EMSCRIPTEN_KEEPALIVE int td_mirror_take(int index, uint32_t* out, int maxWords)
    {
        return platform->display.chip.mirror(index).take(out, maxWords);
    }
    EMSCRIPTEN_KEEPALIVE int td_mirror_pending(int index)
    {
        return platform->display.chip.mirror(index).pendingWords();
    }
    EMSCRIPTEN_KEEPALIVE void td_display_busy(int busy)
    {
        platform->display.receiverBusy = busy != 0;
    }

    EMSCRIPTEN_KEEPALIVE const uint8_t* td_leds()
    {
        return platform->leds.levels;
    }

    // For the tests
    EMSCRIPTEN_KEEPALIVE uint32_t td_stat(int which)
    {
        const Ft812::CoPro& chip = platform->display.chip;
        return which == 0 ? chip.frames : which == 1 ? chip.unknownCommands : chip.longestList;
    }

    // The other end of the Tracker+'s USB cable, for the tests: this same code can play the Tracker+
    // in Desktop Mode
    EMSCRIPTEN_KEEPALIVE int td_link_write(const uint8_t* data, int size)
    {
        return platform->usb.cableWrite(data, size);
    }
    bool takeDesktopCall()
    {
        return platform->usb.takeCall();
    }
    EMSCRIPTEN_KEEPALIVE void td_link_midi(uint32_t packet)
    {
        platform->usb.cableMidi(packet);
    }
    EMSCRIPTEN_KEEPALIVE int td_link_read(uint8_t* data, int size)
    {
        return platform->usb.cableRead(data, size);
    }
}
