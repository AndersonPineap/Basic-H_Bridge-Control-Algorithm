#include "control.hpp"
#include <cassert>
#include <initializer_list>
#include <cstdio>
using namespace bridge;

struct Rig {
    Controller c;
    Input in{};
    uint32_t now;
    const View& v = c.view();
    Rig(uint32_t t=0) : now(t) { c.init(now,0); }
    void wait(unsigned ms) {
        while (ms--) {
            c.tick(++now,in);
            in.count = 0;
            assert(v.duty>=0 && v.duty<=900);
            assert(!v.duty || v.phase==Phase::Run);
            assert(!v.editing || v.mode==ModeId::Continuous);
            if (v.fault!=Fault::None) assert(v.phase==Phase::Off);
        }
    }
    void hold(int key,int ticks=20) { in.keys=key; wait(ticks); }
    void press(int key) { hold(key); hold(0); }
    void boot() { wait(bootMs); assert(!v.boot); }
    void can() { boot(); press(Mode); wait(switchMs); assert(v.mode==ModeId::Can); }
    void frame(uint8_t op, uint8_t rev=0, uint8_t pct=0) {
        in.frames[in.count++]={now+1,op,rev,pct};
    }
    void send(uint8_t op,uint8_t rev=0,uint8_t pct=0) { frame(op,rev,pct); wait(1); }
};

