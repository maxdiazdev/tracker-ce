#ifndef DESKTOP_PLATFORMDESKTOP_H_
#define DESKTOP_PLATFORMDESKTOP_H_

#include "ConfigManager.h"
#include "DisplayDriver.h"
#include "FileSystemDesktop.h"
#include "Ft812.h"
#include "Platform.h"
#include "desktopMode/desktopCall.h"

#include <algorithm>
#include <deque>
#include <utility>

// The Tracker+ hardware for the Mac app. Everything runs on one thread: audio and input arrive
// between two turns of the Tracker's main loop, so nothing needs interrupts or locks.

double timeUs(); // since the start of the app

class DisplayDriverDesktop final : public DisplayDriver
{
  public:
    void setPowerState(bool) override {}
    void setBrightness(int) override {}
    void setRotation(int) override {}

    // Pictures and video are not supported yet
    void getImgProps(uint32_t& addr, uint32_t& width, uint32_t& height) override
    {
        addr = width = height = 0;
    }
    void initStreamDma(uint16_t, uint16_t, uint16_t, uint8_t*, uint32_t) override {}
    bool updateStreamDma(bool) override { return true; }
    void stopStreamDma() override {}

    uint32_t getDisplayListOffset() override { return chip.displayListBytes(); }
    void IncCMDOffset(uint16_t) override {}
    void WriteData32(uint32_t data) override { chip.writeWord(data); }

    void beginCoProList() override {}
    void beginCoProListNoCheck() override {}
    void endCoProList() override;
    void awaitCoProEmpty() override {}
    uint8_t isCoProEmpty() override;
    void writeDataRAMG(const uint8_t* data, uint32_t size, uint32_t address) override
    {
        chip.writeRamG(address, data, size);
    }
    void writeFontRAMG(const uint8_t* data, uint32_t size, uint32_t address) override;
    void readDataRAMG(uint8_t* data, uint32_t size, uint32_t address) override
    {
        chip.readRamG(data, size, address);
    }
    void readBackDataRAMG(uint8_t* data, uint32_t size, uint32_t address) override;
    uint8_t sendString(const char* string, uint32_t length) override;
    void writeDataToCMD(const uint8_t*, uint32_t) override {}

    Ft812::CoPro chip;
    bool receiverBusy = false; // the Tracker+ has not drawn the last frames yet

  private:
    double nextFrameUs = 0;
};

class SwitchesDesktop final : public SwitchGroup
{
  public:
    void setHoldTime(int timeMs) override { holdTime = timeMs; }
    bool isButtonPressed(int index) override { return index < kMax && pressed[index]; }
    void setActionCallback(ActionType action, void (*callback)(uint8_t)) override
    {
        callbacks[action] = callback;
    }
    void set(int index, bool press);
    void update();
    void releaseAll();

  private:
    static constexpr int kMax = 64;
    void (*callbacks[3])(uint8_t) = {};
    bool pressed[kMax] = {};
    uint32_t since[kMax] = {};
    uint8_t repeats[kMax] = {};
    int holdTime = 333;
};

class LedsDesktop final : public Leds
{
  public:
    static constexpr int kCount = 48;
    void setLed(int index, bool enabled, int brightness) override
    {
        if (index >= 0 && index < kCount)
        {
            levels[index] = !enabled ? 0 : brightness < 0 ? 0 : brightness > 31 ? 31 : brightness;
        }
    }
    uint8_t levels[kCount] = {};
};

class TimerDesktop final : public Timer
{
  public:
    uint32_t millis() override { return (uint32_t)(uint64_t)(timeUs() / 1000); }
    uint32_t micros() override { return (uint32_t)(uint64_t)timeUs(); }
    void delay(int ms) override;
    uint32_t clockCycles() override { return (uint32_t)(uint64_t)(timeUs() * clockCyclesPerUs()); }
    uint32_t clockCyclesPerUs() override { return 600; }
};

// The sound chip: master volume and equalizer. Bass Boost and Space are not there yet, the inputs
// are not used.
class CodecDesktop final : public Sgtl5000
{
  public:
    void process(int16_t* left, int16_t* right, int count);

