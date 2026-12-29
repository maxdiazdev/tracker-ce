#include "Ft812.h"

#include <emscripten.h>

static Ft812::Receiver receiver;
static uint32_t words[4096]; // larger than one drawing for the Tracker+

extern "C"
{
    EMSCRIPTEN_KEEPALIVE uint32_t* sc_buffer() { return words; }
    // Runs the commands in the buffer. Returns the picture if there is a new one: 800x480, RGBA.
    EMSCRIPTEN_KEEPALIVE const uint32_t* sc_run(int count)
    {
        return receiver.run(words, count) ? receiver.pixels() : nullptr;
    }
}
