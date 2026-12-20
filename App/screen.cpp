#include "screen.hpp"
#include "fault.hpp"
#include "oled_startup.hpp"
#include <algorithm>
#include "Fonts/bridge_font.inc"

namespace bridge {
namespace {
// U8g2 font format: the 23-byte header precedes the byte and Unicode glyph tables.
// https://github.com/olikraus/u8g2/wiki/u8g2fontformat
constexpr std::size_t fontHeaderSize = 23;
constexpr std::size_t unicodeOffsetField = 21;
constexpr std::size_t zeroRunBits = 2;
constexpr std::size_t oneRunBits = 3;
constexpr std::size_t widthBits = 4;
constexpr std::size_t heightBits = 5;
constexpr std::size_t xOffsetBits = 6;
constexpr std::size_t yOffsetBits = 7;
constexpr std::size_t advanceBits = 8;

unsigned bigEndianWord(const std::uint8_t* bytes)
{
    return (static_cast<unsigned>(bytes[0]) << 8) | bytes[1];
}

struct Glyph {
    const std::uint8_t* data;
    std::size_t size;
};

Glyph findGlyph(char32_t character)
{
    const bool unicode = character > 0xff;
    const std::size_t codeBytes = unicode ? 2 : 1;
    const std::size_t entryHeader = codeBytes + 1;
    std::size_t position = fontHeaderSize;
    if (unicode) {
        position += bigEndianWord(bridge_font + unicodeOffsetField);
        if (position + 2 > bridge_font_size) {
            return {};
        }
        // The first jump is past the index to the start of the sorted glyph records.
        position += bigEndianWord(bridge_font + position);
    }
    while (position + entryHeader <= bridge_font_size) {
        const auto* entry = bridge_font + position;
        const unsigned code = unicode ? bigEndianWord(entry) : entry[0];
        const std::size_t size = entry[codeBytes];
        if (code == 0 || code > character || size <= entryHeader
            || size > bridge_font_size - position) {
            break;
        }
        if (code == character) {
            return {entry + entryHeader, size - entryHeader};
        }
        position += size;
    }
    return {};
}

class GlyphBits {
public:
    explicit GlyphBits(Glyph glyph) : glyph_(glyph) {}

    int read(unsigned width)
    {
        int value = 0;
        for (unsigned bit = 0; bit < width && position_ / 8 < glyph_.size; ++bit, ++position_) {
            value |= ((glyph_.data[position_ / 8] >> (position_ % 8)) & 1) << bit;
        }
        return value;
    }

    int readSigned(unsigned width)
    {
        return read(width) - (1 << (width - 1));
    }

private:
    Glyph glyph_;
    std::size_t position_ = 0;
};

void fillRect(OledFrame& frame, int x, int y, int width, int height)
{
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            setOledPixel(frame, x + column, y + row);
        }
    }
}

int drawGlyph(OledFrame& frame, int x, int baseline, char32_t character, int scale = 1)
{
    const auto glyph = findGlyph(character);
    if (!glyph.data) {
        return 0;
    }
    GlyphBits bits(glyph);
    const int width = bits.read(bridge_font[widthBits]);
    const int height = bits.read(bridge_font[heightBits]);
    x += scale * bits.readSigned(bridge_font[xOffsetBits]);
    const int top = baseline - scale * (height + bits.readSigned(bridge_font[yOffsetBits]));
    const int advance = bits.readSigned(bridge_font[advanceBits]);
    const int area = width * height;
    for (int position = 0; position < area;) {
        const int blank = bits.read(bridge_font[zeroRunBits]);
        const int ink = bits.read(bridge_font[oneRunBits]);
        if (blank + ink == 0) {
            break;
        }
        do {
            position += blank;
            for (int end = position + ink; position < end && position < area; ++position) {
                fillRect(frame, x + scale * (position % width), top + scale * (position / width),
                         scale, scale);
            }
        } while (bits.read(1) && position < area);
    }
    return scale * advance;
}

int text(OledFrame& frame, int x, int baseline, const char32_t* string, int scale = 1)
{
    for (; *string; ++string) {
        x += drawGlyph(frame, x, baseline, *string, scale);
    }
    return x;
}

void invert(OledFrame& f,int x,int y,int w,int h)
{
    for (int j=y;j<y+h;++j)
        for (int i=x;i<x+w;++i)
            f[(j/8)*128+i] ^= 1u<<(j%8);
}

// Quarter-wave table. One revolution is 60 steps, zero at twelve o'clock.
constexpr int sine[16] = {0,27,53,79,104,128,150,171,190,207,222,234,243,250,255,256};
int radial(int tick,int radius)
{
    tick = (tick+120)%60;
    const int a = tick%30;
    const int n = (sine[a<=15 ? a : 30-a]*radius+128)/256;
    return tick<30 ? n : -n;
}

void dot(OledFrame& f,int x,int y,int tick,int radius,int size)
{
    x += radial(tick,radius);
    y -= radial(tick+15,radius);
    for (int j=-size;j<=size;++j)
        for (int i=-size;i<=size;++i)
            if (i*i+j*j<=size*size) setOledPixel(f,x+i,y+j);
}

void percent(OledFrame& f, int x, int y, int n)
{
    if (n>=10) drawGlyph(f,x,y,U'0'+n/10,2);
    drawGlyph(f,x+12,y,U'0'+n%10,2);
    drawGlyph(f,x+24,y,U'%',2);
}

const char32_t* label(const View& v)
{
    if (v.phase == Phase::Brake || v.held) return U"刹车";
    if (v.phase == Phase::Charge) return U"预充";
    if (v.phase == Phase::Run) return v.reverse ? U"反转" : U"正转";
    return v.cooling ? U"缓停" : U"待机";
}

