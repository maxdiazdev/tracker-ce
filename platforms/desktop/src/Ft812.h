#ifndef DESKTOP_FT812_H_
#define DESKTOP_FT812_H_

#include <stdint.h>
#include <vector>

// The Tracker's display chip (FT812) in software, in three parts:
//  - DisplayMemory/drawDisplayList: turns a display list into pixels
//  - CoPro: runs the commands the Tracker code sends to the chip
//  - Mirror: turns what CoPro did into commands for a second chip (the Tracker+ or the window)
// Text, gradients and other co-processor commands are expanded into plain display list words here,
// so the Tracker+ and the window draw from the same words.
namespace Ft812
{
constexpr int kWidth = 800;
constexpr int kHeight = 480;
constexpr uint32_t kRamGSize = 1024 * 1024;
constexpr uint32_t kRamDl = 0x300000;
constexpr int kDlWords = 2048;
constexpr int kHandles = 32;

struct BitmapHandle
{
    uint32_t source = 0;
    uint32_t stride = 0;
    uint32_t layoutHeight = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint8_t format = 0;
    uint8_t repeatX = 0;
    uint8_t repeatY = 0;
};

// Draws a display list into rgba (kWidth * kHeight pixels, bytes R G B A). The bitmap handles keep
// their settings from one frame to the next, as on the chip.
void drawDisplayList(
  const uint32_t* dl, int words, const uint8_t* ramG, BitmapHandle* handles, uint32_t* rgba);

// The receiving side: runs the commands made by Mirror. Used for the window.
class Receiver
{
  public:
    Receiver();
    // Whole commands only. Returns true when a new frame is ready in pixels().
    bool run(const uint32_t* words, int count);
    const uint32_t* pixels() const { return frame.data(); }

  private:
    std::vector<uint8_t> ramG;
    std::vector<uint32_t> dl;
    std::vector<uint32_t> frame;
    BitmapHandle handles[kHandles];
};

// Keeps a second chip in step, sending only the bytes that changed.
class Mirror
{
  public:
    static constexpr int kMaxCommandWords = 1000; // fits one Desktop Mode drawing (4088 bytes)

    Mirror();
    void reset(); // the other side's memory is unknown: send everything again
    void write(uint32_t address, const uint8_t* data, uint32_t size);
    void command(const uint32_t* words, int count);
    // Moves up to maxWords of whole commands to out
    int take(uint32_t* out, int maxWords);
    int pendingWords() const { return queuedWords; }

  private:
    std::vector<uint8_t> shadow;
    std::vector<uint8_t> known; // one flag for each 4 bytes
    std::vector<uint32_t> queue;
    std::vector<int> lengths;
    size_t queueRead = 0;
    size_t lengthRead = 0;
    int queuedWords = 0;
};

class CoPro
{
  public:
    static constexpr int kMirrors = 2;

    CoPro();

    void writeWord(uint32_t word) { input.push_back(word); }
    void run(); // runs the words written so far
    void writeRamG(uint32_t address, const uint8_t* data, uint32_t size);
    void readRamG(uint8_t* data, uint32_t size, uint32_t address) const;
    uint32_t displayListBytes() const { return (uint32_t)dl.size() * 4; }

    Mirror& mirror(int index) { return mirrors[index]; }
    void enableMirror(int index, bool enabled);
    bool isMirrorEnabled(int index) const { return mirrorEnabled[index]; }

    uint32_t frames = 0;          // swaps so far
    uint32_t unknownCommands = 0; // commands this file does not know, for tests
    uint32_t longestList = 0;     // words

  private:
    struct Font
    {
        uint32_t address = 0;
        uint32_t firstChar = 0;
    };

    void emit(uint32_t word);
    void text(int x, int y, int font, int options, const char* string);
    void number(int x, int y, int font, int options, int32_t value);
    void gradient(int x0, int y0, uint32_t rgb0, int x1, int y1, uint32_t rgb1);
    void setFont(uint32_t font);
    void setBitmap(uint32_t source, int format, int width, int height);
    void matrixTranslate(double x, double y);
    void matrixScale(double x, double y);
    void matrixRotate(int32_t angle);
    void setMatrix();
    void copy(uint32_t dest, uint32_t source, uint32_t size);
    void snapshot(uint32_t format, uint32_t address, int x, int y, int w, int h);
    void swap();
    void sendFrame(Mirror& mirror, const std::vector<uint32_t>& words);

    std::vector<uint32_t> input;
    std::vector<uint8_t> ramG;
    std::vector<uint8_t> written;    // one flag for each 256 bytes
    std::vector<uint32_t> dl;        // the list being built
    std::vector<uint32_t> recipe;    // the same list with CMD_APPEND kept, for the mirrors
    std::vector<uint32_t> shown;     // the list on screen
    std::vector<uint32_t> shownRecipe;
    BitmapHandle handles[kHandles];
    uint32_t handleWords[kHandles][5] = {}; // last source, layout, layout_h, size, size_h
    int currentHandle = 0;
    std::vector<int> savedHandles;
    Font fonts[kHandles];
    bool fontSet[kHandles] = {}; // the handle's last setting is a font
    int numberBase = 10;
    double matrix[6] = { 1, 0, 0, 0, 1, 0 };

    Mirror mirrors[kMirrors];
    bool mirrorEnabled[kMirrors] = {};
};
}

#endif /* DESKTOP_FT812_H_ */
