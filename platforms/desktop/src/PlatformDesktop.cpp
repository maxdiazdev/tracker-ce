#include "PlatformDesktop.h"

#include <emscripten.h>
#include <math.h>
#include <string.h>
#include <string>

double timeUs()
{
    static const double start = emscripten_get_now();
    return (emscripten_get_now() - start) * 1000;
}

void TimerDesktop::delay(int ms)
{
    double end = timeUs() + ms * 1000.0;
    while (timeUs() < end)
    {
    }
}

//=======================================================================
// Display
//=======================================================================
void DisplayDriverDesktop::endCoProList()
{
    uint32_t frames = chip.frames;
    chip.run();
    if (chip.frames != frames)
    {
        // the chip shows a frame at the start of the next screen refresh, about 60 times a second
        constexpr double kRefreshUs = 1000000.0 / 60;
        nextFrameUs = (floor(timeUs() / kRefreshUs) + 1) * kRefreshUs;
    }
}

uint8_t DisplayDriverDesktop::isCoProEmpty()
{
    return !receiverBusy && timeUs() >= nextFrameUs;
}

void DisplayDriverDesktop::writeFontRAMG(const uint8_t* data, uint32_t size, uint32_t address)
{
    // word 36 of the font's header is the place of its pictures in the chip's memory
    std::string font((const char*)data, size);
    uint32_t pictures = address + 148;
    memcpy(&font[144], &pictures, 4);
    chip.writeRamG(address, (const uint8_t*)font.data(), size);
}

void DisplayDriverDesktop::readBackDataRAMG(uint8_t* data, uint32_t size, uint32_t address)
{
    chip.readRamG(data, size, address - 1);
    for (uint32_t i = 0; i < size / 2; i++)
    {
        std::swap(data[i], data[size - 1 - i]);
    }
}

uint8_t DisplayDriverDesktop::sendString(const char* string, uint32_t length)
{
    size_t whole = strlen(string);
    if (length == 0 || length > whole)
    {
        length = whole;
    }
    std::string padded(string, length);
    padded.resize((length / 4 + 1) * 4);
    for (size_t i = 0; i < padded.size(); i += 4)
    {
        uint32_t word;
        memcpy(&word, &padded[i], 4);
        chip.writeWord(word);
    }
    return (uint8_t)padded.size();
}

//=======================================================================
// Pads and buttons
//=======================================================================
void SwitchesDesktop::set(int index, bool press)
{
    if (index < 0 || index >= kMax || pressed[index] == press)
    {
        return;
    }
    if (press)
    {
        since[index] = (uint32_t)(timeUs() / 1000);
        repeats[index] = 0;
        callbacks[kPress](index);
        pressed[index] = true;
    }
    else
    {
        callbacks[kRelease](index);
        pressed[index] = false;
    }
}

void SwitchesDesktop::update() // repeats the hold action, faster and faster, as Keys.cpp does
{
    static constexpr int kFaster[] = { 0, 100, 190, 235, 255, 270 };
    uint32_t now = (uint32_t)(timeUs() / 1000);
    for (int i = 0; i < kMax; i++)
    {
        if (pressed[i] && (now - since[i]) > (uint32_t)(holdTime - kFaster[repeats[i]]))
        {
            if (repeats[i] < 5)
            {
                repeats[i]++;
            }
            since[i] = now;
            callbacks[kHold](i);
        }
    }
}

void SwitchesDesktop::releaseAll()
{
    for (int i = 0; i < kMax; i++)
    {
        set(i, false);
    }
}

//=======================================================================
// Settings, kept in the same file as on the SD card
//=======================================================================
static constexpr char kConfigFilePath[] = "/trackerConfig";

bool ConfigManagerDesktop::readData(int address, void* data, int size)
{
    if (!fileSystem.exists(kConfigFilePath))
    {
        return false;
    }
    auto [isOpen, file] = fileSystem.openFile(kConfigFilePath);
    if (isOpen)
    {
        fileSystem.seekFile(address, file);
        fileSystem.readFile(data, size, file);
        fileSystem.closeFile(file);
    }
    return isOpen;
}

void ConfigManagerDesktop::writeData(int address, void* data, int size)
{
    auto [isOpen, file] = fileSystem.openFile(kConfigFilePath, FileSystem::kWriteOpen);
    if (isOpen)
    {
        fileSystem.seekFile(address, file);
        fileSystem.writeFile(data, size, file);
        fileSystem.closeFile(file);
    }
}
