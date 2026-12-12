// Sample Editor EQ: the EQ curve drawn over the spectrum of the selection, above the labels. The original spectrum is analysed when the EQ screen opens; the rendered one after
// Preview has processed the selection, until a parameter changes.

#include "sampleEditor/sampleEditor.h"
#include "mtEffectEQ.h"
#include "mtSampleEditorEngine.h"
#include "util_math.h"

#include "AudioStream.h"
#include "mtAudioEngine.h"
#include <algorithm>
#include <cmath>
#include <cr_section_macros.h>
#include <utility>

__NOINIT(EXTERNAL_RAM) strEqCurveData cSampleEditor::eqCurveData;
extern uint8_t externalRamScratchBuff[];

namespace
{
constexpr float kMinFreq = 20.0f;
constexpr float kDecades = 3.0f; // 20 Hz .. 20 kHz
constexpr float kCurveRangeDb = 15.0f; // the curve spans +-15 dB
constexpr float kSpectrumRangeDb = 60.0f; // the spectrum spans its loudest point -60 dB
constexpr int16_t kPlotLeft =
  (800 - 2 - (strEqCurveData::kPoints - 1) * strEqCurveData::kStep) / 2; // centred
constexpr int16_t kPlotTop = 8;
constexpr int16_t kLabelsHeight = 18;

// spectrum analysis: frames of kFftSize samples (~11 Hz per bin, for the low band), Hann window,
// power averaged over up to kMaxFrames frames spread over the selection
constexpr uint16_t kFftSize = 4096;
constexpr uint8_t kFftBits = 12;
constexpr uint8_t kMaxFrames = 16;
constexpr float kTwoPi = 6.28318530718f; // float: the FPU has no double precision

// The analysis buffers borrow the shared scratch memory for the length of one analysis, as the
// SD preview, the file browsers, plugin effects and export do: none of them runs on the EQ
// screen (the SD preview is stopped first). Nothing is kept there between analyses.
constexpr uint32_t kScratchOffset = 384 * 1024; // past the SD preview's 320 KB, for margin
float* fftRe;
float* fftIm;
float* fftWindow;
float* fftCos;
float* fftSin;
float* fftPower;
constexpr uint32_t kScratchBytes =
  sizeof(float) * (3 * kFftSize + 2 * (kFftSize / 2) + (kFftSize / 2 + 1));
static_assert(kScratchOffset + kScratchBytes <= SHARED_SCRATCH_MEMORY_SIZE,
              "EQ spectrum buffers exceed the shared scratch memory");

float pointFreq(float point)
{
    return kMinFreq * powf(10.0f, kDecades * point / (strEqCurveData::kPoints - 1));
}

int16_t freqX(float freq)
{
    const float x = log10f(freq / kMinFreq) / kDecades * (strEqCurveData::kPoints - 1) *
                    strEqCurveData::kStep;
    return (int16_t)(x + 0.5f);
}

void prepareFftBuffers()
{
    float* next = reinterpret_cast<float*>(externalRamScratchBuff + kScratchOffset);
    fftRe = next;
    next += kFftSize;
    fftIm = next;
    next += kFftSize;
    fftWindow = next;
    next += kFftSize;
    fftCos = next;
    next += kFftSize / 2;
    fftSin = next;
    next += kFftSize / 2;
    fftPower = next;

    for (uint16_t i = 0; i < kFftSize; i++)
    {
        fftWindow[i] = 0.5f - 0.5f * cosf(kTwoPi * i / (kFftSize - 1));
    }
    for (uint16_t i = 0; i < kFftSize / 2; i++)
    {
        fftCos[i] = cosf(kTwoPi * i / kFftSize);
        fftSin[i] = -sinf(kTwoPi * i / kFftSize);
    }
}

// in-place radix-2 FFT of fftRe/fftIm
void runFft()
{
    for (uint16_t i = 0; i < kFftSize; i++)
    {
        uint16_t j = 0;
        for (uint8_t bit = 0; bit < kFftBits; bit++)
        {
            j |= ((i >> bit) & 1) << (kFftBits - 1 - bit);
        }
        if (j > i)
        {
            float t = fftRe[i];
            fftRe[i] = fftRe[j];
            fftRe[j] = t;
            t = fftIm[i];
            fftIm[i] = fftIm[j];
            fftIm[j] = t;
        }
    }

    for (uint16_t size = 2; size <= kFftSize; size <<= 1)
    {
        const uint16_t half = size / 2;
        const uint16_t twiddleStep = kFftSize / size;
        for (uint16_t start = 0; start < kFftSize; start += size)
        {
            for (uint16_t k = 0; k < half; k++)
            {
                const float wr = fftCos[k * twiddleStep];
                const float wi = fftSin[k * twiddleStep];
                const uint16_t a = start + k;
                const uint16_t b = a + half;
                const float tr = fftRe[b] * wr - fftIm[b] * wi;
                const float ti = fftRe[b] * wi + fftIm[b] * wr;
                fftRe[b] = fftRe[a] - tr;
                fftIm[b] = fftIm[a] - ti;
                fftRe[a] += tr;
                fftIm[a] += ti;
            }
        }
    }
}

// adds the windowed power of kFftSize samples from data (zero-padded past length) to fftPower
void addFramePower(const int16_t* data, uint32_t length)
{
    for (uint16_t i = 0; i < kFftSize; i++)
    {
        const float sample = (i < length) ? data[i] / 32768.0f : 0.0f;
        fftRe[i] = sample * fftWindow[i];
        fftIm[i] = 0.0f;
    }
    runFft();
    for (uint16_t i = 0; i <= kFftSize / 2; i++)
    {
        fftPower[i] += fftRe[i] * fftRe[i] + fftIm[i] * fftIm[i];
    }
}

// the power around freq: the loudest bin between the neighbouring points, or the two nearest
// bins interpolated where the points are closer than one bin
float powerAtPoint(uint8_t point)
{
    const float binHz = AUDIO_SAMPLE_RATE_EXACT / kFftSize;
    const float lo = pointFreq(point - 0.5f) / binHz;
    const float hi = pointFreq(point + 0.5f) / binHz;
    const float centre = pointFreq(point) / binHz;

    if (hi - lo < 1.0f || (uint16_t)ceilf(lo) > (uint16_t)floorf(hi))
    {
        const uint16_t below = (uint16_t)centre;
        if (below >= kFftSize / 2)
        {
            return fftPower[kFftSize / 2];
        }
        const float t = centre - below;
        return fftPower[below] * (1.0f - t) + fftPower[below + 1] * t;
    }

    float loudest = 0.0f;
    const uint16_t last = std::min<uint16_t>((uint16_t)floorf(hi), kFftSize / 2);
    for (uint16_t i = (uint16_t)ceilf(lo); i <= last; i++)
    {
        loudest = std::max(loudest, fftPower[i]);
    }
    return loudest;
}
} // namespace

