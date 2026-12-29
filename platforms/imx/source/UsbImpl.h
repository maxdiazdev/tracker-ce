#ifndef USBIMPL_H_
#define USBIMPL_H_

#include "Platform.h"
#include "composite.h"
#include "config.h"

extern "C" usb_composite_state_t g_UsbState;

class UsbImpl final : public Usb
{
  public:
    virtual void init() override;
    /**
     * This method should be called whenever any changes in enabled
     * functions are done using SetClassState method to reset USB
     * and allow enumeration of a new set of USB functions
     */
    virtual void reset(void) override;
    /**
     * For not critical USB endpoints this method should be called
     * on regular basis to handle them in non IRQ context i.e. storage and serial
     */
    virtual void update(void) override;
    /**
     * This method is responsible for enabling required USB functions.
     *
     * Midi - enabled by default and should be always enabled
     *
     * AudioIn and AudioOut - enabled by default but should be configurable
     * 	from UI and enabled based on NVM settings
     *
     * Storage - disabled by default unless develop mode is enabled. Should
     * 	be configurable from UI on demand
     *
     * Serial - disabled by default unless develop mode is enabled.
     */
    virtual void setClassState(Usb::ClassType type, bool enable) override;
    /**
     * This method retrieves whether certain USB function is enabled
     */
    virtual bool getClassState(Usb::ClassType type) override;
    /**
     * This method returns true if device is connected to a host and false when not
     */
    virtual bool isAttached() override;

    virtual void startSerialLink(uint8_t* rxBuffer,
                                 uint32_t rxSize,
                                 uint8_t* txBuffer,
                                 uint32_t txSize) override;
    virtual void stopSerialLink() override;
    virtual int readSerialLink(uint8_t* data, int maxLength) override;
    virtual bool writeSerialLink(const uint8_t* data, int length) override;

    virtual void armAudioDelay(uint32_t startUs) override;
    virtual bool takeAudioDelay(uint32_t* delayUs) override;
    /**
     * Called from the audio interrupt with every block of sound received over USB
     */
    void processAudioDelay(const int16_t* samples, int count, uint32_t nowUs);

  private:
    static constexpr int kSoundThreshold = 1000; // out of 32767
    static constexpr uint32_t kSilentBlocks = 18; // about 50 ms
    static constexpr uint32_t kMaxDelayUs = 500000;

    volatile uint32_t silentBlocks = 0;
    volatile uint32_t delayStartUs = 0;
    volatile uint32_t measuredDelayUs = 0;
    volatile bool delayArmed = false;
    volatile bool delayReady = false;
};

#endif /* USBIMPL_H_ */
