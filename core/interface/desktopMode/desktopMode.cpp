#include "desktopMode/desktopMode.h"

DesktopMode desktopMode;

#if defined(PLATFORM_IMX) && !defined(TRACKER_MINI)

#include "Platform.h"
#include "ThemeManager.h"
#include "core/interface.h"
#include "desktopMode/desktopCall.h"
#include "display.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "mtPadsBacklight.h"
#include "mtSequencer.h"
#include "mtStructs.h"

#include <string.h>

using namespace DesktopLink;

extern uint8_t externalRamScratchBuff[];

// The buffers borrow the shared scratch memory while the mode is on, as the SD preview, the file
// browsers and export do: none of them runs meanwhile (the SD preview is stopped on entry).
namespace
{
constexpr uint32_t kScratchOffset = 384 * 1024; // past the SD preview's 320 KB, for margin
constexpr uint32_t kPayloadBytes = 4096;
constexpr uint32_t kRxBytes = 16 * 1024;
constexpr uint32_t kTxBytes = 4 * 1024;
constexpr uint32_t kScratchBytes = kPayloadBytes + kRxBytes + kTxBytes;

static_assert(kMaxPayload <= (int)kPayloadBytes, "the payload buffer holds the largest frame");
static_assert(kScratchOffset + kScratchBytes <= SHARED_SCRATCH_MEMORY_SIZE,
              "Desktop Mode buffers exceed the shared scratch memory");

constexpr int kMaxSentPayload = 64;

const char* const kTitleText = "Desktop Mode";
const char* const kInfoText = {
    "Waiting for computer. Open the Tracker Desktop app on the Mac. "
    "To exit, hold Shift and Config."
};

void functPads(uint8_t pad, uint8_t state, int16_t)
{
    desktopMode.onPad(pad, state);
}

void functButtons(uint8_t button, uint8_t state)
{
    desktopMode.onButton(button, state);
}

void functKnob(int16_t value)
{
    desktopMode.onKnob(value);
}

constexpr uint32_t kLeaveTimeoutMs = 10000;
bool enteredByCall = false;
bool hostSeen = false; // since the mode was entered
bool stayOut = false;  // calls are not answered
uint32_t lastCallMs = 0;

// Enters the mode when the Mac app calls and the Tracker+ is not in use
void answerCall()
{
    Platform* platform = mtInterface.getPlatform();
    if (platform == nullptr || !takeDesktopCall())
    {
        return;
    }

    // The app calls about once a second. A pause means that it was closed or unplugged.
    uint32_t nowMs = platform->getTimer()->millis();
    if ((nowMs - lastCallMs) > kLeaveTimeoutMs)
    {
        stayOut = false;
    }
    lastCallMs = nowMs;

    if (stayOut || !mtInterface.isReadyForDesktopMode())
    {
        return;
    }

    mtInterface.handleDesktopMode(1);
    enteredByCall = true;
    // The project stays open. Save the latest changes now instead of in up to 10 s.
    newFileManager.autosaveProjectStruct_ASAP();
}
}

void DesktopMode::start(Platform* platform)
{
    this->platform = platform;

    sequencer.stop();
    engine.getSdPlayer()->stop();

    uint8_t* buffer = externalRamScratchBuff + kScratchOffset;
    parser.init(buffer);

    active = true;
    exitRequested = false;
    enteredByCall = false;
    hostSeen = false;
    lastHostMessageMs = platform->getTimer()->millis();
    hostConnected = false;
    drawPending = false;

    Usb* usb = platform->getUsb();
    wasAudioOutEnabled = usb->getClassState(Usb::ClassType::kAudioOut);
    usb->startSerialLink(
      buffer + kPayloadBytes, kRxBytes, buffer + kPayloadBytes + kRxBytes, kTxBytes);
    usb->setClassState(Usb::ClassType::kSerial, true);
    usb->setClassState(Usb::ClassType::kAudioOut, true);
    usb->reset();

    engine.setOutputSource(audioEngine::OutputSourceType::kUsbInput);

    clearLights();
    setInputHandlers();
    showWaitingScreen();
}

void DesktopMode::stop()
{
    active = false;
    stayOut = true;
    lastCallMs = platform->getTimer()->millis();
    hostConnected = false;
    drawPending = false;

    clearLights();
    resumeDisplay();
    display.destroyControl(infoControl);
    display.destroyControl(titleControl);
    infoControl = -1;
    titleControl = -1;

    Usb* usb = platform->getUsb();
    usb->stopSerialLink();
    takeDesktopCall(); // forget a call that came in while the mode was on
    usb->setClassState(Usb::ClassType::kSerial, false);
    usb->setClassState(Usb::ClassType::kAudioOut, wasAudioOutEnabled);
    engine.refreshOutputSourceOutsideTheRecorder();
    usb->reset();
}

