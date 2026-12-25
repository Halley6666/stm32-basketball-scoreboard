# STM32 篮球计时计分器

用九个按键完成一场校园篮球赛的计时、计分和犯规记录。比赛暂停时可以纠错，换边后仍用原来的按键给同一支队伍加分。终场自动停表并间歇鸣响，进入加时后保留比分和犯规。

**STM32F103C8T6** · 0.96 英寸 I²C OLED · C · Keil MDK 5 · Proteus 9.1 · MIT

| 实板换边演示 | Proteus 仿真运行 |
| :---: | :---: |
| ![实板上 A 队的 7 分与 B 队的 13 分随队伍换边](docs/media/swap.gif) | [![仿真运行时倒计时为 09 分 50 秒，A 队 2 分，B 队 6 分](docs/media/simulation.png)](docs/media/simulation.png) |
| [实物视频，约 1 分 28 秒](docs/media/board.mp4) | [仿真录屏，约 2 分 59 秒](docs/media/simulation.mp4) |

左图是实物录像片段。换边后，A 队的 7 分从左侧移到右侧，B 队的 13 分移到左侧。两段视频均为无声演示，仿真录屏按电路区域裁切。

## 快速运行

下载或克隆整个仓库。保留 `Score16_R4/` 内的相对目录，Proteus 会从同级的 `Build/` 读取固件。

| 想做什么 | 打开或使用哪个文件 | 选择 |
| --- | --- | --- |
| 直接仿真 | [Score16_R4.pdsprj](Score16_R4/Score16_R4.pdsprj) | Proteus 9.1，使用 [Score16.hex](Score16_R4/Build/Score16.hex) |
| 接线并烧录 | [接线图 PDF](docs/media/wiring.pdf) · [实板固件](Score16_R4/Build/Score16_Board.hex) | 仅使用 `Score16_Board.hex`，外接按键按下接地 |
| 修改和编译 | [Score16.uvprojx](Score16_R4/Keil/Score16.uvprojx) | Keil MDK 5，Arm Compiler 6，选 `Score16_Sim` 或 `Score16_Board` |
| 在电脑上验证 | [check.py](check.py) | 安装 Python 3 和 GCC，仓库根目录运行 `python check.py` |

**仿真与实物的按键有效电平相反。** 仿真按下为高电平，实板按下为低电平。两种固件不能互换。[接线、编译和串口排查](docs/setup.md) · [测试方法与结果](docs/testing.md)

## 试一次换边和撤销

从上电后的 `READY 10:00` 开始。每个键按完松开，再按下一键。

| 操作 | 预期画面 |
| --- | --- |
| 按 K1 开赛，稍等后再按 K1 | 出现 PAUSE，剩余时间停止变化 |
| K3、K7、K7 | A 队 2 分，B 队 6 分 |
| K9、K5，然后 K9、K2 | A 队记一次犯规并换到右侧。左侧 B 006 F00，右侧 A 002 F01 |
| 按 K4，再按 K8 | 右侧 A 从 002 到 005，再回到 002。犯规和 B 队比分不变 |
| 按 K1 | 从暂停时的剩余时间继续计时 |

## 按键速查

| 主界面 | 功能 | 先按 K9 进入菜单 | 功能 |
| --- | --- | --- | --- |
| K1 | 开赛、暂停、继续，终场静音 | K2 | 交换左右显示位置 |
| K2 / K3 / K4 | A 队加 1 / 2 / 3 分 | K3 | READY 时设置常规时间 1～20 分钟 |
| K5 / K6 / K7 | B 队加 1 / 2 / 3 分 | K4 | END 时设置加时 1～5 分钟 |
| K8 | 撤销最近一次有效加分或犯规 | K5 / K6 | A / B 队记一次犯规 |
| K9 | 打开菜单 | K7 | 申请清空，K1 确认，K8 取消 |

调时界面用 K2 减少、K3 增加，K1 保存或开始加时。菜单闲置 10 秒自动退出。打开菜单时比赛仍在计时，需要停表请先按 K1。

## 程序如何工作

- [main.c](Score16_R4/Firmware/main.c) 读取 TIM2 的毫秒差值并扫描按键。实板每个键独立消抖 25 ms，长按只触发一次。
- [score.c](Score16_R4/Firmware/score.c) 与 [score.h](Score16_R4/Firmware/score.h) 管理比赛状态。单队最多 199 分、99 次犯规。超限操作整次拒绝，最近 64 次有效操作可以撤销。
- [oled.c](Score16_R4/Firmware/oled.c) 比较新旧显示数据，每轮最多发 24 字节画面数据。换边只改变绘制位置，队伍数据和撤销历史保持原有归属。
- 终场报警约 3 秒。当前记录保存在 RAM 中，复位或断电会丢失。

## 验证结果

课程实板测试中，10 分钟倒计时的秒表读数为 **600.36 秒**，绝对误差 **0.36 秒**。20 轮计分后撤销均恢复原比分。主机端另有 [8 组自动检查输出](docs/host-results.txt)，覆盖项目结构、比赛规则与预编译固件的指令模拟。

[接线大图](docs/media/wiring.png) · [实物原图](docs/media/board-photo.png) · [四种 OLED 画面](docs/media/oled-states.png) · [第三方来源与许可声明](Score16_R4/Notices.txt)

## 许可证

本项目以 [MIT 许可证](LICENSE) 发布。`Score16_R4/` 中涉及的第三方来源与许可声明见 [Notices.txt](Score16_R4/Notices.txt)。
