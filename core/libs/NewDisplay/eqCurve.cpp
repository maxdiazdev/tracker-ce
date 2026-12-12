#include "FT812.h"

#include "display.h"
#include "eqCurveControl.h"

cEqCurve::cEqCurve(strControlProperties* properties)
  : cDisplayControl(controlIdEqCurve, 1)
{
    colorsCount = 0;
    colors = nullptr;
    curve = nullptr;

    if (properties == nullptr)
    {
        posX = 0;
        posY = 0;
        width = 0;
        height = 0;
        this->style = 0;
        return;
    }

    curve = (strEqCurveData*)properties->data;
    posX = properties->x;
    posY = properties->y;
    width = properties->w;
    height = properties->h;

    setStyle(properties->style);
}

cEqCurve::~cEqCurve()
{
}

//--------------------------------------------------------------------------------
void cEqCurve::setStyle(uint32_t style)
{
    this->style = style;
}

void cEqCurve::setText([[maybe_unused]] const char* text)
{
}

void cEqCurve::setValue(int value)
{
    this->value = value;
}

void cEqCurve::setColors(const uint32_t* colors)
{
    this->colors = colors;
}

void cEqCurve::setData(void* data)
{
    curve = (strEqCurveData*)data;
}

//--------------------------------------------------------------------------------
// Colours come from the theme: grid and labels as inactive bars, the spectrums as the waveform,
// the curve as the frame
void cEqCurve::update()
{
    if (curve == nullptr)
    {
        return;
    }

    const Theme& theme = display.getTheme();
    const int16_t x0 = posX + curve->plotLeft;
    const int16_t step = strEqCurveData::kStep;
    const int16_t bottom = posY + curve->plotBottom;

    // grid: 0 dB and the decades
    API_COLOR(theme.inactiveBarColors[0]);
    API_LINE_WIDTH(8);
    API_BEGIN(LINES);
    API_VERTEX2F(x0, posY + curve->zeroY);
    API_VERTEX2F(x0 + (strEqCurveData::kPoints - 1) * step, posY + curve->zeroY);
    for (uint8_t i = 0; i < strEqCurveData::kGridLines; i++)
    {
        API_VERTEX2F(x0 + curve->gridX[i], posY + curve->plotTop);
        API_VERTEX2F(x0 + curve->gridX[i], bottom);
    }
    API_END();

    const strFont& font = fonts[4]; // Font5, 12 Regular
    API_COLOR(theme.inactiveLabelsColors[0]);
    for (uint8_t i = 0; i < strEqCurveData::kGridLines; i++)
    {
        API_CMD_TEXT(x0 + curve->gridX[i], bottom + 2, font.handle, OPT_CENTERX, curve->gridText[i]);
    }

    // original spectrum: filled
    if (curve->showSpectrum[strEqCurveData::kOriginal])
    {
        API_COLOR(theme.waveformColors[1]);
        API_BEGIN(RECTS);
        for (uint8_t i = 0; i < strEqCurveData::kPoints; i++)
        {
            const int16_t y = curve->spectrumY[strEqCurveData::kOriginal][i];
            if (y < curve->plotBottom)
            {
                API_VERTEX2F(x0 + i * step - step / 2, posY + y);
                API_VERTEX2F(x0 + i * step + step / 2 - 1, bottom);
            }
        }
        API_END();
    }

    // rendered spectrum (after Preview): outline
    if (curve->showSpectrum[strEqCurveData::kRendered])
    {
        API_COLOR(theme.waveformColors[0]);
        API_LINE_WIDTH(12);
        API_BEGIN(LINE_STRIP);
        for (uint8_t i = 0; i < strEqCurveData::kPoints; i++)
        {
            API_VERTEX2F(x0 + i * step, posY + curve->spectrumY[strEqCurveData::kRendered][i]);
        }
        API_END();
    }

    // EQ curve and band centres
    API_COLOR(theme.frameColors[0]);
    API_LINE_WIDTH(24);
    API_BEGIN(LINE_STRIP);
    for (uint8_t i = 0; i < strEqCurveData::kPoints; i++)
    {
        API_VERTEX2F(x0 + i * step, posY + curve->curveY[i]);
    }
    API_END();

    for (uint8_t i = 0; i < strEqCurveData::kBands; i++)
    {
        if (curve->bandX[i] >= 0)
        {
            API_POINT_SIZE(i == curve->selectedBand ? 112 : 64);
            API_BEGIN(FTPOINTS);
            API_VERTEX2F(x0 + curve->bandX[i], posY + curve->bandY[i]);
            API_END();
        }
    }
}