void editor(OledFrame& f,const View& v)
{
    for (int i=0;i<60;++i) {
        const int r = i%5 ? 28 : 26;
        for (int j=r;j<=29;++j) dot(f,31,31,i,j,0);
        if (i*100 < v.target*60) dot(f,31,31,i,25,2);
    }
    dot(f,31,31,(v.target*60+50)/100,25,3);
    percent(f,13,39,v.target);
    text(f,72,15,U"连动调速");
    invert(f,67,2,58,17);
    text(f,84,37,label(v));
    text(f,72,58,U"按下退出");
}

void loading(OledFrame& f,const View& v)
{
    const auto elapsed = v.now-v.stageAt;
    for (int i=0;i<12;++i)
        dot(f,24,28,(int(elapsed/35)-i)*5,14,i<2?3:i<6?2:1);
    text(f,53,25,v.mode == ModeId::Can ? U"切换至 CAN" : U"切换至点动");
    text(f,53,44,v.phase == Phase::Brake ? U"正在刹车" : U"请稍候");
    fillRect(f,4,56,120,1);
    fillRect(f,4,54,120*elapsed/switchMs,4);
}

void alarm(OledFrame& f,const View& v)
{
    const char32_t* title = U"控制超时";
    const char32_t* tip = U"检查后复位";
    int x = 16;
    switch (v.fault) {
    case Fault::Stall: title = U"电机堵转"; break;
    case Fault::Timeout: title = U"通信超时"; tip = U"需清故障"; break;
    case Fault::Bus: title = U"总线异常"; break;
    case Fault::Direction: title = U"换向保护"; break;
    case Fault::Overflow: title = U"接收溢出"; tip = U"需清故障"; break;
    case Fault::Voltage: title = U"供电欠压"; break;
    case Fault::Watchdog: title = U"看门狗复位"; x = 4; break;
    case Fault::Pwm: title = U"驱动异常"; break;
    case Fault::Clock: title = U"时钟故障"; break;
    default: break;
    }
    const int id = static_cast<int>(v.fault);
    char32_t code[] = {U'E',char32_t(U'0'+id/10),char32_t(U'0'+id%10),0};
    text(f,6,12,code);
    text(f,62,12,U"驱动已关闭");
    invert(f,0,0,128,16);
    text(f,x,41,title,2);
    if (requiresLocalAck(v.fault)) {
        if (v.canAcknowledge) text(f,20,58,U"长按刹车 2s");
        else text(f,16,58,U"松开按键并等待");
        fillRect(f,4,62,120*v.heldMs/acknowledgeMs,2);
    } else text(f,tip[0]==U'需' ? 40:34,60,tip);
}

void dashboard(OledFrame& f,const View& v)
{
    const bool can = v.mode == ModeId::Can;
    const bool jog = v.mode == ModeId::Jog;
    text(f,can?9:6,12,can ? U"CAN" : jog ? U"点动" : U"连动");
    invert(f,0,0,36,16);
    if (can) text(f,52,12,v.moving()? U"远程运行" : v.armed? U"等待指令" : U"等待握手");
    else if (!jog) text(f,61,12,U"按旋钮调速");
    else {
        const uint32_t tenths = v.moving()? (jogMs-(v.now-v.runAt)+99)/100 : 30;
        text(f,53,12,v.moving() ? U"剩余" : U"定时");
        char32_t t[] = {char32_t(U'0'+tenths/10),U'.',char32_t(U'0'+tenths%10),U's',0};
        text(f,92,12,t);
    }

    for (int i=0;i<60;++i) dot(f,16,33,i,13,0);
    if (v.moving()) {
        const int dir = v.reverse ? -1 : 1;
        for (int i=0;i<9;++i) fillRect(f,16+dir*(i-4),26+i*7/9,1,15-2*(i*7/9));
        dot(f,16,33,dir*int((v.now/14)%60),13,2);
    } else if (v.phase==Phase::Brake || v.held) {
        fillRect(f,11,27,4,13);
        fillRect(f,18,27,4,13);
    } else fillRect(f,11,28,11,11);
    text(f,37,38,label(v));
    percent(f,85,41,v.target);

    const char32_t* note = nullptr;
    switch (v.notice) {
    case Notice::Unsupported: note = U"此模式不支持调速"; break;
    case Notice::StopFirst: note = U"停稳后重选方向"; break;
    case Notice::Conflict: note = U"方向冲突"; break;
    case Notice::Zero: note = U"请先设置占空比"; break;
    case Notice::LocalLocked: note = U"请使用 CAN 控制"; break;
    default: break;
    }
    if (note) {
        text(f,7,61,note);
        invert(f,0,48,128,16);
    } else {
        text(f,1,60,U"PWM");
        for (int i=0;i<20;++i)
            fillRect(f,28+5*i, i*50<v.duty ? 51:54,4,i*50<v.duty ? 9:3);
    }
}
} // namespace

void render(OledFrame& frame, const View& v)
{
    frame.fill(0);
    if (v.fault != Fault::None) { alarm(frame,v); return; }
    if (v.boot) {
        const uint32_t age = v.now-v.stageAt;
        if (age < oledStartupIntroMs) renderOledStartupFrame(frame,age);
        else {
            const uint32_t spin = age-oledStartupIntroMs;
            renderOledLoadingFrame(frame,std::min<uint32_t>(spin,200),spin>200 ? spin-200 : 0);
        }
    } else if (v.switching) loading(frame,v);
    else if (v.editing) editor(frame,v);
    else dashboard(frame,v);
}
} // namespace bridge