bool cSampleEditor::isEqCurveShown()
{
    return currentEffectIdx == editorEffectEQ && screenType == effectScreen;
}

void cSampleEditor::showEqCurve()
{
    eqCurveData.plotLeft = kPlotLeft;
    eqCurveData.plotTop = kPlotTop;
    eqCurveData.plotBottom = 394 - kLabelsHeight;
    eqCurveData.zeroY = (eqCurveData.plotTop + eqCurveData.plotBottom) / 2;

    static const char* const kGridText[strEqCurveData::kGridLines] = { "100", "1k", "10k" };
    static const float kGridFreq[strEqCurveData::kGridLines] = { 100.0f, 1000.0f, 10000.0f };
    for (uint8_t i = 0; i < strEqCurveData::kGridLines; i++)
    {
        eqCurveData.gridX[i] = freqX(kGridFreq[i]);
        eqCurveData.gridText[i] = kGridText[i];
    }

    analyseEqSpectrum(strEqCurveData::kOriginal);
    eqCurveData.showSpectrum[strEqCurveData::kRendered] = false;
    if (currentEffect->isDataProcessed())
    {
        analyseEqSpectrum(strEqCurveData::kRendered);
    }

    display.setControlShow(eqCurve);
    refreshEqCurve();
}

void cSampleEditor::hideEqCurve()
{
    display.setControlHide(eqCurve);
    display.refreshControl(eqCurve);
}

