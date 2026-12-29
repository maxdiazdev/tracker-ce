#ifndef INTERFACE_DESKTOPMODE_H_
#define INTERFACE_DESKTOPMODE_H_

#include "desktopLink.h"
#include "displayStructs.h"

#include <stdint.h>

class Platform;

// Desktop Mode (Tracker+ only): the Tracker+ becomes the screen, controls and audio output of an
// app on the computer. Input goes out and drawings and pad lights come in over USB serial, the
// computer's sound over USB audio. Entered from Config > USB, left with Shift + Config (hold).
// It is also entered when the Mac app calls (desktopCall.h) while the Tracker+ is not in use, and
// then left again when the app is gone. After Shift + Config it stays out until the app was closed
// or the cable was unplugged.
class DesktopMode
{
  public:
    void start(Platform* platform);
    void stop();
    void update();
    bool isActive() const { return active; }

    void onPad(uint8_t pad, uint8_t state);
    void onButton(uint8_t button, uint8_t state);
    void onKnob(int16_t value);

  private:
    static constexpr uint32_t kHostTimeoutMs = 3000;
    static constexpr uint32_t kDisplayIdleTimeoutMs = 200;
    static constexpr int kPadsCount = 48;
    static constexpr int kButtonsCount = 33;

    void setInputHandlers();
    void showWaitingScreen();
    void resumeDisplay();
    void readMessages();
    void handleMessage();
    void setHostConnected(bool connected);
    void setLights(const uint8_t* pairs, int length);
    void clearLights();
    bool draw();
    void sendInput(uint8_t kind, uint8_t index, uint8_t state, int16_t value, uint32_t timeUs);
    void send(uint8_t type, const uint8_t* payload, int length);

    Platform* platform = nullptr;
    DesktopLink::Parser parser;

    bool active = false;
    bool exitRequested = false;
    bool hostConnected = false;
    bool drawPending = false;
    uint32_t drawPendingSinceMs = 0;
    uint32_t lastHostMessageMs = 0;

    bool wasAudioOutEnabled = false;

    hControl titleControl = -1;
    hControl infoControl = -1;
};

extern DesktopMode desktopMode;

#endif /* INTERFACE_DESKTOPMODE_H_ */