    void init() override {}
    void setInputType(InputType) override {}
    void setHeadphoneSource(HeadphoneSource) override {}
    void setLineInLevel(int) override {}
    void setMicGain(int) override {}
    void setHeadphoneMuted(bool) override {}
    void setMasterVolume(float volume) override;
    void setAutoVolumeEnabled(bool) override {}
    void configureAutoVolume(AutoVolumeParams*) override {}
    void setEnhanceBassEnabled(bool) override {}
    void configureEnhanceBass(EnhanceBassParams*) override {}
    void setEqualizerType(EqualizerType type) override { equalizer = type == kGraphicEqualizer; }
    void configureFiveBandEqualizer(float* values) override;
    void enableSurroundSound(bool) override {}
    void configureSurroundSound(SurroundSoundParams*) override {}
    void enableHardwareProcessor(bool) override {}

  private:
    struct Band
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        bool active = false;
        float state[2][2] = {};
    };
    Band bands[5];
    bool equalizer = false;
    float gain = 1.0f;
    float currentGain = 1.0f;
};

class RadioDesktop final : public Radio // no radio on a computer
{
  public:
    void enableLineInput(bool) override {}
    void enable(bool) override {}
    bool setFrequency(float value) override
    {
        frequency = value;
        return true;
    }
    void setSeekCallback(void (*)(void)) override {}
    void seek(SeekDirection) override {}
    void updateSeek() override {}
    bool updateRDS() override { return false; }
    float getFrequency() override { return frequency; }
    float getBaseFrequency() override { return 87.5f; }
    float getSpacing() override { return 0.1f; }
    bool isinitialized() override { return false; }
    void clearRDS() override {}
    void setRegion(Region) override {}
    bool isRegionChanged() override { return false; }
    char* getStationName() override { return stationName; }

  private:
    float frequency = 87.5f;
    char stationName[16] = "";
};

class BatteryDesktop final : public Battery
{
  public:
    void enableMonitoring() override {}
    int getLevel() override { return 100; }
    float getVoltage() override { return 4.2f; }
    bool getCharging() override { return false; }
    int getTimeTo() override { return 0; }
    bool getState() override { return true; }
    bool isEmpty() override { return false; }
};

class UsbDesktop final : public Usb
{
  public:
    void init(void) override {}
    void reset(void) override {}
    void update(void) override {}
    void setClassState(ClassType type, bool enable) override { enabled[(int)type] = enable; }
    bool getClassState(ClassType type) override { return enabled[(int)type]; }
    bool isAttached() override { return false; }

    // Desktop Mode of the Tracker+ itself, only used by the tests
    void startSerialLink(uint8_t*, uint32_t rxSize, uint8_t*, uint32_t txSize) override
    {
        rxLimit = rxSize;
        txLimit = txSize;
        rx.clear();
        tx.clear();
    }
    void stopSerialLink() override { rxLimit = txLimit = 0; }
    int readSerialLink(uint8_t* data, int size) override { return take(rx, data, size); }
    bool writeSerialLink(const uint8_t* data, int size) override
    {
        return tx.size() + size <= txLimit && put(tx, txLimit, data, size);
    }
    bool takeCall() { return std::exchange(called, false); }
    void cableMidi(uint32_t packet) { called = desktopCallReceive(&callProgress, packet) || called; }
    int cableWrite(const uint8_t* data, int size) { return put(rx, rxLimit, data, size); }
    int cableRead(uint8_t* data, int size) { return take(tx, data, size); }

  private:
    static int put(std::deque<uint8_t>& queue, uint32_t limit, const uint8_t* data, int size)
    {
        int count = std::min<int>(size, limit - std::min<uint32_t>(limit, queue.size()));
        queue.insert(queue.end(), data, data + count);
        return count;
    }
    static int take(std::deque<uint8_t>& queue, uint8_t* data, int size)
    {
        int count = std::min<int>(size, queue.size());
        std::copy_n(queue.begin(), count, data);
        queue.erase(queue.begin(), queue.begin() + count);
        return count;
    }

    bool enabled[5] = {};
    std::deque<uint8_t> rx, tx;
    uint32_t rxLimit = 0, txLimit = 0;
    uint8_t callProgress = 0;
    bool called = false;
};

