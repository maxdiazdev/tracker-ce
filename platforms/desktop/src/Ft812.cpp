#include "Ft812.h"
#include "FT81x.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace Ft812
{
namespace
{
constexpr uint32_t kCmd = 0xFFFFFF00;
// The gradient's ramp: 256 bytes, 0 to 255, at the end of the chip's memory (nothing else is there)
constexpr uint32_t kRampAddress = kRamGSize - 1024;
constexpr int kRampHandle = 15; // the chip also keeps this handle for itself

uint32_t load32(const uint8_t* p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

int bitsPerPixel(int format)
{
    switch (format)
    {
        case L1: return 1;
        case L2: return 2;
        case L4: return 4;
        case L8:
        case RGB332:
        case ARGB2: return 8;
        default: return 16;
    }
}

//=======================================================================
// Pixels
//=======================================================================
struct State
{
    uint32_t color = 0xFFFFFF; // 0xRRGGBB
    int alpha = 255;
    int pointSize = 16;
    int lineWidth = 16;
    int scissorX = 0, scissorY = 0, scissorW = 2048, scissorH = 2048;
    int blendSrc = SRC_ALPHA, blendDst = ONE_MINUS_SRC_ALPHA;
    int handle = 0, cell = 0;
    int vertexFormat = 4;
    int translateX = 0, translateY = 0; // 1/16 pixel
    int transform[6] = { 256, 0, 0, 0, 256, 0 };
    uint32_t clearColor = 0;
    int colorMask = 15;
};

inline int div255(int v)
{
    v += 128;
    return (v + (v >> 8)) >> 8;
}

inline int factor(int mode, int alpha)
{
    switch (mode)
    {
        case ZERO: return 0;
        case SRC_ALPHA: return alpha;
        case ONE_MINUS_SRC_ALPHA: return 255 - alpha;
        default: return 255; // ONE; the screen itself has no alpha
    }
}

class Painter
{
  public:
    Painter(const uint8_t* ramG, BitmapHandle* handles, uint32_t* rgba)
      : ramG(ramG)
      , handles(handles)
      , rgba(rgba)
    {
    }

    void run(const uint32_t* dl, int words);

  private:
    void updateClip()
    {
        clipX0 = std::max(0, s.scissorX);
        clipY0 = std::max(0, s.scissorY);
        clipX1 = std::min(kWidth, s.scissorX + s.scissorW);
        clipY1 = std::min(kHeight, s.scissorY + s.scissorH);
    }

    inline void pixel(int x, int y, uint32_t color, int alpha)
    {
        uint32_t& out = rgba[y * kWidth + x];
        if (alpha >= 255 && s.blendDst != ONE)
        {
            out = swizzle(color);
            return;
        }
        int fs = factor(s.blendSrc, alpha);
        int fd = factor(s.blendDst, alpha);
        int r = div255(((color >> 16) & 255) * fs) + div255((out & 255) * fd);
        int g = div255(((color >> 8) & 255) * fs) + div255(((out >> 8) & 255) * fd);
        int b = div255((color & 255) * fs) + div255(((out >> 16) & 255) * fd);
        out = std::min(r, 255) | (std::min(g, 255) << 8) | (std::min(b, 255) << 16) | 0xFF000000u;
    }

    static uint32_t swizzle(uint32_t c)
    {
        return ((c >> 16) & 255) | (c & 0xFF00) | ((c & 255) << 16) | 0xFF000000u;
    }

    void clear();
    void vertex(int x, int y); // 1/16 pixel, translation included
    void rect(int x0, int y0, int x1, int y1);
    void segment(int x0, int y0, int x1, int y1, int radius);
    void edgeStrip(int x0, int y0, int x1, int y1);
    void bitmap(int x, int y, int handle, int cell);

    const uint8_t* ramG;
    BitmapHandle* handles;
    uint32_t* rgba;
    State s;
    State stack[4];
    int stackSize = 0;
    int primitive = 0;
    bool hasPrevious = false;
    int previousX = 0, previousY = 0;
    int clipX0 = 0, clipY0 = 0, clipX1 = kWidth, clipY1 = kHeight;
};

void Painter::clear()
{
    uint32_t c = swizzle(s.clearColor);
    for (int y = clipY0; y < clipY1; y++)
    {
        for (int x = clipX0; x < clipX1; x++)
        {
            rgba[y * kWidth + x] = c;
        }
    }
}

// The width counts from the centre to the outermost drawn pixel, so a width of 16 (one pixel)
// on a whole position fills exactly that pixel
void Painter::rect(int x0, int y0, int x1, int y1)
{
    if (x0 > x1)
        std::swap(x0, x1);
    if (y0 > y1)
        std::swap(y0, y1);

    int w = s.lineWidth;
    int px0 = std::max(clipX0, (x0 - w) >> 4), px1 = std::min(clipX1 - 1, (x1 + w + 15) >> 4);
    int py0 = std::max(clipY0, (y0 - w) >> 4), py1 = std::min(clipY1 - 1, (y1 + w + 15) >> 4);
    for (int py = py0; py <= py1; py++)
    {
        int y = py * 16;
        int dy = y < y0 ? y0 - y : (y > y1 ? y - y1 : 0);
        for (int px = px0; px <= px1; px++)
        {
            int x = px * 16;
            int dx = x < x0 ? x0 - x : (x > x1 ? x - x1 : 0);
            int distance = (dx && dy) ? (int)(sqrtf((float)(dx * dx + dy * dy)) + 0.5f) : dx + dy;
            int coverage = std::min(16, w - distance);
            if (coverage > 0)
            {
                pixel(px, py, s.color, coverage == 16 ? s.alpha : (s.alpha * coverage) >> 4);
            }
        }
    }
}

void Painter::segment(int x0, int y0, int x1, int y1, int radius)
{
    if (y0 == y1 || x0 == x1)
    {
        // same shape as a rectangle without height or width
        int saved = s.lineWidth;
        s.lineWidth = radius;
        rect(x0, y0, x1, y1);
        s.lineWidth = saved;
        return;
    }

    int px0 = std::max(clipX0, (std::min(x0, x1) - radius) >> 4);
    int px1 = std::min(clipX1 - 1, (std::max(x0, x1) + radius + 15) >> 4);
    int py0 = std::max(clipY0, (std::min(y0, y1) - radius) >> 4);
    int py1 = std::min(clipY1 - 1, (std::max(y0, y1) + radius + 15) >> 4);
    float dx = x1 - x0, dy = y1 - y0;
    float inverse = 1.0f / (dx * dx + dy * dy);
    for (int py = py0; py <= py1; py++)
    {
        for (int px = px0; px <= px1; px++)
        {
            float vx = px * 16 - x0, vy = py * 16 - y0;
            float t = std::clamp((vx * dx + vy * dy) * inverse, 0.0f, 1.0f);
            float ex = vx - t * dx, ey = vy - t * dy;
            float coverage = std::min(16.0f, radius - sqrtf(ex * ex + ey * ey));
            if (coverage > 0)
            {
                pixel(px, py, s.color, (int)(s.alpha * coverage / 16));
            }
        }
    }
}

// Fills from the edge to one side of the screen
void Painter::edgeStrip(int x0, int y0, int x1, int y1)
{
    bool vertical = primitive == EDGE_STRIP_A || primitive == EDGE_STRIP_B;
    if (!vertical)
    {
        std::swap(x0, y0);
        std::swap(x1, y1);
    }
    if (x0 > x1)
    {
        std::swap(x0, x1);
        std::swap(y0, y1);
    }
    if (x0 == x1)
    {
        return;
    }
    int limit = vertical ? kWidth : kHeight;
    int depth = vertical ? kHeight : kWidth;
    bool towardsEnd = primitive == EDGE_STRIP_B || primitive == EDGE_STRIP_R;
    for (int a = std::max(0, (x0 + 15) >> 4); a < limit && a * 16 < x1; a++)
    {
        int edge = (y0 + (int)((int64_t)(a * 16 - x0) * (y1 - y0) / (x1 - x0)) + 8) >> 4;
        int from = towardsEnd ? std::max(0, edge) : 0;
        int to = towardsEnd ? depth : std::min(depth, edge);
        for (int b = from; b < to; b++)
        {
            int x = vertical ? a : b, y = vertical ? b : a;
            if (x >= clipX0 && x < clipX1 && y >= clipY0 && y < clipY1)
            {
                pixel(x, y, s.color, s.alpha);
            }
        }
    }
}

void Painter::bitmap(int x, int y, int handleIndex, int cell)
{
    const BitmapHandle& h = handles[handleIndex];
    int width = h.width ? h.width : 2048;
    int height = h.height ? h.height : 2048;
    int originX = x >> 4, originY = y >> 4;
    int px0 = std::max(clipX0, originX), px1 = std::min(clipX1, originX + width);
    int py0 = std::max(clipY0, originY), py1 = std::min(clipY1, originY + height);
    if (px0 >= px1 || py0 >= py1 || h.stride == 0 || h.layoutHeight == 0)
    {
        return;
    }

    uint32_t base = h.source + cell * h.stride * h.layoutHeight;
    int bits = bitsPerPixel(h.format);
    int layoutWidth = h.stride * 8 / bits;
    int layoutHeight = h.layoutHeight;
    const int* t = s.transform;

    for (int py = py0; py < py1; py++)
    {
        int ty = py - originY;
        for (int px = px0; px < px1; px++)
        {
            int tx = px - originX;
            int u = (t[0] * tx + t[1] * ty + t[2]) >> 8;
            int v = (t[3] * tx + t[4] * ty + t[5]) >> 8;
            if (h.repeatX)
                u = ((u % layoutWidth) + layoutWidth) % layoutWidth;
            if (h.repeatY)
                v = ((v % layoutHeight) + layoutHeight) % layoutHeight;
            if (u < 0 || v < 0 || u >= layoutWidth || v >= layoutHeight)
            {
                continue;
            }

            uint32_t address = (base + v * h.stride + (u * bits >> 3)) & (kRamGSize - 1);
            int byte = ramG[address];
            uint32_t color = s.color;
            int alpha = 255;
            switch (h.format)
            {
                case L1: alpha = ((byte >> (7 - (u & 7))) & 1) * 255; break;
                case L2: alpha = ((byte >> (6 - 2 * (u & 3))) & 3) * 85; break;
                case L4: alpha = ((u & 1) ? byte & 15 : byte >> 4) * 17; break;
                case L8: alpha = byte; break;
                case RGB332:
                    color = (((byte >> 5) * 255 / 7) << 16) | ((((byte >> 2) & 7) * 255 / 7) << 8) |
                            ((byte & 3) * 85);
                    break;
                default:
                {
                    int word = byte | (ramG[(address + 1) & (kRamGSize - 1)] << 8);
                    if (h.format == RGB565)
                    {
                        color = (((word >> 11) * 255 / 31) << 16) |
                                ((((word >> 5) & 63) * 255 / 63) << 8) | ((word & 31) * 255 / 31);
                    }
                    else if (h.format == ARGB4)
                    {
                        alpha = (word >> 12) * 17;
                        color = (((word >> 8) & 15) * 17 << 16) | (((word >> 4) & 15) * 17 << 8) |
                                ((word & 15) * 17);
                    }
                    else // ARGB1555
                    {
                        alpha = (word >> 15) * 255;
                        color = (((word >> 10) & 31) * 255 / 31 << 16) |
                                (((word >> 5) & 31) * 255 / 31 << 8) | ((word & 31) * 255 / 31);
                    }
                    break;
                }
            }
            if (s.alpha != 255)
            {
                alpha = div255(alpha * s.alpha);
            }
            if (alpha > 0 || s.blendDst == ZERO)
            {
                pixel(px, py, color, alpha);
            }
        }
    }
}

void Painter::vertex(int x, int y)
{
    switch (primitive)
    {
        case BITMAPS: bitmap(x, y, s.handle, s.cell); return;
        case FTPOINTS: segment(x, y, x, y, s.pointSize); return;
        case LINES:
        case RECTS:
            if (hasPrevious)
            {
                hasPrevious = false;
                primitive == LINES ? segment(previousX, previousY, x, y, s.lineWidth)
                                   : rect(previousX, previousY, x, y);
                return;
            }
            break;
        case LINE_STRIP:
            if (hasPrevious)
                segment(previousX, previousY, x, y, s.lineWidth);
            break;
        case EDGE_STRIP_A:
        case EDGE_STRIP_B:
        case EDGE_STRIP_L:
        case EDGE_STRIP_R:
            if (hasPrevious)
                edgeStrip(previousX, previousY, x, y);
            break;
        default: return;
    }
    hasPrevious = true;
    previousX = x;
    previousY = y;
}

int signExtend(uint32_t v, int bits)
{
    return (int)(v << (32 - bits)) >> (32 - bits);
}

void Painter::run(const uint32_t* dl, int words)
{
    for (int i = 0; i < words; i++)
    {
        uint32_t w = dl[i];
        switch (w >> 30)
        {
            case 1:
            {
                int shift = 4 - s.vertexFormat;
                vertex(signExtend(w >> 15, 15) * (1 << shift) + s.translateX,
                       signExtend(w, 15) * (1 << shift) + s.translateY);
                continue;
            }
            case 2:
            {
                int savedHandle = s.handle, savedCell = s.cell;
                s.handle = (w >> 7) & 31;
                s.cell = w & 127;
                vertex(((w >> 21) & 511) * 16 + s.translateX, ((w >> 12) & 511) * 16 + s.translateY);
                s.handle = savedHandle;
                s.cell = savedCell;
                continue;
            }
            case 3: continue;
            default: break;
        }

        BitmapHandle& h = handles[s.handle];
        switch (w >> 24)
        {
            case 0: return; // DISPLAY
            case 1: h.source = w & (kRamGSize - 1); break;
            case 2: s.clearColor = w & 0xFFFFFF; break;
            case 4: s.color = w & 0xFFFFFF; break;
            case 5: s.handle = w & 31; break;
            case 6: s.cell = w & 127; break;
            case 7:
                h.format = (w >> 19) & 31;
                h.stride = (w >> 9) & 1023;
                h.layoutHeight = w & 511;
                break;
            case 8:
                h.repeatX = (w >> 19) & 1;
                h.repeatY = (w >> 18) & 1;
                h.width = (w >> 9) & 511;
                h.height = w & 511;
                break;
            case 11:
                s.blendSrc = (w >> 3) & 7;
                s.blendDst = w & 7;
                break;
            case 13: s.pointSize = w & 8191; break;
            case 14: s.lineWidth = w & 4095; break;
            case 16: s.alpha = w & 255; break;
            case 21: s.transform[0] = signExtend(w, 17); break;
            case 22: s.transform[1] = signExtend(w, 17); break;
            case 23: s.transform[2] = signExtend(w, 24); break;
            case 24: s.transform[3] = signExtend(w, 17); break;
            case 25: s.transform[4] = signExtend(w, 17); break;
            case 26: s.transform[5] = signExtend(w, 24); break;
            case 27:
                s.scissorX = (w >> 11) & 2047;
                s.scissorY = w & 2047;
                updateClip();
                break;
            case 28:
                s.scissorW = (w >> 12) & 4095;
                s.scissorH = w & 4095;
                updateClip();
                break;
            case 31:
                primitive = w & 15;
                hasPrevious = false;
                break;
            case 33: primitive = 0; break;
            case 34:
                if (stackSize < 4)
                    stack[stackSize++] = s;
                break;
            case 35:
                s = stackSize > 0 ? stack[--stackSize] : State();
                updateClip();
                break;
            case 38:
                if (w & 4)
                    clear();
                break;
            case 39: s.vertexFormat = std::min<int>(w & 7, 4); break;
            case 40:
                h.stride = (h.stride & 511) | (((w >> 2) & 3) << 10);
                h.layoutHeight = (h.layoutHeight & 511) | ((w & 3) << 9);
                break;
            case 41:
                h.width = (h.width & 511) | (((w >> 2) & 3) << 9);
                h.height = (h.height & 511) | ((w & 3) << 9);
                break;
            case 43: s.translateX = signExtend(w, 17); break;
            case 44: s.translateY = signExtend(w, 17); break;
            default: break; // tags, stencil and alpha tests: not used by the Tracker
        }
    }
}
}

void drawDisplayList(
  const uint32_t* dl, int words, const uint8_t* ramG, BitmapHandle* handles, uint32_t* rgba)
{
    Painter(ramG, handles, rgba).run(dl, words);
}

static uint32_t fontSource(const uint8_t* ramG, uint32_t address, uint32_t firstChar)
{
    const uint8_t* metrics = &ramG[address & (kRamGSize - 1)];
    uint32_t cell = load32(metrics + 132) * load32(metrics + 140); // stride * height
    return BITMAP_SOURCE((load32(metrics + 144) - firstChar * cell) & 0x3FFFFF);
}

//=======================================================================
// Receiver
//=======================================================================
Receiver::Receiver()
  : ramG(kRamGSize)
  , frame(kWidth * kHeight, 0xFF000000u)
{
}

bool Receiver::run(const uint32_t* words, int count)
{
    bool newFrame = false;
    for (int i = 0; i < count;)
    {
        uint32_t w = words[i++];
        switch (w)
        {
            case CMD_DLSTART: dl.clear(); break;
            case CMD_MEMWRITE:
            {
                uint32_t address = words[i], size = words[i + 1];
                i += 2;
                if (address < kRamGSize && size <= kRamGSize - address &&
                    (int)((size + 3) / 4) <= count - i)
                {
                    memcpy(&ramG[address], &words[i], size);
                }
                i += (size + 3) / 4;
                break;
            }
            case CMD_APPEND:
            {
                uint32_t address = words[i], size = words[i + 1];
                i += 2;
                for (uint32_t k = 0; k + 4 <= size && address + k + 4 <= kRamGSize; k += 4)
                {
                    dl.push_back(load32(&ramG[address + k]));
                }
                break;
            }
            case CMD_SETFONT2:
                dl.push_back(BITMAP_HANDLE(words[i]));
                dl.push_back(fontSource(ramG.data(), words[i + 1], words[i + 2]));
                i += 3;
                break;
            case CMD_SWAP:
                if (dl.size() > kDlWords)
                    dl.resize(kDlWords);
                drawDisplayList(dl.data(), dl.size(), ramG.data(), handles, frame.data());
                newFrame = true;
                break;
            default: dl.push_back(w); break;
        }
    }
    return newFrame;
}

//=======================================================================
// Mirror
//=======================================================================
Mirror::Mirror()
  : shadow(kRamGSize)
  , known(kRamGSize / 4)
{
}

void Mirror::reset()
{
    std::fill(known.begin(), known.end(), 0);
    queue.clear();
    lengths.clear();
    queueRead = 0;
    lengthRead = 0;
    queuedWords = 0;
}

void Mirror::command(const uint32_t* words, int count)
{
    queue.insert(queue.end(), words, words + count);
    lengths.push_back(count);
    queuedWords += count;
}

void Mirror::write(uint32_t address, const uint8_t* data, uint32_t size)
{
    // whole words around the range; the caller's memory is read through the same range
    uint32_t words = size / 4;
    auto changed = [&](uint32_t i)
    {
        return !known[address / 4 + i] || memcmp(&shadow[address + i * 4], data + i * 4, 4) != 0;
    };

    for (uint32_t i = 0; i < words;)
    {
        if (!changed(i))
        {
            i++;
            continue;
        }
        // a new command costs 3 words, so runs less than 4 apart are sent as one
        uint32_t end = i + 1;
        for (uint32_t k = end; k < words && k - end < 4 && k - i < kMaxCommandWords - 3; k++)
        {
            if (changed(k))
                end = k + 1;
        }

        uint32_t command3[kMaxCommandWords] = { CMD_MEMWRITE, address + i * 4, (end - i) * 4 };
        memcpy(&command3[3], data + i * 4, (end - i) * 4);
        command(command3, 3 + end - i);
        memcpy(&shadow[address + i * 4], data + i * 4, (end - i) * 4);
        std::fill(&known[address / 4 + i], &known[address / 4] + end, 1);
        i = end;
    }
}

int Mirror::take(uint32_t* out, int maxWords)
{
    int taken = 0;
    while (lengthRead < lengths.size() && taken + lengths[lengthRead] <= maxWords)
    {
        int n = lengths[lengthRead++];
        memcpy(out + taken, &queue[queueRead], n * 4);
        queueRead += n;
        taken += n;
    }
    queuedWords -= taken;
    if (lengthRead == lengths.size())
    {
        queue.clear();
        lengths.clear();
        queueRead = 0;
        lengthRead = 0;
    }
    return taken;
}

//=======================================================================
// CoPro
//=======================================================================
CoPro::CoPro()
  : ramG(kRamGSize)
  , written(kRamGSize / 256)
{
    uint8_t ramp[256];
    for (int i = 0; i < 256; i++)
    {
        ramp[i] = i;
    }
    writeRamG(kRampAddress, ramp, sizeof(ramp));
}

void CoPro::emit(uint32_t w)
{
    dl.push_back(w);
    recipe.push_back(w);

    int kind = -1;
    switch (w >> 24)
    {
        case 1: kind = 0; break;
        case 5: currentHandle = w & 31; break;
        case 34: savedHandles.push_back(currentHandle); break;
        case 35:
            currentHandle = savedHandles.empty() ? 0 : savedHandles.back();
            if (!savedHandles.empty())
                savedHandles.pop_back();
            break;
        case 7: kind = 1; break;
        case 8: kind = 3; break;
        case 40: kind = 2; break;
        case 41: kind = 4; break;
    }
    if (kind >= 0)
    {
        handleWords[currentHandle][kind] = w;
        fontSet[currentHandle] = fontSet[currentHandle] && kind != 0;
        if (kind == 1 || kind == 3)
        {
            handleWords[currentHandle][kind + 1] = 0; // the high bits start again from 0
        }
    }
}

void CoPro::writeRamG(uint32_t address, const uint8_t* data, uint32_t size)
{
    if (address >= kRamGSize || size > kRamGSize - address || size == 0)
    {
        return;
    }
    memcpy(&ramG[address], data, size);
    for (uint32_t page = address / 256; page <= (address + size - 1) / 256; page++)
    {
        written[page] = 1;
    }
    uint32_t from = address & ~3u;
    uint32_t to = (address + size + 3) & ~3u;
    for (int i = 0; i < kMirrors; i++)
    {
        if (mirrorEnabled[i])
        {
            mirrors[i].write(from, &ramG[from], to - from);
        }
    }
}

void CoPro::readRamG(uint8_t* data, uint32_t size, uint32_t address) const
{
    if (address < kRamGSize && size <= kRamGSize - address)
    {
        memcpy(data, &ramG[address], size);
    }
}

void CoPro::enableMirror(int index, bool enabled)
{
    mirrorEnabled[index] = enabled;
    Mirror& m = mirrors[index];
    m.reset();
    if (!enabled)
    {
        return;
    }

    for (uint32_t page = 0; page < written.size(); page++)
    {
        if (written[page])
        {
            m.write(page * 256, &ramG[page * 256], 256);
        }
    }
    std::vector<uint32_t> words = { CLEAR_COLOR_RGB(0, 0, 0), CLEAR(1, 1, 1) };
    for (int i = 0; i < kHandles; i++)
    {
        words.push_back(BITMAP_HANDLE((uint32_t)i));
        for (uint32_t w : handleWords[i])
        {
            if (w)
                words.push_back(w);
        }
        if (fontSet[i])
        {
            words.insert(words.end(),
                         { (uint32_t)CMD_SETFONT2, (uint32_t)i, fonts[i].address, fonts[i].firstChar });
        }
    }
    words.push_back(FT_DISPLAY());
    sendFrame(m, words);
    if (!shownRecipe.empty())
    {
        sendFrame(m, shownRecipe);
    }
}

void CoPro::sendFrame(Mirror& m, const std::vector<uint32_t>& words)
{
    uint32_t w = CMD_DLSTART;
    m.command(&w, 1);
    for (size_t i = 0; i < words.size();)
    {
        int n = words[i] == CMD_APPEND ? 3 : words[i] == CMD_SETFONT2 ? 4 : 1;
        m.command(&words[i], n);
        i += n;
    }
    w = CMD_SWAP;
    m.command(&w, 1);
}

void CoPro::swap()
{
    frames++;
    longestList = std::max<uint32_t>(longestList, dl.size());
    shown = dl;
    shownRecipe = recipe;
    for (int i = 0; i < kMirrors; i++)
    {
        if (mirrorEnabled[i])
        {
            sendFrame(mirrors[i], recipe);
        }
    }
}

void CoPro::copy(uint32_t dest, uint32_t source, uint32_t size)
{
    if (size == 0)
    {
        return;
    }
    if (source >= kRamDl)
    {
        std::vector<uint32_t> words = dl;
        words.resize(kDlWords);
        uint32_t offset = source - kRamDl;
        if (offset < kDlWords * 4 && size <= kDlWords * 4 - offset)
        {
            writeRamG(dest, (const uint8_t*)words.data() + offset, size);
        }
    }
    else if (source < kRamGSize && size <= kRamGSize - source)
    {
        std::vector<uint8_t> data(&ramG[source], &ramG[source] + size);
        writeRamG(dest, data.data(), size);
    }
}

void CoPro::text(int x, int y, int font, int options, const char* string)
{
    const Font& f = fonts[font & 31];
    if ((font & 31) >= 16)
    {
        unknownCommands++; // the chip's built-in fonts: only used on screens the Mac app never shows
        return;
    }
    const uint8_t* metrics = &ramG[f.address];
    int height = load32(metrics + 140);

    int width = 0;
    for (const char* p = string; *p; p++)
    {
        width += metrics[*p & 127];
    }
    if (options & OPT_CENTERX)
        x -= width / 2;
    if (options & OPT_RIGHTX)
        x -= width;
    if (options & OPT_CENTERY)
        y -= height / 2;

    emit(BEGIN(BITMAPS));
    int translateX = 0, translateY = 0;
    for (const char* p = string; *p; p++)
    {
        int c = *p & 127;
        int advance = metrics[c];
        if (c > ' ' && advance > 0 && c >= (int)f.firstChar)
        {
            // VERTEX2II only reaches 511, so the rest of the screen needs a translation
            int wantedX = x >= 0 && x <= 511 ? 0 : x;
            int wantedY = y >= 0 && y <= 511 ? 0 : y;
            if (translateX && x - translateX >= 0 && x - translateX <= 511)
                wantedX = translateX;
            if (wantedX != translateX)
            {
                translateX = wantedX;
                emit(VERTEX_TRANSLATE_X((uint32_t)(translateX * 16)));
            }
            if (wantedY != translateY)
            {
                translateY = wantedY;
                emit(VERTEX_TRANSLATE_Y((uint32_t)(translateY * 16)));
            }
            emit(VERTEX2II((uint32_t)(x - translateX),
                           (uint32_t)(y - translateY),
                           (uint32_t)font,
                           (uint32_t)c));
        }
        x += advance;
    }
    if (translateX)
        emit(VERTEX_TRANSLATE_X(0UL));
    if (translateY)
        emit(VERTEX_TRANSLATE_Y(0UL));
    emit(END());
}

void CoPro::number(int x, int y, int font, int options, int32_t value)
{
    char digits[40];
    int position = sizeof(digits) - 1;
    digits[position] = 0;
    bool negative = (options & OPT_SIGNED) && value < 0;
    uint32_t v = negative ? 0u - (uint32_t)value : (uint32_t)value;
    int minimum = options & 15;
    do
    {
        digits[--position] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[v % numberBase];
        v /= numberBase;
        minimum--;
    } while ((v || minimum > 0) && position > 1);
    if (negative)
    {
        digits[--position] = '-';
    }
    text(x, y, font, options & ~OPT_SIGNED & ~15, &digits[position]);
}

// Along x or y (the Tracker uses no others): the first colour, with the second one drawn over it
// through the ramp
void CoPro::gradient(int x0, int y0, uint32_t rgb0, int x1, int y1, uint32_t rgb1)
{
    bool vertical = abs(y1 - y0) >= abs(x1 - x0);
    int from = vertical ? y0 : x0;
    int to = vertical ? y1 : x1;
    if (from > to)
    {
        std::swap(from, to);
        std::swap(rgb0, rgb1);
    }
    uint32_t length = std::max(1, to - from);

    emit(SAVE_CONTEXT());
    emit(BLEND_FUNC(SRC_ALPHA, ONE_MINUS_SRC_ALPHA));
    emit(LINE_WIDTH(16));
    emit(VERTEX_FORMAT(0));
    emit(COLOR_RGB(rgb0 >> 16, rgb0 >> 8, rgb0));
    emit(BEGIN(RECTS));
    emit(VERTEX2F(0, 0));
    emit(VERTEX2F(kWidth - 1, kHeight - 1));
    emit(COLOR_RGB(rgb1 >> 16, rgb1 >> 8, rgb1));
    if (to < (vertical ? kHeight : kWidth))
    {
        emit(vertical ? VERTEX2F(0, to) : VERTEX2F(to, 0));
        emit(VERTEX2F(kWidth - 1, kHeight - 1));
    }

    uint32_t w = vertical ? kWidth : length;
    uint32_t h = vertical ? length : kHeight;
    uint32_t step = 256 * 256 / length; // the 256 values over the length
    emit(BITMAP_HANDLE(kRampHandle));
    emit(BITMAP_SOURCE(kRampAddress));
    emit(vertical ? BITMAP_LAYOUT(L8, 1, 256) : BITMAP_LAYOUT(L8, 256, 1));
    emit(BITMAP_SIZE(NEAREST, REPEAT, REPEAT, w, h));
    emit(BITMAP_SIZE_H(w >> 9, h >> 9));
    emit(BITMAP_TRANSFORM_A(vertical ? 256UL : step));
    emit(BITMAP_TRANSFORM_E(vertical ? step : 256UL));
    emit(BEGIN(BITMAPS));
    emit(vertical ? VERTEX2F(0, from) : VERTEX2F(from, 0));
    emit(END());
    emit(RESTORE_CONTEXT());
}

// The chip points the handle at the font's pictures so that the cell number is the character code.
// The mirrors get the command itself.
void CoPro::setFont(uint32_t font)
{
    const Font& f = fonts[font];
    dl.push_back(BITMAP_HANDLE(font));
    dl.push_back(fontSource(ramG.data(), f.address, f.firstChar));
    recipe.insert(recipe.end(), { (uint32_t)CMD_SETFONT2, font, f.address, f.firstChar });
    currentHandle = font;
    fontSet[font] = true;
}

void CoPro::setBitmap(uint32_t source, int format, int width, int height)
{
    uint32_t stride = (width * bitsPerPixel(format) + 7) / 8;
    emit(BITMAP_SOURCE(source));
    emit(BITMAP_LAYOUT((uint32_t)format, stride, (uint32_t)height));
    emit(BITMAP_LAYOUT_H(stride >> 10, (uint32_t)height >> 9));
    emit(BITMAP_SIZE(NEAREST, BORDER, BORDER, (uint32_t)width, (uint32_t)height));
    emit(BITMAP_SIZE_H((uint32_t)width >> 9, (uint32_t)height >> 9));
}

static void multiply(double* m, const double* n) // m = m * n
{
    double r[6] = { m[0] * n[0] + m[1] * n[3], m[0] * n[1] + m[1] * n[4],
                    m[0] * n[2] + m[1] * n[5] + m[2], m[3] * n[0] + m[4] * n[3],
                    m[3] * n[1] + m[4] * n[4], m[3] * n[2] + m[4] * n[5] + m[5] };
    memcpy(m, r, sizeof(r));
}

void CoPro::matrixTranslate(double x, double y)
{
    double t[6] = { 1, 0, x, 0, 1, y };
    multiply(matrix, t);
}

void CoPro::matrixScale(double x, double y)
{
    double t[6] = { x, 0, 0, 0, y, 0 };
    multiply(matrix, t);
}

void CoPro::matrixRotate(int32_t angle) // clockwise, 65536 for a full turn
{
    double a = angle * 2 * M_PI / 65536;
    double t[6] = { cos(a), -sin(a), 0, sin(a), cos(a), 0 };
    multiply(matrix, t);
}

// The chip's registers go from the screen to the bitmap, so they hold the inverse
void CoPro::setMatrix()
{
    const double* m = matrix;
    double d = m[0] * m[4] - m[1] * m[3];
    if (d == 0)
    {
        return;
    }
    double r[6] = { m[4] / d, -m[1] / d, (m[1] * m[5] - m[2] * m[4]) / d,
                    -m[3] / d, m[0] / d, (m[2] * m[3] - m[0] * m[5]) / d };
    uint32_t v[6];
    for (int i = 0; i < 6; i++)
    {
        v[i] = (uint32_t)(int32_t)lrint(r[i] * 256);
    }
    emit(BITMAP_TRANSFORM_A(v[0]));
    emit(BITMAP_TRANSFORM_B(v[1]));
    emit(BITMAP_TRANSFORM_C(v[2]));
    emit(BITMAP_TRANSFORM_D(v[3]));
    emit(BITMAP_TRANSFORM_E(v[4]));
    emit(BITMAP_TRANSFORM_F(v[5]));
}

// Used by the Tracker's screenshots only: 32-bit pixels, x and w in half pixels as on the chip
void CoPro::snapshot(uint32_t format, uint32_t address, int x, int y, int w, int h)
{
    if (format != 0x20)
    {
        unknownCommands++;
        return;
    }
    x /= 2;
    w /= 2;
    if (address + w * h * 4 > kRamGSize || x < 0 || y < 0 || x + w > kWidth || y + h > kHeight)
    {
        return;
    }
    std::vector<uint32_t> pixels(kWidth * kHeight);
    drawDisplayList(shown.data(), shown.size(), ramG.data(), handles, pixels.data());
    for (int row = 0; row < h; row++)
    {
        for (int column = 0; column < w; column++)
        {
            uint32_t p = pixels[(y + row) * kWidth + x + column];
            uint8_t* out = &ramG[address + (row * w + column) * 4];
            out[0] = p >> 16;
            out[1] = p >> 8;
            out[2] = p;
            out[3] = 255;
        }
    }
}

void CoPro::run()
{
    size_t i = 0;
    auto next = [&]() { return i < input.size() ? input[i++] : 0u; };
    auto low = [](uint32_t v) { return (int)(int16_t)(v & 0xFFFF); };
    auto high = [](uint32_t v) { return (int)(int16_t)(v >> 16); };

    while (i < input.size())
    {
        uint32_t w = next();
        if (w < kCmd)
        {
            emit(w);
            continue;
        }
        switch (w)
        {
            case CMD_DLSTART:
                dl.clear();
                recipe.clear();
                currentHandle = 0;
                savedHandles.clear();
                break;
            case CMD_SWAP: swap(); break;
            case CMD_TEXT:
            {
                uint32_t xy = next(), fo = next();
                const char* string = (const char*)&input[i];
                size_t room = (input.size() - i) * 4;
                size_t length = strnlen(string, room);
                std::string copy(string, length);
                i += length / 4 + 1; // the end mark and the padding
                text(low(xy), high(xy), low(fo), fo >> 16, copy.c_str());
                break;
            }
            case CMD_NUMBER:
            {
                uint32_t xy = next(), fo = next(), value = next();
                number(low(xy), high(xy), low(fo), fo >> 16, value);
                break;
            }
            case CMD_SETBASE: numberBase = std::clamp<int>(next(), 2, 36); break;
            case CMD_GRADIENT:
            {
                uint32_t p0 = next(), c0 = next(), p1 = next(), c1 = next();
                gradient(low(p0), high(p0), c0, low(p1), high(p1), c1);
                break;
            }
            case CMD_APPEND:
            {
                uint32_t address = next(), size = next();
                for (uint32_t k = 0; k + 4 <= size && address + k + 4 <= kRamGSize; k += 4)
                {
                    dl.push_back(load32(&ramG[address + k]));
                }
                if (size)
                {
                    recipe.insert(recipe.end(), { (uint32_t)CMD_APPEND, address, size });
                }
                break;
            }
            case CMD_MEMWRITE:
            {
                uint32_t address = next(), size = next();
                size = std::min<uint32_t>(size, (input.size() - i) * 4);
                writeRamG(address, (const uint8_t*)&input[i], size);
                i += (size + 3) / 4;
                break;
            }
            case CMD_MEMCPY:
            {
                uint32_t dest = next(), source = next(), size = next();
                copy(dest, source, size);
                break;
            }
            case CMD_MEMZERO:
            case CMD_MEMSET:
            {
                uint32_t address = next();
                uint32_t value = w == CMD_MEMSET ? next() : 0;
                std::vector<uint8_t> data(std::min(next(), kRamGSize), (uint8_t)value);
                writeRamG(address, data.data(), data.size());
                break;
            }
            case CMD_SETFONT2:
            {
                uint32_t font = next() & 31;
                fonts[font].address = next() & (kRamGSize - 1);
                fonts[font].firstChar = next();
                setFont(font);
                break;
            }
            case CMD_SETBITMAP:
            {
                uint32_t source = next(), fw = next(), h = next();
                setBitmap(source, fw & 0xFFFF, fw >> 16, h & 0xFFFF);
                break;
            }
            case CMD_LOADIDENTITY:
            {
                const double identity[6] = { 1, 0, 0, 0, 1, 0 };
                memcpy(matrix, identity, sizeof(matrix));
                break;
            }
            case CMD_TRANSLATE:
            {
                double x = (int32_t)next() / 65536.0, y = (int32_t)next() / 65536.0;
                matrixTranslate(x, y);
                break;
            }
            case CMD_SCALE:
            {
                double x = (int32_t)next() / 65536.0, y = (int32_t)next() / 65536.0;
                matrixScale(x, y);
                break;
            }
            case CMD_ROTATE: matrixRotate(next()); break;
            case CMD_SETMATRIX: setMatrix(); break;
            case CMD_SNAPSHOT2:
            {
                uint32_t format = next(), address = next(), xy = next(), wh = next();
                snapshot(format, address, low(xy), high(xy), low(wh), high(wh));
                break;
            }
            case CMD_LOADIMAGE: // the pictures of the image viewer are not supported yet
                next();
                next();
                break;
            case CMD_GETPROPS:
                next();
                next();
                next();
                break;
            default:
                printf("Unknown display command %08x\n", w);
                unknownCommands++;
                break;
        }
    }
    input.clear();
}
}
