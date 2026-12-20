# H-Bridge · STM32F103C8T6 操作与测试

**此版会驱动电机。首次烧录前断开电机，停止 USB-CAN 周期发送。** 按键启动无需先按 Start。正常上电及 NRST 后播放约 3.2 秒 Kumori 动画，随后进入点动。故障提示优先于动画。屏幕缺席也能运行。请勿带电机打断点，时钟和外设的调试冻结设置会影响保护行为。

[查看 OLED 动画预览](Tests/OLED.gif) · [控制参数](App/control.hpp) · [预编译固件](Firmware/)

## 在另一台电脑烧录

本工程适配本项目的 STM32F103C8T6 H 桥控制板，Flash 为 64 KiB，应用从 `0x08000000` 启动。请先核对板型、引脚和启动地址。若板上有自定义 Bootloader，请先确认存储布局，写入此镜像会覆盖起始区域。

1. 下载 [H-Bridge.hex](https://raw.githubusercontent.com/AndersonPineap/Basic-H_Bridge-Control-Algorithm/main/Firmware/H-Bridge.hex) 或使用 GitHub 的 **Code → Download ZIP**，解压后打开 `Firmware`。使用预编译镜像无需安装编译器。校验值见 [SHA256SUMS](Firmware/SHA256SUMS)。
2. 断开电机并停止 CAN 周期发送。断电接线，H1 不插跳帽。H2 按焊盘编号依次为 1 SWDIO、2 SWCLK、3 GND、4 板端 3.3 V、5 NRST。核对下载器型号及目标电压参考输入，勿将两个电源输出并联。参见 [ST-LINK/V2 接线手册](https://www.st.com/resource/en/user_manual/um1075-stlinkv2-incircuit-debuggerprogrammer-for-stm8-and-stm32-stmicroelectronics.pdf#page=12)。
3. 给目标板正确供电，在 [STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html) 选择 ST-LINK 和 SWD，连接并确认芯片。在 **Erasing & Programming** 中选择 `H-Bridge.hex`，勾选 **Verify programming** 或 **Verify after programming**，开始烧录并确认校验成功。HEX 内含地址。如果改用 [H-Bridge.bin](Firmware/H-Bridge.bin)，起始地址填写 `0x08000000`。两种文件任选一种。参见 [ST 编程手册](https://www.st.com/resource/en/user_manual/dm00403500.pdf#page=37)。
4. 保持电机断开，复位并检查屏幕、按键和驱动波形。遇到故障码时先按下文排查。当前固件尚未完成实板验收。

## 从源码构建

在仓库根目录使用 CMake 3.22 或更新版本、Ninja 和 Arm GNU Toolchain（含 `arm-none-eabi-g++`、`arm-none-eabi-objcopy`）。项目已包含编译所需的 HAL 和 CMSIS 文件。

```sh
cmake --preset Release
cmake --build --preset Release
```

本次构建输出在 `build/Release/Software.hex`、`Software.bin` 和 `Software.elf`。修改源码后请烧录新构建的文件。`Firmware/` 存放已提交的预编译版本，构建不会覆盖该目录。

## 面板操作

| 操作 | 电机、灯光与屏幕 |
|---|---|
| 本地点动 | 按正转或反转，以 50% 目标占空比驱动 3 秒，包含预充和升速。屏幕显示方向和倒计时，按住不重复触发。点动驱动期间四角红灯不亮。 |
| Start | 在点动与连动间切换，每次进入时目标为 50%。切换时先停车，重新按方向键才能启动。 |
| 连动 | 按方向键后持续驱动。正转常亮左上 LED3、右下 LED1，反转常亮右上 LED2、左下 LED4。CAN 运行沿用此指示。 |
| 按旋钮 PB0 | 连动模式按一次进入圆环调速，每格 5 个百分点，范围 0～90%。再按退出。调至 0 停机，调回非零仍需重新按方向键。点动或 CAN 下按压会提示不支持，转动无效。 |
| 刹车 SW2 | 运行中按下，先双下管制动 200 ms，再关断。制动期间左下 LED4、右下 LED1 同闪。持续按住禁止启动，松开不重启。 |
| 本地换向 | 两方向同时按下或运行中按相反方向会停车，旧请求作废。起刹后至少 600 ms 禁止重启，待轴停稳后重新按方向键。 |
| CAN 模式 SW3 | 优先切换，立即撤销原方向驱动，播放 650 ms 加载动画。蓝灯 LED5 从常亮变为每 500 ms 翻转一次。Start 与方向键无效，SW2 仍有效。切回本地默认点动。加载期间的命令不会缓存。 |

屏幕大数字为目标 PWM 占空比，底部条形显示当前输出指令，每 5 ms 最多改变 9‰。两者均不代表实测转速。中央蓝灯和四角红灯按 PCB 位置分配，首次联调核对实装颜色。

## CAN

经典 CAN，500 kbit/s，11 位标准数据帧，DLC 为 8。保持两端正确终端匹配。切换结束、刹车键释放、禁止重启时间结束后，先确认电机静止，再发送停止握手。以下为十六进制示例。

| ID | 数据 | 作用 |
|---|---|---|
| 0x101 | `00 00 00 00 00 00 00 00` | 驱动中只停车。空闲时给予 500 ms 启动许可。 |
| 0x101 | `01 00 32 00 00 00 00 00` | 正转 50%。第二字节改 01 为反转。第三字节为 1～90，0 表示停止但不授权。 |
| 0x101 | `02 00 00 00 00 00 00 00` | 清超时或溢出故障。随后仍需重新握手。 |
| 0x201 | `状态 方向 目标百分比 来源 故障 00 00 00` | 状态 0 关断、1 运行、2 故障、3 制动、4 预充。方向 0 正、1 反。来源 0 本地、1 CAN。 |

- 启动前停止周期握手，再发新的运行指令。启动后每 100 ms 发送同向运行帧。距最后有效运行帧达到 500 ms 会关断。无效帧不续期，同批停止优先。状态回传周期 100 ms，连续 1 秒无有效命令后暂停回传。
- 状态帧第 5 字节为故障码，0 表示无故障，1～10 见下表。OLED 以十进制显示，例如 E10 对应字节 `0x0A`。CAN 清故障仅对 E01、E04 有效。
- 协议没有会话编号，旧的完整握手加运行序列可能再次启动。上位机应在故障、复位或切换后停止周期运行发送，等操作者重新确认。

## 故障与恢复

| OLED | 触发条件与灯光 | 处理 |
|---|---|---|
| E01、E04 | CAN 运行指令超时、接收溢出。蓝灯快闪 | 排查通信后清故障，再重新握手。也可切回本地。 |
| E02 | CAN 不可用或 Bus-Off。蓝灯快闪 | 可切回本地。未启用自动重启，检查总线后复位再使用 CAN。 |
| E03 | CAN 运行中直接换向。四红灯快闪 | 检查换向指令，确认轴已停稳后复位。 |
| E05 | 主循环超过 100 ms 未更新。四红灯快闪 | 若控制中断仍在工作，立即关断并停止喂狗，随后看门狗复位进入 E08。E05 可能来不及显示。 |
| E06 | 预留外部报警接口。五灯同闪 | 本版无自动触发源。 |
| E07 | MCU 供电欠压。四红灯慢闪 | 查供电，按下方步骤本地确认。 |
| E08 | 看门狗复位。上下两排红灯交替闪 | 排查程序阻塞或中断异常后本地确认。 |
| E09 | PWM 或超时关断配置异常、输出回读不符、预充或制动超时。四红灯快闪 | TIM1 保持复位，四路控制脚改为低电平 GPIO。排查后复位。 |
| E10 | 外部时钟故障。四红灯快闪 | 检查晶振及供电，排除故障后复位。外部时钟未起振时，仅尝试用内部时钟运行本地诊断。 |

**E07、E08 的本地确认**　确认故障已排除，松开所有按键。供电连续正常至少 500 ms 且检测到所有按键释放后，屏幕提示“长按刹车 2s”。单独按住 SW2 至进度条完成。中途松开会重新计时，再次欠压或按其他键需重新释放。确认后回到点动待机，松开 SW2 再给新指令。旧方向、调速值及 CAN 授权均已清除。SW3 或 CAN 命令无法代替确认。

![四种新增故障画面](Tests/alarms.png)

## 驱动与报警边界

- TIM1 为 20 kHz 互补 PWM，两个通道同步预装载。正常停止短时导通两个下管，避免持续使用依赖自举供电的两个上管。参考 [EG3112 数据手册](https://atta.szlcsc.com/upload/public/pdf/source/20230725/3992D5BD05E91E0CBB5D3EE72F4B3B26.pdf)和 [TI 的低侧制动电流示意](https://www.ti.com/lit/ds/symlink/drv8251a.pdf)。故障直接关断四管。
- 3 ms 预充、1 µs 死区、200 ms 制动、600 ms 重启间隔均是待标定初值。制动电流可在电机与下管间循环。电源限流无法代替制动电流测量。极小占空比的脉冲可能被死区吞掉。时间到不代表轴已停稳。
- [输出检查](App/motor.cpp) 每个控制周期核对 TIM1 配置、通道、比较值与输出使能。预充、运行及制动期间启用 TIM2 单次计时，每个有效控制周期将计数归零。约 10 ms 未更新时，由 TIM2_UP 触发 DMA1 通道 2 将关闭主输出的值写入 TIM1 的 BDTR。该机制依赖定时器时钟、DMA、总线和目标寄存器正常工作，禁止其他功能复用该通道。映射见 [ST RM0008](https://www.st.com/resource/en/reference_manual/rm0008-stm32f103xx-advanced-armbased-32bit-mcus-stmicroelectronics.pdf#page=281)。
- [独立看门狗](App/watchdog.cpp) 在外设配置结束、应用启动前开启。只有主循环运行、最近 2 ms 内有正常控制周期、输出状态核对通过时，才允许每隔至少 20 ms 喂狗。正常锁定且验证已关断时继续显示故障。分频 32、重装值 311，按 LSI 40 kHz 估算为 249.6 ms。按 30～60 kHz 估算为 166.4～332.8 ms，见 [STM32F103 数据手册](https://www.st.com/resource/en/datasheet/stm32f103c8.pdf#page=55)。固件未设置调试冻结。
- [电源与时钟](App/protection.cpp) 使用 PVD 第 7 档监测 MCU 的 3.3 V 电源，下降触发典型值 2.78 V、上升恢复典型值 2.88 V，器件间有偏差，见 [数据手册表 11](https://www.st.com/resource/en/datasheet/stm32f103c8.pdf#page=39)。PVD 中断先关主输出，控制周期也检查欠压标志。快速掉电时可能无法保存或显示故障。电机母线和栅极驱动电源不在监测范围内。
- CSS 检出运行中外部时钟失效时，NMI 关闭输出并请求系统复位，下一次启动锁定 E10。启动时先保存 RCC 复位标志到 `appResetFlags`。保留 `BKP_DR1` 记录 E07、E08 或待报告的 E10。备份域供电有效时按 NRST 仍需确认 E07、E08，备份域断电会丢失记录。
- EC11 只检测手动输入，PPTC 没有反馈引脚，PB12/BKIN 未连接。本版未实现自动堵转、过流或过温检测，保留原有 `App_ReportStall()` 接口。寄存器回读无法反映实际栅极、电流或轴速。软件不提供独立急停。

## 工程与调试

- [main.c](Core/Src/main.c) 调用 `App_EarlyInit()`、`App_Init()` 和 `App_Run()`。[app.cpp](App/app.cpp) 通过 C 接口接入 SysTick 和 CAN。每毫秒扫描按键，普通按键消抖 15 ms，刹车键和模式键第一次采到低电平就停止原驱动。[control.cpp](App/control.cpp) 管理模式和调速，[fault.cpp](App/fault.cpp) 管理故障锁定、确认与灯光。
- [display.cpp](App/display.cpp) 通过 I²C2 连接 SSD1306 128×64。400 kHz，七位地址 0x3C 或 0x3D，需外部 3.3 V 上拉。每次分片最多 32 字节，差分刷新，目标约 30 帧/秒。断线后每秒重试。[screen.cpp](App/screen.cpp) 使用 [LEDFont](https://github.com/BaudDance/LEDFont) 生成的 125 字形文泉驿点阵字库，[开机动画](App/oled_startup.cpp) 移植自原底盘工程。USART1 仍为 115200 8N1，未开启日志。
- 在仓库根目录执行 `cmake --preset Debug` 和 `cmake --build --preset Debug`。使用 CubeMX 6.15.0 与 STM32Cube FW_F1 V1.8.7 重新生成时保留 USER CODE 区域。主机测试使用 C++17 编译 [control_test.cpp](Tests/control_test.cpp)、App/control.cpp 和 App/fault.cpp，头文件路径为 App。安装 Python 的 unicorn 包并将 Arm GNU 工具加入 PATH 后，分别运行 `python Tests/firmware_test.py Debug` 和 `python Tests/firmware_test.py Release`。
- **无电机检查**　测上电和复位期间 U10、U11 的 2、3 脚是否保持低。检查两个方向的 50 µs 周期、同臂实际栅源波形无重叠、预充和制动时长、CAN 失联关断。按 [EC11E15244B2](https://tech.alpsalpine.com/e/products/detail/EC11E15244B2/) 每圈 15 脉冲、30 定位点估算，每格 2 个计数。顺时针如减小，改 `encoderSign` 为 -1。
- **保护验收**　保持电机断开，用示波器监测四路驱动输入。分别验证暂停控制中断时约 10 ms 的 DMA 关断、主循环停顿后的关断及看门狗复位、欠压锁定与确认、时钟异常、再上电无自动启动。测试时确保调试器未冻结定时器和看门狗。
- **验证范围**　主机逻辑测试及两种固件构建已通过。[固件测试](Tests/firmware_test.py) 在 Unicorn 运行编译后的 ARM 指令，模拟就绪标志、I²C 应答、复位原因及外设事件。DMA 超时按配置模拟一次传输。未烧录，真实 DMA 触发、复位时序、欠压阈值、引脚波形、母线峰值、制动电流、旋钮方向和负载表现均待实测。
