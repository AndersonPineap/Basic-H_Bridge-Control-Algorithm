// Adapted from Mecanum_Chassis/Algorithm/App/connection_display.cpp.
#include "screen.hpp"
#include "i2c.h"
#include <algorithm>

namespace bridge {
namespace {
constexpr uint32_t retryPeriodMs = 1000;
constexpr uint32_t transferTimeoutMs = 5;
constexpr std::size_t chunkSize = 32;
constexpr std::size_t pageCount = oledHeight / 8;
uint16_t address = 0;
uint32_t lastProbe = 0;
bool probed = false;
bool displayOn = false;
bool screenKnown = false;
bool framePending = false;
uint32_t lastAnimationFrame = 0;
OledFrame frame{};
OledFrame screenContents{};
std::size_t nextPage = 0;
std::size_t offset = 0;
std::size_t endOffset = 0;

// NRST only resets the MCU. A powered SSD1306 may still be holding SDA
// after an interrupted ACK. Release it with up to nine clocks and a STOP.
void recoverBus()
{
    constexpr uint32_t scl = GPIO_PIN_10, sda = GPIO_PIN_11;
    if (!__HAL_I2C_GET_FLAG(&hi2c2,I2C_FLAG_BUSY) &&
        (GPIOB->IDR & (scl|sda)) == (scl|sda)) return;
    __HAL_I2C_DISABLE(&hi2c2);
    GPIO_InitTypeDef pins{};
    pins.Pin = scl | sda;
    pins.Mode = GPIO_MODE_OUTPUT_OD;
    pins.Speed = GPIO_SPEED_FREQ_HIGH;
    GPIOB->BSRR = pins.Pin;
    HAL_GPIO_Init(GPIOB,&pins);
    auto delay = [] { for (int i=0; i<360; ++i) __NOP(); };
    delay();
    for (int i=0; i<9 && !(GPIOB->IDR & sda) && (GPIOB->IDR & scl); ++i) {
        GPIOB->BRR = scl;
        delay();
        GPIOB->BSRR = scl;
        delay();
    }
    GPIOB->BRR = sda;
    delay();
    GPIOB->BRR = scl;
    delay();
    GPIOB->BSRR = scl;
    delay();
    GPIOB->BSRR = sda;
    delay();
    pins.Mode = GPIO_MODE_AF_OD;
    HAL_GPIO_Init(GPIOB,&pins);
    // HAL init pulses SWRST. The existing handle retains the bus settings.
    HAL_I2C_Init(&hi2c2);
}

bool write(uint16_t device, uint8_t* bytes, std::size_t size)
{
    return !__HAL_I2C_GET_FLAG(&hi2c2, I2C_FLAG_BUSY)
        && HAL_I2C_Master_Transmit(&hi2c2, device, bytes, static_cast<uint16_t>(size),
                                   transferTimeoutMs) == HAL_OK;
}

void probeDisplay(uint32_t now)
{
    if (probed && now - lastProbe < retryPeriodMs) {
        return;
    }
    probed = true;
    lastProbe = now;
    recoverBus();
    uint8_t init[] = {
        0x00,               // I2C command stream
        0xae, 0xd5, 0x80,   // Display off, clock
        0xa8, oledHeight - 1, 0xd3, 0x00, 0x40, // Multiplex, offset, start line
        0x8d, 0x14, 0x20, 0x00, // Internal charge pump, horizontal addressing
        0xa1, 0xc8, 0xda, 0x12, // Segment and COM mapping for 128×64
        0x81, 0x7f, 0xd9, 0xf1, 0xdb, 0x40, // Contrast, precharge, VCOMH
        0x2e, 0xa4, 0xa6,   // Stop scroll, RAM image, normal polarity
    };
    for (uint16_t candidate : {0x3c, 0x3d}) {
        const uint16_t target = candidate << 1; // HAL expects the shifted address.
        if (write(target, init, sizeof(init))) {
            address = target;
            displayOn = false;
            screenKnown = false;
            framePending = false;
            return;
        }
    }
}

void setWindow(uint8_t firstColumn, uint8_t lastColumn, uint8_t firstPage, uint8_t lastPage)
{
    uint8_t window[] = {0x00, 0x21, firstColumn, lastColumn, 0x22, firstPage, lastPage};
    if (!write(address, window, sizeof(window))) {
        address = 0;
    }
}

void beginFrame()
{
    framePending = true;
    nextPage = 0;
    offset = endOffset = 0;
    if (!screenKnown) {
        // OLED RAM can still contain the old screen when only the MCU is reset.
        setWindow(0, oledWidth - 1, 0, pageCount - 1);
        endOffset = frame.size();
        nextPage = pageCount;
    }
}

void serviceFrame()
{
    if (offset < endOffset) {
        uint8_t packet[1 + chunkSize] = {0x40};
        const std::size_t count = std::min(chunkSize, endOffset - offset);
        std::copy_n(frame.data() + offset, count, packet + 1);
        if (write(address, packet, count + 1)) {
            offset += count;
        } else {
            address = 0;
        }
        return;
    }

    // Send a single changed span per page. The main loop handles one I2C
    // transaction at a time, leaving time for control on the 400 kHz bus.
    while (nextPage < pageCount) {
        const auto page = nextPage++;
        const auto pageStart = page * oledWidth;
        auto first = pageStart;
        auto last = pageStart + oledWidth;
        while (first < last && frame[first] == screenContents[first]) {
            ++first;
        }
        if (first == last) {
            continue;
        }
        while (frame[last - 1] == screenContents[last - 1]) {
            --last;
        }
        setWindow(first - pageStart, last - pageStart - 1, page, page);
        offset = first;
        endOffset = last;
        return;
    }
    screenContents = frame;
    screenKnown = true;
    framePending = false;
}

}

void display(const View& v)
{
    if (!address) {
        if (!v.boot || v.now-v.stageAt >= 60) probeDisplay(v.now);
        return;
    }
    if (framePending) { serviceFrame(); return; }
    if (screenKnown && !displayOn) {
        uint8_t on[] = {0,0xaf};
        displayOn = write(address,on,sizeof(on));
        if (!displayOn) address = 0;
        return;
    }
    if (screenKnown && v.now-lastAnimationFrame < 33) return;
    lastAnimationFrame = v.now;
    render(frame,v);
    if (!screenKnown || frame != screenContents) beginFrame();
}
} // namespace bridge
