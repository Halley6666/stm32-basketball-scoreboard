# 测试与复现

[回到首页](../README.md) · [接线与调试](setup.md) · [主机复测完整输出](host-results.txt)

## 实板记录

下表来自课程小组报告中的表 6-5。秒表读数与自动测试中的虚拟时间分开记录。

| 项目 | 操作 | 记录 |
| --- | --- | --- |
| 10 分钟倒计时 | 从开赛到终场，用独立秒表计时 | 600.36 秒，绝对误差 0.36 秒，满足不超过 2 秒的要求 |
| 20 轮计分与撤销 | 每次计分后按 K8，在第 11 轮开始前换边 | 20 轮均恢复原比分 |

这两项仅描述本次课设所用硬件与测试条件。复现时建议记录板卡、晶振状态、固件版本、秒表读数及操作次数。

## 在电脑上运行检查

在仓库根目录执行。基础检查需要 Python 3 和支持 C99 的 GCC。Linux 或 macOS 下若命令名为 python3，请相应替换。使用 Clang 时可加 `--cc clang`。

```bash
python check.py
```

完整检查需要两个可选的 Python 包。建议在虚拟环境中安装。

```bash
python -m pip install -r requirements-test.txt
python check.py --full
```

测试使用 Python 断言，请勿开启优化模式。脚本在临时目录编译本机 C 测试程序，按原工程的相对路径调用测试脚本，不会烧录设备。整理时使用 Python 3.12.16、GCC 14.2.0、Unicorn 2.1.4 和 IntelHex 2.3.0 完成 8 组检查。

| 序号 | 入口 | 检查内容 |
| --- | --- | --- |
| 1 | [check_project.py](../Score16_R4/Tests/check_project.py) | 两个 Keil 目标的路径、HEX 校验与向量，主仿真和备用仿真的网络连接 |
| 2 | [test_score.c](../Score16_R4/Tests/test_score.c) | 加分、犯规、换边、撤销、超时、终场、加时和 100 万次混合事件 |
| 3 | [run_hex.py](../Score16_R4/Tests/run_hex.py) 与 Score16.hex | 仿真版的按键、串口、OLED 及计时 |
| 4 | run_hex.py 与 Score16_Board.hex | 实物版按键、晶振回退、显示、计时和报警输出 |
| 5 | [check_lcd.py](../Score16_R4/Tests/check_lcd.py) | 独立验屏工程与 LCDTest.hex |
| 6 | [r4_extra.py](../Score16_R4/Tests/r4_extra.py) | 数字按键的保持、释放和异常输入 |
| 7 | [check_keys.py](../Score16_R4/Tests/check_keys.py) | KeyTest 工程与九路按键测试固件 |
| 8 | [pin_trace.py](../Score16_R4/Tests/pin_trace.py) | 无 OLED 应答时的 PB10 脉冲和串口事件 |

第 2 组会重新编译当前的计分规则源码。后六组运行的是 Build 中的 HEX，使用软件模拟 Cortex-M3 指令与部分外设。修改源码后，应先重新生成相应固件再检查。模拟脚本依赖随附构建的内存布局，替换编译器后可能需要调整。两张 PBM 首帧参考图应与 Tests 下的脚本一起保留。

原项目的分项命令见 [Tests/HOWTO.txt](../Score16_R4/Tests/HOWTO.txt)，这些命令需要先进入 Score16_R4 目录。单独的 KeyTest.c 和 LCDTest.c 各有自己的入口，不要加入计分项目。

## 手动复核

1. **一键一次**　实板开赛后按住 K4 两秒，A 队只加 3 分。松手后按 K8，恢复原分数。
2. **越界不入历史**　A 队 198 分时加 2 分，比分仍为 198，再加 1 分才到 199。
3. **暂停时纠错**　按 K1 停表，K9、K6 给 B 队记一次犯规，按 K8 撤销，时间应保持不变。
4. **误清空保护**　先保留非零比分。按 K9、K7、K8 取消，再按 K9、K7 等待 10 秒，两次均应保留比分。最后按 K9、K7 并在确认提示下按 K1，才清零。
5. **终场和加时**　从默认 READY 开始，按 K9、K3，用 K2 将时长减至 1 分钟，按 K1 保存，再按 K1 开赛。计分后等到 END，检查停表和报警，再按 K9、K4、K1 进入默认 1 分钟加时，核对比分和犯规。

主机检查未启动 Windows 下的 Keil、Proteus VSM 或真实开发板。实际仿真画面与原板操作可分别查看 [仿真录屏](media/simulation.mp4) 和 [实板录像](media/board.mp4)。