void DesktopMode::update()
{
    if (!active)
    {
        answerCall();
        return;
    }

    if (exitRequested)
    {
        exitRequested = false;
        mtInterface.handleDesktopMode(0);
        return;
    }

    readMessages();

    if (hostConnected && (platform->getTimer()->millis() - lastHostMessageMs) > kHostTimeoutMs)
    {
        setHostConnected(false);
    }

    if (enteredByCall && !hostConnected &&
        (platform->getTimer()->millis() - lastHostMessageMs) > kLeaveTimeoutMs)
    {
        mtInterface.handleDesktopMode(0);
        // Come back when the app calls again, unless it never got through
        stayOut = !hostSeen;
        return;
    }

    uint32_t delayUs = 0;
    if (platform->getUsb()->takeAudioDelay(&delayUs))
    {
        uint8_t payload[4];
        putU32(payload, delayUs);
        send(kAudioDelay, payload, sizeof(payload));
    }
}

//=======================================================================
// Input
//=======================================================================
void DesktopMode::setInputHandlers()
{
    InputProcessor* ip = mtInterface.ip;

    for (int i = 0; i < kButtonsCount; i++)
    {
        ip->setButtonObj(i, functButtons);
    }
    ip->setPotObj(interfacePot0, functKnob, false);
    ip->setPadsGlobal(functPads);
}

void DesktopMode::onPad(uint8_t pad, uint8_t state)
{
    uint32_t timeUs = platform->getTimer()->micros();

    if (state == buttonPress && hostConnected)
    {
        platform->getUsb()->armAudioDelay(timeUs);
    }
    sendInput(kPad, pad, state, 0, timeUs);
}

void DesktopMode::onButton(uint8_t button, uint8_t state)
{
    if (button == interfaceButtonConfig && state == buttonHold &&
        platform->getButtons()->isButtonPressed(interfaceButtonShift))
    {
        exitRequested = true;
        return;
    }
    sendInput(kButton, button, state, 0, platform->getTimer()->micros());
}

void DesktopMode::onKnob(int16_t value)
{
    sendInput(kKnob, 0, 0, value, platform->getTimer()->micros());
}

void DesktopMode::sendInput(
  uint8_t kind, uint8_t index, uint8_t state, int16_t value, uint32_t timeUs)
{
    uint8_t payload[12] = { kind, index, state, 0 };
    putU16(&payload[4], (uint16_t)value);
    putU32(&payload[8], timeUs);
    send(kInput, payload, sizeof(payload));
}

//=======================================================================
// Messages
//=======================================================================
void DesktopMode::send(uint8_t type, const uint8_t* payload, int length)
{
    if (!hostConnected)
    {
        return;
    }

    uint8_t frame[kMaxSentPayload + kFrameOverhead];
    int size = buildFrame(frame, type, payload, length);
    platform->getUsb()->writeSerialLink(frame, size);
}

void DesktopMode::readMessages()
{
    Usb* usb = platform->getUsb();

    // A drawing waits for the display chip: later messages stay in the USB buffer until then
    if (drawPending && !draw())
    {
        return;
    }

    uint8_t byte;
    while (usb->readSerialLink(&byte, 1) == 1)
    {
        if (parser.push(byte))
        {
            handleMessage();
            if (drawPending && !draw())
            {
                return;
            }
        }
    }
}

void DesktopMode::handleMessage()
{
    const uint8_t* payload = parser.getPayload();
    int length = parser.getLength();

    lastHostMessageMs = platform->getTimer()->millis();

    switch (parser.getType())
    {
        case kHostHello:
        {
            setHostConnected(true);
            hostSeen = true;

            const char* buildId = platform->getSystemInfo()->buildId;
            int idLength = strlen(buildId);
            if (idLength > kMaxSentPayload - 8)
            {
                idLength = kMaxSentPayload - 8;
            }
            uint8_t hello[kMaxSentPayload] = { kProtocolVersion, kPadsCount, kButtonsCount, 0 };
            putU16(&hello[4], 800);
            putU16(&hello[6], 480);
            memcpy(&hello[8], buildId, idLength);
            send(kHello, hello, 8 + idLength);
            break;
        }
        case kPing:
        {
            if (length != 4)
            {
                break;
            }
            uint8_t pong[12];
            memcpy(pong, payload, 4);
            putU32(&pong[4], platform->getTimer()->micros());
            putU32(&pong[8], parser.getErrors());
            send(kPong, pong, sizeof(pong));
            break;
        }
        case kLights:
            if (hostConnected)
            {
                setLights(payload, length);
            }
            break;
        case kDraw:
            if (hostConnected && length >= kDrawHeaderSize)
            {
                drawPending = true;
                drawPendingSinceMs = lastHostMessageMs;
            }
            break;
        default: break;
    }
}

