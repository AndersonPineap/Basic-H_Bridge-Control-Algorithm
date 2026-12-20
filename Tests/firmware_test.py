"""Run the linked Cortex-M3 binary in Unicorn. Peripheral events are modeled,
not measured. From Software: python Tests/firmware_test.py Debug (or Release).
Needs the Arm GNU tools in PATH and the Python unicorn package.
"""
import re
import subprocess
import sys
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_SP, UC_ARM_REG_PC

preset = sys.argv[1]
elf = Path("build", preset, "Software.elf")
binary = elf.with_suffix(".bin")
subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, binary], check=True)
symbols = {s[2]: int(s[0], 16) for line in subprocess.check_output(
    ["arm-none-eabi-nm", elf], text=True).splitlines() if len(s := line.split()) == 3}
assembly = subprocess.check_output(["arm-none-eabi-objdump", "-d", elf], text=True)
loop = int(re.search(r"b\.n\s+(\w+) <main\+", assembly).group(1), 16)
flash, rcc, can = 0x08000000, 0x40021000, 0x40006400
a, b, tim1, tim2 = 0x40010800, 0x40010C00, 0x40012C00, 0x40000000
iwdg, dma, pwr, dr1 = 0x40003000, 0x4002001C, 0x40007000, 0x40006C04
bdtr = tim1 + 0x44
tick = symbols["uwTick"]


