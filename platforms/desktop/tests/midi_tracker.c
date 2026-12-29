// Stands in for the MIDI port of a Tracker+ outside Desktop Mode, on a Mac without one. Prints what
// the app sends. cc -framework CoreMIDI -framework CoreFoundation
#include <CoreMIDI/CoreMIDI.h>
#include <stdio.h>

static void received(const MIDIPacketList* list, void* context, void* source)
{
    const MIDIPacket* packet = &list->packet[0];
    for (UInt32 i = 0; i < list->numPackets; i++)
    {
        for (int k = 0; k < packet->length; k++)
        {
            printf("%02x ", packet->data[k]);
        }
        packet = MIDIPacketNext(packet);
    }
    printf("\n");
    fflush(stdout);
}

int main(void)
{
    MIDIClientRef client;
    MIDIEndpointRef port;
    OSStatus error = MIDIClientCreate(CFSTR("test"), NULL, NULL, &client);
    if (!error)
    {
        error = MIDIDestinationCreate(client, CFSTR("Tracker Plus MIDI"), received, NULL, &port);
    }
    printf(error ? "error %d\n" : "ready\n", (int)error);
    fflush(stdout);
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 60, false);
    return 0;
}
