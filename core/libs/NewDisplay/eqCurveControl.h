#ifndef _EQ_CURVE_CONTROL_H_
#define _EQ_CURVE_CONTROL_H_

#include "displayControls.h"

// Sample Editor EQ: the EQ curve over the spectrum of the sample. Coordinates are pixels from
// the control's top-left corner; the Sample Editor fills them in.
struct strEqCurveData
{
    static constexpr uint8_t kPoints = 98; // one every kStep pixels
    static constexpr uint8_t kStep = 8;
    static constexpr uint8_t kGridLines = 3;
    static constexpr uint8_t kBands = 3;

    enum Spectrum
    {
        kOriginal,
        kRendered,
        kSpectrums
    };

    int16_t plotLeft;
    int16_t plotTop;
    int16_t plotBottom;
    int16_t zeroY; // 0 dB

    int16_t curveY[kPoints];
    int16_t spectrumY[kSpectrums][kPoints]; // plotBottom: nothing at that frequency
    bool showSpectrum[kSpectrums];

    int16_t bandX[kBands]; // < 0: band not drawn
    int16_t bandY[kBands];
    int8_t selectedBand; // drawn larger, -1: none

    int16_t gridX[kGridLines];
    const char* gridText[kGridLines];
};

//--------------------------------------------------------------------
class cEqCurve : public cDisplayControl
{
  public:
    cEqCurve(strControlProperties* properties);
    virtual ~cEqCurve();

    virtual void update();

    virtual void setStyle(uint32_t style);
    virtual void setText(const char* text);
    virtual void setValue(int value);
    virtual void setColors(const uint32_t* colors);
    virtual void setData(void* data);

  private:
    strEqCurveData* curve;
};

#endif
