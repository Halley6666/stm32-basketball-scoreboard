# 接线、编译与调试

[回到首页](../README.md) · [接线 PDF](media/wiring.pdf) · [测试说明](testing.md)

## 1. 先选对应的运行方式

| 用途 | Proteus 工程 | 固件 | 输入 |
| --- | --- | --- | --- |
| 主仿真 | [Score16_R4.pdsprj](../Score16_R4/Score16_R4.pdsprj) | Build/Score16.hex | 9 个瞬时数字按键，按下为 1 |
| 备用仿真 | [Button_R4.pdsprj](../Score16_R4/Button_R4.pdsprj) | Build/Score16.hex | 常开按钮接 3.3 V，释放时电阻下拉 |
| 按键检测 | [KeyTest.pdsprj](../Score16_R4/KeyTest.pdsprj) | Build/KeyTest.hex | 按下时对应格反白，松开后保留最后键号 |
| 屏幕检测 | [LCDTest.pdsprj](../Score16_R4/LCDTest.pdsprj) | Build/LCDTest.hex | 交替显示全亮与棋盘格 |
| 实物底板 | TJ-56-797B + STM32F103C8T6 | [Build/Score16_Board.hex](../Score16_R4/Build/Score16_Board.hex) | 内部上拉，按下接地 |

仿真需要 Proteus 9.1 及相应的 STM32、OLED12864I2C 等模型。工具和模型没有随仓库分发。主工程 U1 时钟为 8 MHz，程序路径为相对路径 `Build/Score16.hex`。若缺少文件，先检查解压后 Build 和主工程是否仍在同一层。

打开主工程运行，等 OLED 显示 READY。点 K2 的数字按钮后松开，A 队应从 000 变成 001。按 K8 应恢复为 000。连续点同一键时，中间至少释放 10 个仿真毫秒。CPU 负载较高时以仿真窗口的运行时间为准。

## 2. 实板连线

断电后接线。小车底板在这个项目中提供接口、按键和蜂鸣器。使用前断开共用引脚的电机驱动、舵机、蓝牙和传感器。八个外接常开按键各接一根信号线，另一端接公共地。

| 设备 | STM32 引脚 | 连接说明 |
| --- | --- | --- |
| OLED | PB6、PB7 | PB6 接 SCL，PB7 接 SDA，VCC 接 3.3 V，GND 共地 |
| 开始与确认 K1 | PA15 | 底板按键，程序关闭 JTAG 并保留 SWD |
| A 队 K2、K3、K4 | PB10、PB11、PB12 | 加 1、2、3 分 |
| B 队 K5、K6、K7 | PB13、PB14、PB15 | 加 1、2、3 分 |
| 撤销 K8、菜单 K9 | PB1、PB5 | 常开按键另一端接地 |
| 蜂鸣器 | PB0 | 使用底板驱动电路 |
| 指示灯 | PC13 | 核心板用户灯 |
| USART1 | PA9、PA10 | 分别为 TX、RX，底板通过 CH340 连接电脑 |

实物使用 0.96 英寸、128 × 64 的四针 I²C OLED。按照模块丝印辨认引脚。若模块未配上拉，SCL、SDA 各用一个 4.7 kΩ 电阻上拉至 3.3 V。四脚轻触按键要选按下才导通的两脚。

[![底板、OLED 和八个面包板按键的接线示意](media/wiring.png)](media/wiring.pdf)

## 3. Keil 工程

直接使用随附 HEX 时可跳过编译。修改代码时打开 [Keil/Score16.uvprojx](../Score16_R4/Keil/Score16.uvprojx)。工程指定 STM32F103C8 和 Arm Compiler 6，器件包标记为 `Keil.STM32F1xx_DFP.2.4.1`。首次编译或切换目标建议执行 Rebuild all target files。

| 编译目标 | 输出到 Score16_R4/Build | 启动时钟 |
| --- | --- | --- |
| Score16_Sim | Score16.hex | HSI，8 MHz |
| Score16_Board | Score16_Board.hex | 定义 BOARD_HSE=1，优先外部 8 MHz 晶振，失败时回退 HSI |

两种目标共用 Firmware 下的源文件。修改计分逻辑后分别编译两个目标。Build 中随附的预编译 HEX 来自原 R4 交付工程，原构建说明记录为 Clang 18.1.6 与 LLD。Keil 重新编译会覆盖对应文件，生成的字节数可能不同。

## 4. 通过配套底板下载

以下步骤适用于原工程的 USB Type-B 接口、CH340 和 56DZ-ISP。烧录前保留需要恢复的旧固件。

1. 断电，按核心板丝印将 BOOT0 设为 H、BOOT1 设为 L。
2. 用 USB 数据线连接底板，确认供电后按 RST。避免并接多个供电源。
3. 关闭占用串口的软件。选择 STM32 和 CH340 对应的 COM 口，下载通信按原底板配置为 8E1，检测芯片。
4. 选择 **Score16_Board.hex**，启用写入校验并下载。验证成功后断电，将 BOOT0 和 BOOT1 均恢复为 L，再上电。
5. 正常启动应显示 READY、10:00、双方 000 和 F00。若查看日志，先释放下载端口，再用 9600、8N1 连接。

## 5. 常见问题

| 现象 | 检查方法 |
| --- | --- |
| 仿真屏幕亮但按键不响应 | 在 Virtual Terminal 以 9600、8N1 输入数字 2。若能改分，确认加载的是 R4 高电平按键版。按图中 K2 时观察 LAST=K2，串口输入则显示 LAST=U2。 |
| 仿真 OLED 没画面 | 输入英文 W 试全亮，I 重画，? 输出当前状态。也可单独运行 LCDTest。仿真模型未应答时仍会尝试向 0x3C 发送。 |
| 实物 OLED 没画面 | 检查电源、共地、SCL/SDA、上拉和地址。实物程序会探测 0x3C、0x3D，失败后约两秒重试。 |
| 实物计时偏差明显 | 检查启动日志。HSI8-FALLBACK 表示外部晶振未正常启动，已回退内部时钟。用实板和独立秒表重新测量。 |
| 蜂鸣器响声与仿真不同 | 终场共四个 750 ms 时段，每段驱动 420 ms、间隔 330 ms。实板前两段输出高电平，后两段由 TIM3 产生约 2 kHz PWM。 |
