#ifndef INTERFACE_DESKTOPCALL_H_
#define INTERFACE_DESKTOPCALL_H_

#include <stdbool.h>
#include <stdint.h>

// The call of the Mac app: "enter Desktop Mode". It comes in over USB MIDI, the only connection that
// is there before Desktop Mode, as a system exclusive message with the ID for private use (0x7D):
//   F0 7D 'T' '+' 'D' 'E' 'S' 'K' F7
// Used by the USB interrupt (C) and by the tests.
#define DESKTOP_CALL_PACKETS 3

// Takes one USB MIDI packet. Returns true when it completes the call. progress: start with 0.
static inline bool desktopCallReceive(uint8_t* progress, uint32_t packet)
{
    static const uint32_t kCall[DESKTOP_CALL_PACKETS] = { 0x547DF004, 0x45442B04, 0xF74B5307 };

    packet &= 0xFFFFFF0F; // without the cable number
    if ((packet & 0x0F) == 0x0F)
    {
        return false; // clock and other single bytes may come in between
    }
    if (packet != kCall[*progress])
    {
        *progress = (packet == kCall[0]) ? 1 : 0;
        return false;
    }
    if (++*progress < DESKTOP_CALL_PACKETS)
    {
        return false;
    }
    *progress = 0;
    return true;
}

#ifdef __cplusplus
extern "C"
{
#endif

    // Supplied by the USB code: true once after a call
    bool takeDesktopCall(void);

#ifdef __cplusplus
}
#endif

#endif /* INTERFACE_DESKTOPCALL_H_ */
