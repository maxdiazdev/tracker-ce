#ifndef INTERFACE_DESKTOPLINK_H_
#define INTERFACE_DESKTOPLINK_H_

#include <stdint.h>

// Message format shared by the Tracker and the computer in Desktop Mode. No hardware access here,
// so the same code can be compiled and tested on a computer.
//
// Frame: 0xA5 0x5A | type | length (2 bytes, low first) | payload | checksum
// The checksum is the 8-bit sum of type, length and payload. Numbers are little-endian.
namespace DesktopLink
{
constexpr uint8_t kProtocolVersion = 1;
constexpr uint8_t kSync1 = 0xA5;
constexpr uint8_t kSync2 = 0x5A;
constexpr int kFrameOverhead = 6;

// Limits of one drawing: the display chip's command buffer is 4096 bytes, 4 stay free
constexpr int kDrawHeaderSize = 4;
constexpr int kMaxDrawCommandBytes = 4088;
constexpr int kMaxPayload = kDrawHeaderSize + kMaxDrawCommandBytes;

enum DeviceMessage : uint8_t
{
    // version, pads, buttons, reserved, screen width (2), screen height (2), build id (text)
    kHello = 0x01,
    // kind (InputKind), index, state (0 release, 1 press, 2 hold), reserved, value (2, signed),
    // reserved (2), time in us (4)
    kInput = 0x02,
    // token (4), device time in us (4), damaged frames so far (4)
    kPong = 0x03,
    // time from the last pad press to the computer's sound arriving, in us (4)
    kAudioDelay = 0x04,
    // drawing number, result (DrawResult), reserved (2), time spent sending it in us (4)
    kDrawDone = 0x05,
};

enum HostMessage : uint8_t
{
    kHostHello = 0x81, // empty
    kPing = 0x82,      // token (4)
    kLights = 0x83,    // pairs: pad (0-47), level (0 off - 31)
    kDraw = 0x84,      // drawing number, reserved (3), display commands (multiple of 4 bytes)
};

enum InputKind : uint8_t
{
    kPad = 0,
    kButton = 1,
    kKnob = 2,
};

enum DrawResult : uint8_t
{
    kDrawOk = 0,
    kDrawBadSize = 1,
};

inline void putU16(uint8_t* p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

inline void putU32(uint8_t* p, uint32_t v)
{
    putU16(p, (uint16_t)v);
    putU16(p + 2, (uint16_t)(v >> 16));
}

inline uint32_t getU32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Writes a whole frame to out (length + kFrameOverhead bytes) and returns its size
int buildFrame(uint8_t* out, uint8_t type, const uint8_t* payload, int length);

class Parser
{
  public:
    // buffer: kMaxPayload bytes, holds the payload of the frame being received
    void init(uint8_t* buffer);
    // Returns true when this byte completes a valid frame: read it before the next push()
    bool push(uint8_t byte);

    uint8_t getType() const { return type; }
    int getLength() const { return length; }
    const uint8_t* getPayload() const { return payload; }
    uint32_t getErrors() const { return errors; }

  private:
    enum State : uint8_t
    {
        kWaitSync1,
        kWaitSync2,
        kReadType,
        kReadLengthLow,
        kReadLengthHigh,
        kReadPayload,
        kReadChecksum,
    };

    State state = kWaitSync1;
    uint8_t type = 0;
    uint8_t checksum = 0;
    int length = 0;
    int received = 0;
    uint8_t* payload = nullptr;
    uint32_t errors = 0;
};
}

#endif /* INTERFACE_DESKTOPLINK_H_ */
