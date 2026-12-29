#include <UsbImpl.h>

extern "C" void USB_Init();
extern "C" void USB_Task();
extern "C" void USB_DeviceReset();
extern "C" uint8_t USB_DeviceVcomClear();
extern "C" void USB_DeviceVcomLinkStart(uint8_t* rx, uint32_t rxSize, uint8_t* tx, uint32_t txSize);
extern "C" void USB_DeviceVcomLinkStop();
extern "C" uint32_t USB_DeviceVcomLinkRead(uint8_t* data, uint32_t maxLength);
extern "C" uint8_t USB_DeviceVcomLinkWrite(const uint8_t* data, uint32_t length);

void UsbImpl::init()
{
    USB_Init();
}

void UsbImpl::reset(void)
{
    g_UsbState.isResetRequested = true;
}

void UsbImpl::update(void)
{
    USB_Task();

    if (g_UsbState.isResetRequested)
    {
        // we want VCOM to be disconnected
        if (USB_DeviceVcomClear() != 0)
        {
            g_UsbState.isResetRequested = false;
            USB_DeviceReset();
        }
    }
}

void UsbImpl::setClassState(Usb::ClassType type, bool enable)
{
    switch (type)
    {
        case Usb::ClassType::kMidi:
            g_UsbState.isMidiEnabled = enable;
            break;
        case Usb::ClassType::kAudioIn:
            g_UsbState.isAudioInEnabled = enable;
            break;
        case Usb::ClassType::kAudioOut:
            g_UsbState.isAudioOutEnabled = enable;
            break;
        case Usb::ClassType::kStorage:
            g_UsbState.isStorageEnabled = enable;
            break;
        case Usb::ClassType::kSerial:
            g_UsbState.isSerialEnabled = enable;
            break;
    }
}

bool UsbImpl::getClassState(Usb::ClassType type)
{
    bool ret = false;

    switch (type)
    {
        case Usb::ClassType::kMidi:
            ret = g_UsbState.isMidiEnabled;
            break;
        case Usb::ClassType::kAudioIn:
            ret = g_UsbState.isAudioInEnabled;
            break;
        case Usb::ClassType::kAudioOut:
            ret = g_UsbState.isAudioOutEnabled;
            break;
        case Usb::ClassType::kStorage:
            ret = g_UsbState.isStorageEnabled;
            break;
        case Usb::ClassType::kSerial:
            ret = g_UsbState.isSerialEnabled;
            break;
    }

    return ret;
}

extern "C" usb_device_composite_struct_t g_composite;

bool UsbImpl::isAttached()
{
    return g_composite.attach;
}

void UsbImpl::startSerialLink(uint8_t* rxBuffer,
                              uint32_t rxSize,
                              uint8_t* txBuffer,
                              uint32_t txSize)
{
    delayArmed = false;
    delayReady = false;
    USB_DeviceVcomLinkStart(rxBuffer, rxSize, txBuffer, txSize);
}

void UsbImpl::stopSerialLink()
{
    delayArmed = false;
    USB_DeviceVcomLinkStop();
}

int UsbImpl::readSerialLink(uint8_t* data, int maxLength)
{
    return USB_DeviceVcomLinkRead(data, maxLength);
}

bool UsbImpl::writeSerialLink(const uint8_t* data, int length)
{
    return USB_DeviceVcomLinkWrite(data, length) != 0;
}

void UsbImpl::armAudioDelay(uint32_t startUs)
{
    if (delayArmed || delayReady || silentBlocks < kSilentBlocks)
    {
        return;
    }
    delayStartUs = startUs;
    delayArmed = true;
}

bool UsbImpl::takeAudioDelay(uint32_t* delayUs)
{
    if (!delayReady)
    {
        return false;
    }
    *delayUs = measuredDelayUs;
    delayReady = false;
    return true;
}

void UsbImpl::processAudioDelay(const int16_t* samples, int count, uint32_t nowUs)
{
    bool silent = true;
    for (int i = 0; i < count; i++)
    {
        if (samples[i] > kSoundThreshold || samples[i] < -kSoundThreshold)
        {
            silent = false;
            break;
        }
    }

    silentBlocks = silent ? silentBlocks + 1 : 0;

    if (!delayArmed)
    {
        return;
    }

    uint32_t delayUs = nowUs - delayStartUs;
    if (!silent)
    {
        measuredDelayUs = delayUs;
        delayReady = true;
        delayArmed = false;
    }
    else if (delayUs > kMaxDelayUs)
    {
        delayArmed = false;
    }
}
