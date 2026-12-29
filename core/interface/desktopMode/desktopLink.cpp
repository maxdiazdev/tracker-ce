#include "desktopLink.h"

namespace DesktopLink
{
int buildFrame(uint8_t* out, uint8_t type, const uint8_t* payload, int length)
{
    out[0] = kSync1;
    out[1] = kSync2;
    out[2] = type;
    putU16(&out[3], (uint16_t)length);

    uint8_t sum = out[2] + out[3] + out[4];
    for (int i = 0; i < length; i++)
    {
        out[5 + i] = payload[i];
        sum += payload[i];
    }
    out[5 + length] = sum;

    return length + kFrameOverhead;
}

void Parser::init(uint8_t* buffer)
{
    payload = buffer;
    state = kWaitSync1;
    errors = 0;
}

bool Parser::push(uint8_t byte)
{
    switch (state)
    {
        case kWaitSync1:
            if (byte == kSync1)
            {
                state = kWaitSync2;
            }
            break;
        case kWaitSync2:
            if (byte == kSync2)
            {
                state = kReadType;
            }
            else if (byte != kSync1)
            {
                state = kWaitSync1;
            }
            break;
        case kReadType:
            type = byte;
            checksum = byte;
            state = kReadLengthLow;
            break;
        case kReadLengthLow:
            length = byte;
            checksum += byte;
            state = kReadLengthHigh;
            break;
        case kReadLengthHigh:
            length |= (int)byte << 8;
            checksum += byte;
            received = 0;
            if (length > kMaxPayload)
            {
                errors++;
                state = kWaitSync1;
            }
            else
            {
                state = length > 0 ? kReadPayload : kReadChecksum;
            }
            break;
        case kReadPayload:
            payload[received++] = byte;
            checksum += byte;
            if (received == length)
            {
                state = kReadChecksum;
            }
            break;
        case kReadChecksum:
            state = kWaitSync1;
            if (byte == checksum)
            {
                return true;
            }
            errors++;
            break;
    }

    return false;
}
}