void DesktopMode::setHostConnected(bool connected)
{
    if (connected == hostConnected)
    {
        return;
    }

    hostConnected = connected;

    if (!connected)
    {
        drawPending = false;
        clearLights();
        // back to the waiting screen
        resumeDisplay();
        display.refreshControl(titleControl);
        display.refreshControl(infoControl);
    }
}

//=======================================================================
// Lights and screen
//=======================================================================
void DesktopMode::setLights(const uint8_t* pairs, int length)
{
    for (int i = 0; i + 1 < length; i += 2)
    {
        if (pairs[i] < kPadsCount)
        {
            padsBacklight.setFrontLayer(pairs[i + 1] > 0, pairs[i + 1], pairs[i]);
        }
    }
}

void DesktopMode::clearLights()
{
    padsBacklight.clearGlobalPads(1, 1, 0);
}

void DesktopMode::resumeDisplay()
{
    if (display.isPaused())
    {
        // the computer's drawings use the same display memory, maybe with another font
        ThemeManager::applyFont(ThemeManager::getCurrentFontIndex());
        display.setPaused(false);
    }
    display.resetControlQueue();
}

void DesktopMode::showWaitingScreen()
{
    strControlProperties prop;
    prop.x = 400;
    prop.y = 240;
    prop.w = 240;
    prop.h = 25;
    prop.colors = display.getTheme().noSdInfoTextColors;
    prop.style = (controlStyleCenterY | controlStyleCenterX | controlStyleShow);
    prop.text = kTitleText;
    titleControl = display.createControl<cSimpleText>(&prop);
    display.refreshControl(titleControl);

    prop.style = controlStyleFont1 | controlStyleShow;
    prop.colors = display.getTheme().configItemEditorTextLabelColors;
    prop.value = 3;
    prop.x = 100;
    prop.y = 300;
    prop.w = 600;
    prop.h = 100;
    prop.text = kInfoText;
    infoControl = display.createControl<cTextBox>(&prop);
    display.refreshControl(infoControl);
}

// Hands the drawing to the display chip. Returns false while the chip is still busy.
bool DesktopMode::draw()
{
    DisplayDriver* driver = display.getDisplayDriver();
    Timer* timer = platform->getTimer();

    if (!display.isPaused())
    {
        // let the Tracker finish its own drawing before the computer takes over
        if (!display.isIdle() && (timer->millis() - drawPendingSinceMs) < kDisplayIdleTimeoutMs)
        {
            return false;
        }
        display.resetControlQueue();
        display.setPaused(true);
    }

    if (!driver->isCoProEmpty())
    {
        return false;
    }

    const uint8_t* payload = parser.getPayload();
    const uint8_t* commands = payload + kDrawHeaderSize;
    int bytes = parser.getLength() - kDrawHeaderSize;
    uint8_t result = kDrawBadSize;
    uint32_t startUs = timer->micros();

    if (bytes > 0 && bytes % 4 == 0)
    {
        driver->beginCoProListNoCheck();
        for (int i = 0; i < bytes; i += 4)
        {
            driver->WriteData32(getU32(commands + i));
        }
        driver->IncCMDOffset(bytes);
        driver->endCoProList();
        result = kDrawOk;
    }

    drawPending = false;

    uint8_t done[8] = { payload[0], result };
    putU32(&done[4], timer->micros() - startUs);
    send(kDrawDone, done, sizeof(done));

    return true;
}

#else

// Not available on the Original Tracker and the Mini
void DesktopMode::start(Platform*)
{
}
void DesktopMode::stop()
{
}
void DesktopMode::update()
{
}
void DesktopMode::onPad(uint8_t, uint8_t)
{
}
void DesktopMode::onButton(uint8_t, uint8_t)
{
}
void DesktopMode::onKnob(int16_t)
{
}

#endif
