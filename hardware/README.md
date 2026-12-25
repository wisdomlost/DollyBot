# DollyBot 硬件资料索引

## 当前工程（2026-12-25 整合）

使用嘉立创 EDA 专业版打开 [DollyBot_V1.eprj3](DollyBot_V1/DollyBot_V1.eprj3)，保留整个 `DollyBot_V1/` 文件夹。三块板共用这个工程入口。

| 板卡 | 设计来源 | 原理图 | PCB | 已有导出网表 |
| --- | --- | --- | --- | --- |
| 主板 | 12 月 9 日 `8870f3c`，`feature-zjy` 已包含此版 | [主板各页](DollyBot_V1/sch/mainboard/) | [主板 PCB](DollyBot_V1/pcb/PCB_mainboard.epcb2) | [12 月 8 日](netlist/主板.enet) |
| 磁编码器板 | 12 月 10 日 `feature-zjy` 的 `d357627` | [磁编码器原理图](DollyBot_V1/sch/encoder/encoder.esch2) | [磁编码器 PCB](DollyBot_V1/pcb/PCB_encoder.epcb2) | [12 月 10 日](netlist/磁编.enet) |
| 双路驱动板 | 保留 `DollyBot_Integrated` 中 11 月 28 日去除丝印的版本，文件与 `5f168e6` 一致 | [驱动原理图](DollyBot_V1/sch/driver/driver.esch2) | [驱动 PCB](DollyBot_V1/pcb/PCB_driver.epcb2) | [11 月 24 日提交](netlist/driver.enet) |

`feature-zjy` 里的驱动板 PCB 和原理图与两分支共同祖先 `1ec1d58` 相同。整合时保留了驱动板较新的文件和相应工程索引。整车联调见[示教与回放](../docs/replay.md)和[无线调参](../docs/vofa.md)。

### 网表与版本差异

按器件唯一标识和引脚编号对比 PCB 保存的网络名与仓库中的导出网表，磁编码器板 28 个焊盘全部一致。以下差异在来源文件中已存在。

- **主板**的 463 个焊盘中有 461 个一致。卧式插件电池接口 `XT60PW-F`（C428722，图上位号 U8）的 1、2 号槽形焊盘在 PCB 中为 `VBAT_IN`，旧网表中均为空。12 月 9 日电源原理图晚于这份网表，需重新导出并核对固定片与端子的实际通断关系。
- **驱动板**的 0805 指示灯 `NCD0805R1`（C84256，图上位号 LED4）在 PCB 和网表中使用了不同的封装库条目，1、2 脚的网络顺序相反。另一颗同型号指示灯（图上位号 LED5）只出现在 PCB 中。装配前需核对封装焊盘编号、极性及器件清单。
- [12 月 8 日修改记录](docs/修改内容和建议.txt)和[12 月 9 日主板审核](docs/mainboard-pcb-review-20261209.md)保留了当时的意见。审核覆盖 20:19 保存版，当前主板 PCB 保存于 20:25。采购前需按当前工程复核 [BOM](bom/)，制板前需在 EDA 内重新检查原理图与 PCB 一致性并运行 ERC、DRC。本次整合未进行实物验证。

## 目录结构

| 路径 | 放什么 |
| --- | --- |
| `hardware/docs/` | **正式设计文档**，给别人看的都在这一个地方 |
| `hardware/bom/` | 采购与下单文件：BOM 表（xlsx/csv/md） |
| `hardware/netlist/` | 立创EDA 导出的网表 `.enet` |
| `hardware/DollyBot_V1/` | 立创EDA 专业版工程（`.eprj3` 文件夹工程） |
| `hardware/private/` | 私有草稿、临时脚本、截图；已 gitignore，不推送 |
| `tools/` | 仓库级脚本，如主机测试 `test.ps1` |

约定：正式文档只进 `docs/`，不要在 `hardware/` 顶层散放；一次性的东西进 `private/`。

## 文档

| 文档 | 内容 |
| --- | --- |
| [hardware-plan.md](docs/hardware-plan.md) | 硬件架构审查、STM32 资源分配与引脚复用校验、电源架构、接口定义、实施顺序。 |
| [component-selection.md](docs/component-selection.md) | 关键器件选型清单（含留空项）、电机—驱动—电池匹配矩阵、BOM 成本估算、待确认问题。 |
| [power-redesign.md](docs/power-redesign.md) | 电源方案重做：拓扑取舍、器件选型、与旧方案的差异。 |
| [Power_page.md](docs/Power_page.md) | 电源页逐页说明与器件参数（附 [power-topology.png](docs/power-topology.png)）。 |
| [gimbal-power-wiring.md](docs/gimbal-power-wiring.md) / [gimbal-wiring-guide.md](docs/gimbal-wiring-guide.md) | 云台供电与接线。 |
| [encoder-board-design.md](docs/encoder-board-design.md) / [encoder-wiring.md](docs/encoder-wiring.md) | 编码器板设计与接线。 |
| [gyro-board-design.md](docs/gyro-board-design.md) | 陀螺仪板设计。 |
| [uart-extension-plan.md](docs/uart-extension-plan.md) | UART 扩展与主板 5P 接口定义。 |
| [driver-board-bom.md](bom/driver-board-bom.md) | 双路驱动板 BOM、金额、下单方式、接线与待定问题。 |
| [AI_WORK_NOTES.md](docs/AI_WORK_NOTES.md) | 画板工作笔记：EDA 工程状态、引脚—网络表、MCP 操作速查。 |
| [learning-path.md](docs/learning-path.md) | 学习路线与资料索引。 |
| [eprj3-intro.md](DollyBot_V1/eprj3-intro.md) | 立创EDA 文件夹工程格式说明。 |