int main()
{
    for (uint32_t base : {0u,0xfffff100u}) {
        Rig r(base);
        r.hold(Forward,bootMs+50);
        assert(!r.v.moving());
        r.hold(0);
        r.hold(Reverse,14);
        assert(!r.v.moving());
        r.wait(1);
        assert(r.v.phase==Phase::Charge && r.v.reverse);
        r.wait(chargeMs);
        assert(r.v.phase==Phase::Run && r.v.lamps()==Blue);
        r.wait(jogMs-chargeMs-1);
        assert(r.v.duty==500);
        r.wait(1);
        assert(r.v.phase==Phase::Brake && r.v.lamps()==(Blue|LeftLow|RightLow));
        r.wait(50);
        assert(r.v.lamps()==Blue);
        r.wait(150);
        assert(r.v.phase==Phase::Off);
        r.wait(3100);
        assert(!r.v.moving());
    }
    {
        Rig r;
        r.boot();
        r.press(Dial);
        assert(r.v.notice==Notice::Unsupported && !r.v.editing);
        r.in.encoder=65535;
        r.press(Start);
        r.press(Dial);
        r.in.encoder=1;
        r.wait(1);
        assert(r.v.editing && r.v.target==55);
        r.in.encoder=201; r.wait(1);
        assert(r.v.target==90);
        r.in.encoder=185; r.wait(1);
        r.press(Dial);
        assert(!r.v.editing && r.v.target==50);
        r.press(Forward); r.wait(5000);
        assert(r.v.duty==500 && r.v.lamps()==(Blue|LeftHigh|RightLow));
        r.hold(Brake,1);
        assert(r.v.phase==Phase::Brake && !r.v.editing);
        r.wait(1300);
        assert(r.v.phase==Phase::Off);
        r.hold(0); r.press(Reverse);
        assert(r.v.lamps()==(Blue|LeftLow|RightHigh));
        r.press(Forward);
        assert(!r.v.moving() && r.v.notice==Notice::StopFirst);
        r.wait(700); r.press(Reverse|Forward);
        assert(!r.v.moving() && r.v.notice==Notice::Conflict);
        r.press(Reverse); r.hold(Mode|Start|Forward,1);
        assert(r.v.phase==Phase::Brake);
        r.wait(18);
        assert(r.v.switching && r.v.mode==ModeId::Can);
        r.hold(0); r.send(0); r.wait(655); r.send(1,0,50);
        assert(!r.v.moving());
        r.press(Dial);
        assert(!r.v.editing && r.v.notice==Notice::Unsupported);
        r.press(Mode); r.wait(700);
        assert(r.v.mode==ModeId::Jog && !r.v.moving());
    }
    {
        Rig r;
        r.can();
        r.send(1,0,50);
        assert(!r.v.moving());
        r.send(0); r.send(1,1,60);
        r.wait(499); assert(r.v.moving());
        r.send(1,1,60);
        assert(r.v.fault==Fault::Timeout);
        r.send(2); r.send(1,1,60);
        assert(!r.v.moving());
        r.send(0); assert(!r.v.armed);
        r.wait(restartGuardMs);
        r.send(0); r.frame(1,1,50); r.send(0);
        assert(!r.v.moving());
        r.send(0); r.send(1,1,50); r.wait(330);
        assert(r.v.duty==500);
        uint8_t b[8]; r.v.status(b);
        assert(b[0]==1 && b[1]==1 && b[2]==50 && b[3]==1 && b[4]==0);
        r.send(1,0,40);
        assert(r.v.fault==Fault::Direction);
    }
    {
        Rig r; r.can();
        r.send(0); r.wait(500); r.send(1,0,50);
        assert(!r.v.moving());
        r.send(0); r.send(1,0,50);
        r.in.overflow=true; r.wait(1);
        assert(r.v.fault==Fault::Overflow);
        r.in.overflow=false; r.send(2);
        r.in.busError=true; r.wait(1);
        assert(r.v.fault==Fault::Bus);
    }
    {
        Rig r; r.boot(); r.press(Forward); r.in.stall=true; r.wait(1);
        assert(r.v.fault==Fault::Stall);
        auto before=r.v.lamps(); r.wait(125);
        assert((before^r.v.lamps())==31);
        r.in.stall=false; r.press(Mode); r.press(Start);
        assert(r.v.fault==Fault::Stall);
    }
    {
        Rig r;
        r.wait(bootMs-5);
        r.hold(Forward,40);
        assert(!r.v.moving());
        r.hold(0);
        r.press(Start);
        r.press(Forward);
        r.press(Dial);
        r.in.encoder = uint16_t(-20);
        r.wait(1);
        assert(!r.v.moving() && r.v.target==0);
        r.wait(700);
        r.press(Reverse);
        assert(!r.v.moving() && r.v.notice==Notice::Zero);
        r.press(Dial);
        r.in.encoder+=2;
        r.wait(1);
        assert(!r.v.moving() && r.v.target==5);
        r.press(Reverse);
        r.in.late = true;
        r.wait(1);
        assert(r.v.fault==Fault::Timing && !r.v.moving());
    }
    {
        Rig r; r.can();
        r.send(0); r.send(1,0,50); r.wait(30);
        r.hold(Brake|Mode,20);
        assert(r.v.phase==Phase::Brake && r.v.switching && r.v.mode==ModeId::Jog);
        r.hold(Brake,900);
        assert(!r.v.moving() && r.v.held);
        r.hold(Brake|Forward,20); r.hold(Forward,40);
        assert(!r.v.moving());
    }
    for (uint32_t base : {0u,0xffffe900u}) {
        Rig r(base);
        r.can(); r.send(0); r.send(1,0,50); r.wait(100);
        assert(r.v.moving());
        r.in.lowVoltage = true; r.wait(1);
        assert(r.v.fault==Fault::Voltage && !r.v.armed && !r.v.target);
        uint8_t b[8]; r.v.status(b);
        assert(b[0]==2 && b[4]==7);
        r.hold(Brake,2100);
        r.in.lowVoltage = false;
        r.wait(2600);
        assert(!r.v.canAcknowledge && !r.v.heldMs);
        r.hold(0); r.send(2); r.press(Mode); r.send(0); r.send(1,0,50);
        assert(r.v.fault==Fault::Voltage && r.v.mode==ModeId::Can);
        r.hold(Brake,1800);
        assert(r.v.heldMs>1700);
        r.in.lowVoltage = true; r.wait(1);
        r.in.lowVoltage = false; r.hold(0,499);
        assert(!r.v.canAcknowledge && !r.v.heldMs);
        r.wait(1);
        assert(r.v.canAcknowledge);
        r.hold(Brake|Forward); r.hold(Brake,2200);
        assert(r.v.fault==Fault::Voltage && !r.v.heldMs);
        r.hold(0); r.hold(Brake,2014);
        assert(r.v.heldMs==1999);
        r.wait(1);
        assert(r.v.fault==Fault::None && !r.v.boot && r.v.held);
        assert(r.v.mode==ModeId::Jog && !r.v.armed && r.v.phase==Phase::Off);
        r.hold(Brake|Forward); r.hold(Forward); r.hold(0);
        assert(!r.v.moving());
    }
    for (auto f : {Fault::Watchdog,Fault::Pwm,Fault::Clock}) {
        Rig r; r.c.trip(f); r.wait(bootMs);
        r.press(Mode); r.send(2); r.press(Forward);
        assert(r.v.fault==f);
        r.hold(Brake,2020);
        assert(r.v.fault==(f==Fault::Watchdog ? Fault::None : f));
        assert(r.v.phase==Phase::Off && !r.v.armed);
    }
    Command cmd{};
    uint8_t raw[8]={1,0,50};
    assert(decode(raw,10,cmd));
    raw[2]=91;
    assert(!decode(raw,10,cmd));
    raw[2]=50; raw[7]=1;
    assert(!decode(raw,10,cmd));
    std::puts("PASS: modes, direction, brakes, CAN, alarms, encoder, rollover, fault locks and local recovery");
}