void cSampleEditor::refreshEqCurve()
{
    const float pxPerDb = (eqCurveData.plotBottom - eqCurveData.plotTop) / (2 * kCurveRangeDb);
    auto dbToY = [&](float db) {
        const float y = eqCurveData.zeroY - db * pxPerDb;
        return (int16_t)clamp<float>(y, eqCurveData.plotTop, eqCurveData.plotBottom);
    };

    for (uint8_t i = 0; i < strEqCurveData::kPoints; i++)
    {
        eqCurveData.curveY[i] = dbToY(sampleEditorEQ.getResponseDb(pointFreq(i)));
    }

    const float* parameter = effectDisplayParamsToAdjust[editorEffectEQ].parameter;
    static const uint8_t kFreqParam[strEqCurveData::kBands] = { mtEffectEQ::FREQ_LOW,
                                                                mtEffectEQ::FREQ_MID,
                                                                mtEffectEQ::FREQ_HIGH };
    for (uint8_t i = 0; i < strEqCurveData::kBands; i++)
    {
        const float freq = parameter[kFreqParam[i]];
        eqCurveData.bandX[i] = freqX(freq);
        eqCurveData.bandY[i] = dbToY(sampleEditorEQ.getResponseDb(freq));
    }

    // the selected parameter's band (the EQ's parameters go Level, Freq, Width per band)
    const int selected = getSelectedParameterIdx();
    eqCurveData.selectedBand = (selected >= 0) ? selected / 3 : -1;

    display.refreshControl(eqCurve);
}

void cSampleEditor::analyseEqSpectrum(strEqCurveData::Spectrum which)
{
    // the selection: of the sample for the original, as processed by Preview for the rendered
    const int16_t* data[mtEffect::kChannels];
    uint32_t length;
    if (which == strEqCurveData::kOriginal)
    {
        const uint32_t areaLength = currentEffect->getLengthToPolyphonicPlay();
        uint16_t a = selection.startPoint;
        uint16_t b = selection.endPoint;
        if (a > b)
        {
            std::swap(a, b);
        }
        const uint32_t start = (uint32_t)((uint32_t)a * (float)areaLength / MAX_16BIT);
        const uint32_t end = (uint32_t)((uint32_t)b * (float)areaLength / MAX_16BIT);
        length = (end > start) ? end - start : 0;
        for (int ch = 0; ch < mtEffect::kChannels; ch++)
        {
            int16_t* area = currentEffect->getAddresToPolyphonicPlay((mtEffect::Channel)ch);
            data[ch] = (area != nullptr) ? area + start : nullptr;
        }
    }
    else
    {
        length = currentEffect->getSampleLengthToPreview();
        for (int ch = 0; ch < mtEffect::kChannels; ch++)
        {
            data[ch] = currentEffect->getSampleAddresToPreview((mtEffect::Channel)ch);
        }
    }

    const uint8_t instrument = mtProject.values.lastUsedInstrument;
    const bool stereo = instrument < kSampleInstrumentsCount &&
                        mtProject.sampleMemory[instrument].isStereo;
    const int channels = (stereo && mtEffect::kChannels > 1) ? 2 : 1;

    if (length == 0 || data[0] == nullptr)
    {
        eqCurveData.showSpectrum[which] = false;
        return;
    }

    engine.getSdPlayer()->stop(); // the SD preview streams through the same memory
    prepareFftBuffers();
    for (uint16_t i = 0; i <= kFftSize / 2; i++)
    {
        fftPower[i] = 0.0f;
    }

    // up to kMaxFrames frames spread evenly over the selection
    const uint32_t frames =
      (length <= kFftSize)
        ? 1
        : std::min<uint32_t>(kMaxFrames, (length - kFftSize) / (kFftSize / 2) + 1);
    for (uint32_t f = 0; f < frames; f++)
    {
        const uint32_t offset = (frames > 1) ? (uint32_t)((uint64_t)f * (length - kFftSize) / (frames - 1)) : 0;
        for (int ch = 0; ch < channels; ch++)
        {
            if (data[ch] != nullptr)
            {
                addFramePower(data[ch] + offset, length - offset);
            }
        }
    }

    float pointDb[strEqCurveData::kPoints];
    float loudestDb = -200.0f;
    for (uint8_t i = 0; i < strEqCurveData::kPoints; i++)
    {
        pointDb[i] = 10.0f * log10f(powerAtPoint(i) + 1e-12f);
        loudestDb = std::max(loudestDb, pointDb[i]);
    }

    // both spectrums share the original's scale, so the rendered one shows what the EQ changed
    if (which == strEqCurveData::kOriginal)
    {
        eqSpectrumRefDb = loudestDb;
    }

    const float pxPerDb = (eqCurveData.plotBottom - eqCurveData.plotTop) / kSpectrumRangeDb;
    for (uint8_t i = 0; i < strEqCurveData::kPoints; i++)
    {
        const float y = eqCurveData.plotTop + (eqSpectrumRefDb - pointDb[i]) * pxPerDb;
        eqCurveData.spectrumY[which][i] =
          (int16_t)clamp<float>(y, eqCurveData.plotTop, eqCurveData.plotBottom);
    }
    eqCurveData.showSpectrum[which] = true;
}