## 2026 年 11 月 20 日方案记录

以下内容保留早期选型、验证范围及当时的待办。当前版本以文首列出的工程文件为准。

### 当时的设计决策

来自 V0.9 需求、`config.md`、现有工程和 2026-10-27 的用户确认：

- 四轮麦克纳姆轮底盘，4 个直流电机；**电机为 RC380**，具体型号、额定电压、堵转电流待确认。
- **RC380 是否自带 AB 相编码器暂不确定**；主板先预留 4 路编码器接口和 RC 滤波，首版可按开环运行，后续加装编码器再闭环。
- 运动主控 STM32F405RGT6，LQFP64。
- ESP32 与 STM32 分离，通过 UART 通信；ESP32 负责 Wi-Fi、手机 APP、路径存储和用户交互。
- **已有电机驱动板**；每路控制接口已确认 **PWM+DIR**，主板提供 4 路 PWM + 4 路 DIR + 可选 EN/FAULT。
- 动力电池采用 **3S** 带 BMS 的成品可拆卸电池包，外置专用充电器；主板不做充电。
- **主板转接 3S 给驱动板**：电池 → 保险丝 → 防反接 → 主开关 → J20 → 驱动板；主板同时从 VM_BAT 取电给 5V/3.3V 逻辑。
- 第一版只设计 STM32 运动控制主板，不新增 ESP32 专用 PCB；ESP32 采用 **6Pin 排线接现成开发板**。
- 板载六轴 IMU 采用 **ST LSM6DSO**（I²C）。
- 预算按安全方案估算，不设硬上限；优先保证电池、保险丝、驱动接口和线径。
- EDA 使用嘉立创 EDA 专业版。
- 运动安全期限 500 ms、独立检查任务、ping 不刷新期限、新会话必须停机；这些是固件约束，硬件必须提供默认关闭的电机使能。

### 当时的验证边界

- 引脚复用：用本机 STM32CubeMX MCU 数据库 `STM32F405RGTx.xml` 对 51 个 I/O 逐一校验，全部通过；并与 ST DS8626 Rev 12 的 LQFP64 引脚表交叉核对。
- 定时器、编码器模式、VCAP、去耦、复位、BOOT、HSE：依据 ST DS8626 Rev 12、AN4488、RM0090。
- 器件价格：早期文档中的价格是"参考区间"，未核实；驱动板 BOM 里的价格是 2026-11-20 从立创商城/嘉立创接口核到的实价。
- 未做任何硬件测试。

### 当时的阻塞项（按优先级）

| 优先级 | 待确认 | 影响 |
| --- | --- | --- |
| 1 | RC380 额定电压（是否 3S 可用）、额定/堵转电流、是否带 AB 相编码器、轴径/减速比 | 3S 是否过压、保险丝、主开关、J20 端子/线径、驱动板是否够用、闭环是否可实现 |
| 2 | 已有驱动板的额定/峰值电流、逻辑电平、EN/STBY、FAULT/IS、J3 引脚定义 | 3.3 V 能否直驱、硬件停机方式、控制接口定稿 |
| 3 | 3S 电池容量/持续/峰值放电、BMS、连接器 | 续航、保险丝、线径、XT30/XT60 |
| 4 | 底盘/麦轮尺寸、安装孔、RC380 轴匹配；ESP32 具体板型和 UART GPIO | 板框、接插件、机械干涉、6Pin 线序 |
| 5 | 在 `hardware/DollyBot_V1/` 重建，还是恢复旧 `.epro2` | 后续原理图工作流；未确认前不覆盖 |

### 当时的后续计划

1. 回答 [component-selection.md](docs/component-selection.md) 中的关键问题，优先确认 **RC380 的额定电压/堵转电流/是否有编码器**，以及 **已有驱动板的型号/控制接口/电流能力**。
2. 确认 3S 电池容量/放电能力、底盘/麦轮尺寸和 ESP32 具体板型。
3. 确认是在 `hardware/DollyBot_V1/` 新工程中重建最小系统，还是恢复旧工程继续；未确认前不覆盖任何工程。
4. 冻结接口和电源拓扑后，再按 [hardware-plan.md](docs/hardware-plan.md) 的阶段 1–6 完善原理图，最后才进入 PCB 布局。

## 历史工程

旧版工程没有丢，仍在 git 历史里，恢复命令只写入 `build/` 或新目录，不覆盖当前工程：

```bash
git show HEAD:hardware/DollyBot_STM32_V1_MCU_Core.epro2 > build/eda-work/DollyBot_STM32_V1_MCU_Core.epro2
git show :hardware/DollyBot_STM32_V1.eprj2 > build/eda-work/DollyBot_STM32_V1.eprj2
git show HEAD:hardware/MCU_Core.md > build/eda-work/MCU_Core.md
git show HEAD:hardware/Power_Stage1_Review.md > build/eda-work/Power_Stage1_Review.md
```

`build/` 不入库。