class Board:
    def get(self, addr):
        return int.from_bytes(self.cpu.mem_read(addr, 4), "little")

    def put(self, addr, n):
        self.cpu.mem_write(addr, n.to_bytes(4, "little"))

    def read(self, cpu, access, addr, size, val, user):
        reg = self.get(addr)
        if addr == rcc and self.hse_missing:
            # Time advances during HAL's HSE ready poll. Only HSI is ready.
            self.put(addr, reg | ((reg & 1) << 1))
            if reg & (1<<16):
                self.put(tick,self.get(tick)+1)
        elif addr == rcc:  # oscillator and PLL ready
            self.put(addr, reg | ((reg & 0x1010001) << 1))
        elif addr == rcc+4:
            self.put(addr, (reg & ~12) | ((reg & 3) << 2))
        elif addr == rcc+0x24:
            self.put(addr, reg | ((reg & 1) << 1))
        elif addr == can+4:
            self.put(addr, self.get(can) & 3)

    def write(self, cpu, access, addr, size, val, user):
        if 0x42000000 <= addr < 0x42600000:  # peripheral bit-band alias
            offset = (addr-0x42000000)//4
            reg, bit = 0x40000000 + 4*(offset//32), 1 << (offset%32)
            self.put(reg, self.get(reg) | bit if val else self.get(reg) & ~bit)
        if addr == iwdg and val == 0xAAAA:
            self.feeds.append(self.get(tick))
        if addr == 0x40005810:
            self.wire.append(val & 255)
        if addr == bdtr and val & 0x8000:
            self.enables.append(self.get(tick))

    def __init__(self, flags=0, marker=0, hse_missing=False):
        self.hse_missing = hse_missing
        self.wire, self.feeds, self.enables = [], [], []
        m = self.cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        for addr, length in [(flash,65536),(0x20000000,20480),(0x40000000,0x30000),
                             (0x42000000,0x600000),(0xe000e000,0x2000)]:
            m.mem_map(addr, length)
        m.mem_write(flash, binary.read_bytes())
        self.put(rcc,0x83)
        self.put(rcc+0x24, flags)
        self.put(dr1,marker)
        self.put(can,0x10002)
        self.put(can+4,2)
        for port in (a,b,0x40011000):
            self.put(port,0x44444444)
            self.put(port+4,0x44444444)
        # Pin hooks to modeled registers. Broad memory hooks on EXTI inside
        # Thumb IT blocks can make Unicorn skip the next BL on function return.
        for addr in (rcc, rcc+4, rcc+0x24, can+4):
            m.hook_add(UC_HOOK_MEM_READ,self.read,begin=addr,end=addr)
        for addr in (iwdg, 0x40005810, bdtr):
            m.hook_add(UC_HOOK_MEM_WRITE,self.write,begin=addr,end=addr)
        m.hook_add(UC_HOOK_MEM_WRITE,self.write,begin=0x42000000,end=0x425fffff)
        m.reg_write(UC_ARM_REG_SP,self.get(flash))
        if hse_missing:
            self.put(0x40005814,0x87)
            self.put(b+8,65535)
            m.emu_start(self.get(flash+4),loop,count=900000)
            assert m.reg_read(UC_ARM_REG_PC)!=loop
            assert self.get(symbols["SystemCoreClock"])==8000000
            assert self.get(rcc+12)&(1<<11) and not self.enables
            assert not self.feeds and self.get(can)==0x10002
            assert self.wire[:3]==[0x78,0,0xae] and len(self.wire)>1024
            assert self.wire[-3:]==[0x78,0,0xaf]
            return
        m.emu_start(self.get(flash+4),loop,count=150000)
        assert m.reg_read(UC_ARM_REG_PC)==loop, hex(m.reg_read(UC_ARM_REG_PC))
        assert self.get(symbols["SystemCoreClock"])==72000000
        assert self.get(rcc) & (1<<19)  # CSS
        assert self.get(pwr)&0xf0 == 0xf0
        assert self.get(0x40010400)&(1<<16) and self.get(0x40010408)&(1<<16)
        assert self.get(iwdg+4)==3 and self.get(iwdg+8)==311
        assert self.get(tim1+0x2c)==3599 and self.get(bdtr)==0x2c48
        assert self.get(tim2+0x28)==7199 and self.get(tim2+0x2c)==99
        assert self.get(can+0x1c)==0x2d0003
        assert self.get(can+0x240)==0x101<<21 and self.get(can+0x244)==0xffe00006
        assert not self.enables
        self.put(0x40005814,0x87)  # ACKing OLED

    def call(self, name):
        self.cpu.reg_write(UC_ARM_REG_LR,loop|1)
        self.cpu.emu_start(symbols[name]|1,loop,count=900000)
        assert self.cpu.reg_read(UC_ARM_REG_PC)==loop, name

    def step(self, ms, keys=0, foreground=True):
        self.put(a+8,65535 ^ keys)
        self.put(b+8,65535)
        for _ in range(ms):
            self.call("SysTick_Handler")
            if foreground and self.get(tick)%10==0:
                self.call("App_Run")

    def rx(self, msg):
        self.put(can+12,1)
        self.put(can+0x1b0,0x101<<21)
        self.put(can+0x1b4,8)
        self.put(can+0x1b8,msg)
        self.call("USB_LP_CAN1_RX0_IRQHandler")
        self.put(can+12,0)
        self.step(1)

    def check(self, enabled, left=0, right=0):
        assert bool(self.get(bdtr)&0x8000)==enabled, (self.get(tick),hex(self.get(bdtr)),self.enables)
        assert self.get(tim1+0x20)&0x55 == (0x55 if enabled else 0)
        if enabled:
            assert (self.get(tim1+0x34),self.get(tim1+0x38))==(left,right)
            assert self.get(tim2)&1 and self.get(tim2+12)==0x100
            assert self.get(dma)==0x3511 and self.get(dma+4)==1
            assert self.get(dma+8)==bdtr and self.get(self.get(dma+12))&0xffff==0x2c48

    def drive(self):
        # Accelerate only the inactive boot interval.
        self.put(tick,3200)
        self.call("App_Run")
        self.step(25)
        self.step(15,16)
        self.check(True)
        self.step(3)
        self.check(True,32)  # First 9 permille step after precharge
        self.step(4)
        self.check(True,32)
        self.step(1)
        self.check(True,65)
        self.step(312)
        self.check(True,1800)


m = Board()
m.step(62)
for _ in range(45):
    m.call("App_Run")
assert m.wire[:3]==[0x78,0,0xae] and m.wire[-3:]==[0x78,0,0xaf] and len(m.wire)>1024
assert len(m.feeds)>=4
m.drive()
m.step(1,2)
m.check(True)
m.step(605)
m.check(False)
m.step(20,8)
m.step(25)
m.step(20,32)
m.step(400)
m.check(True,0,1800)
m.step(22,4)
m.step(700)
m.check(False)
m.rx(0)
m.rx(0x320001)
m.step(350)
m.check(True,1800)
m.step(150)
m.check(False)
print(preset,"boot, display, PWM, brake, switch, CAN handshake and loss passed")

m = Board()
m.drive()
m.put(pwr+4,4)
m.put(0x40010414,1<<16)
m.call("PVD_IRQHandler")
assert m.get(bdtr)&0x8000==0 and m.get(dr1)==0xa507
m.step(600,2)
m.put(pwr+4,0)
m.step(2600,2)
assert m.get(dr1)==0xa507
m.step(30)
m.step(2040,2)
m.check(False)
assert m.get(dr1)==0
m.step(25)
m.step(20,16)
m.check(True,32)
print(preset,"asynchronous PVD shutdown, release and local acknowledgement passed")

for mark in (0xa507,0xa508):
    m = Board(flags=1<<26,marker=mark)  # NRST with preserved backup domain
    m.step(3250)
    m.step(20,16)
    m.rx(2)
    assert not m.enables and m.get(dr1)==mark
    m.step(30)
    m.step(2015,2)
    assert not m.enables and m.get(dr1)==0
    m.step(30)
    m.step(15,16)
    m.check(True)
print(preset,"NRST preserves voltage/watchdog faults until local acknowledgement")

m = Board(flags=1<<29)
assert m.get(dr1)==0xa508
m.step(3201,16)
m.step(30)
m.step(30,16)
assert not m.enables
n = len(m.feeds)
for _ in range(100):
    m.call("App_Run")
assert n==len(m.feeds)
m.step(220,foreground=False)
m.call("App_Run")
assert n==len(m.feeds)
m = Board()
m.drive()
n = len(m.feeds)
m.step(101,foreground=False)
m.check(False)
m.step(80)
assert len(m.feeds)==n
print(preset,"watchdog reset lock, frozen tick and missing foreground passed")

for reg in (tim1+0x2c, tim1+0x34, tim1+0x20, bdtr, dma+4):
    m = Board()
    m.drive()
    m.put(reg,m.get(reg)^1)
    m.step(1)
    m.check(False)
    assert m.get(rcc+12)&(1<<11)
    m.step(700,32)
    assert len(m.enables)==1

m = Board()
m.drive()
m.step(1,2)
m.check(True)
# Simulate the one-shot TIM2_UP request using the programmed DMA registers.
# Unicorn does not actually clock the timer, bus arbitration or output pins.
m.put(m.get(dma+8),m.get(m.get(dma+12)) & 65535)
m.put(dma+4,0)
m.put(tim2,m.get(tim2)&~1)
m.step(1)
m.check(False)
assert m.get(rcc+12)&(1<<11)
print(preset,"PWM readback, isolation and modeled DMA timeout passed")

m = Board()
m.drive()
m.put(rcc+8,0x80)
m.cpu.emu_start(symbols["NMI_Handler"]|1,loop,count=900)
assert m.get(bdtr)&0x8000==0 and m.get(dr1)==0xa50a and m.get(0xe000ed0c)&4
m = Board(marker=m.get(dr1))
m.step(3250)
m.step(20,16)
assert not m.enables and m.get(dr1)==0
print(preset,"CSS NMI, reset request and locked reboot passed")

Board(hse_missing=True)
print(preset,"missing HSE at startup, HSI display and TIM1 held in reset passed")
