#include "screen.hpp"
#include <cstdio>
using namespace bridge;

int main()
{
    Controller c;
    c.init(0,0);
    Input in{};
    OledFrame frame;
    auto out = std::fopen("build/host/preview.raw","wb");
    if (!out) return 1;
    for (unsigned t=0; t<14500; ++t) {
        in.keys = 0;
        auto press = [&](unsigned at, int key) {
            if (t>=at && t<at+60) in.keys |= key;
        };
        press(3550,Dial);
        press(4900,Forward);
        press(8640,Start);
        press(9000,Reverse);
        press(9580,Dial);
        if (t>=9900 && t<10600 && t%100==0) in.encoder+=2;
        press(10900,Dial);
        press(11400,Mode);
        press(12400,Dial);
        in.lowVoltage = t==13700;
        c.tick(t,in);
        if (t%40==0) {
            render(frame,c.view());
            std::fwrite(frame.data(),1,frame.size(),out);
        }
    }
    std::fclose(out);
    out = std::fopen("build/host/alarms.raw","wb");
    if (!out) return 1;
    for (auto code : {Fault::Voltage,Fault::Watchdog,Fault::Pwm,Fault::Clock}) {
        View v{};
        v.fault = code;
        v.canAcknowledge = code==Fault::Watchdog;
        v.heldMs = v.canAcknowledge ? 1250 : 0;
        render(frame,v);
        std::fwrite(frame.data(),1,frame.size(),out);
    }
    std::fclose(out);
}