class UsbAudioDesktop final : public UsbAudio // the separate tracks for a computer: not needed
{
  public:
    void beginFillData() override {}
    void fillChannelData(void*, int, int) override {}
    void finishFillData() override {}
};

template<class Base>
class SilentMidi : public Base // MIDI is left out
{
  public:
    bool isReadAvailable() override { return false; }
    void read() override {}
    void sendRealTime(Midi::MessageType) override {}
    void sendControlChange(uint8_t, uint8_t, uint8_t) override {}
    void sendProgramChange(uint8_t, uint8_t) override {}
    void sendAfterTouch(uint8_t, uint8_t) override {}
    void sendPolyPressure(uint8_t, uint8_t, uint8_t) override {}
    void sendPitchBend(int, uint8_t) override {}
    void sendNoteOn(uint8_t, uint8_t, uint8_t) override {}
    void sendNoteOff(uint8_t, uint8_t, uint8_t) override {}
};

class UsbMidiDesktop final : public SilentMidi<UsbMidi>
{
  public:
    void setReceiveActions(MidiReceiveActions*) override {}
};

class UartMidiDesktop final : public SilentMidi<UartMidi>
{
  public:
    void init() override {}
    void setReceiveActions(MidiReceiveActions*) override {}
    void setReceiveNoteOnAction(void (*)(uint8_t, uint8_t, uint8_t)) override {}
};

class EncoderDesktop final : public Encoder // the Tracker+ sends steps that are already accelerated
{
  public:
    void setAcceleration(int) override {}
    void setResolution(int) override {}
};

class CrcDesktop final : public CrcCalculator // as on the Tracker+
{
  public:
    uint32_t calculate32bitCrc(const uint8_t*, const uint16_t) override { return 0; }
};

class ConfigManagerDesktop final : public ConfigManager
{
  public:
    explicit ConfigManagerDesktop(FileSystem& fileSystem)
      : fileSystem(fileSystem)
    {
    }
    bool readData(int address, void* data, int size) override;
    void writeData(int address, void* data, int size) override;

  private:
    FileSystem& fileSystem;
};

class PlatformDesktop final : public Platform
{
  public:
    void setPowerMode(bool on) override { quitRequested = quitRequested || !on; }
    void resetMCU() override { restartRequested = true; }
    void runBootloader(char*) override {} // firmware is updated on the Tracker+ itself
    void setPowerButtonCallback(PowerButtonCallback) override {}
    bool getPowerButtonState() override { return false; }
    bool readForceStartUp() override { return true; }

    Sgtl5000* getCodecAudio() override { return &codec; }
    Radio* getRadio() override { return &radio; }
    SwitchGroup* getButtons() override { return &buttons; }
    SwitchGroup* getPads() override { return &pads; }
    Leds* getLeds() override { return &leds; }
    Battery* getBattery() override { return &battery; }
    Timer* getTimer() override { return &timer; }
    Encoder* getEncoder() override { return &encoder; }
    DisplayDriver* getDisplayDriver() override { return &display; }
    UsbAudio* getUsbAudio() override { return &usbAudio; }
    UartMidi* getUartMidi() override { return &uartMidi; }
    UsbMidi* getUsbMidi() override { return &usbMidi; }
    ConfigManager* getConfigManager() override { return &config; }
    FileSystem* getFileSystem() override { return &files; }
    CrcCalculator* getCrcCalculator() override { return &crc; }
    SystemInfo* getSystemInfo() override { return &systemInfo; }
    Usb* getUsb() override { return &usb; }

    DisplayDriverDesktop display;
    SwitchesDesktop buttons, pads;
    LedsDesktop leds;
    CodecDesktop codec;
    FileSystemDesktop files;
    UsbDesktop usb;
    bool quitRequested = false;
    bool restartRequested = false;

  private:
    RadioDesktop radio;
    BatteryDesktop battery;
    TimerDesktop timer;
    EncoderDesktop encoder;
    UsbAudioDesktop usbAudio;
    UartMidiDesktop uartMidi;
    UsbMidiDesktop usbMidi;
    ConfigManagerDesktop config{ files };
    CrcDesktop crc;
    SystemInfo systemInfo{ BUILD_ID };
};

#endif /* DESKTOP_PLATFORMDESKTOP_H_ */
