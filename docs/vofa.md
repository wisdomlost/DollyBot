# VOFA+ 无线调参

**调车操作、状态位与 App 验收见[调车手册](tuning.md)。** VOFA+ 支持主动测试，请使用受控的私有热点，首次测试前先架空并固定车辆。

## 先手转车轮检查编码器

先按开发板选择 ESP-IDF v5.5.4 工程。两个工程都使用实车主板的 STM32 固件，只能给对应型号的开发板下载。

| 开发板 | 工程 | 功能 |
|---|---|---|
| ESP32-S3 N16R8 | `firmware/esp32s3_vofa`，目标 `esp32s3` | VOFA+ 采集和限时测试，可选 App 局域网控制 |
| 经典 ESP32 | `firmware/esp32`，目标 `esp32` | VOFA+ 采集和限时测试，手机经典蓝牙 SPP 控制 |

### ESP32-S3 N16R8 的三根线

接线前断开所有电源，包括 USB。架空并固定车身，断开电机动力和云台供电，保留四轮编码器线。以下以 2.4 GHz 无线模组 ESP32-S3-WROOM-1-N16R8（贴片，按型号搜）的开发板为例，按板上 IO 编号识别，电平为 3.3 V。主板使用 STM32F405RGT6TR（LQFP-64，C2054141）及下沿丝印为 `GND TX RX ESP32_5V` 的 2.54 mm 直插四针串口（U10，C32713270）。

| 从 | 到 | 网络 |
|---|---|---|
| S3 开发板 GND | 主板四针串口第 4 脚 GND | GND |
| S3 开发板 GPIO17，UART1 TX | 主板四针串口第 2 脚 RX，接 STM32 PB11 | RX_1 |
| STM32 PB10，经主板四针串口第 3 脚 TX | S3 开发板 GPIO18，UART1 RX | TX_1 |

主板逻辑单独供电，S3 开发板通过 USB 供电，四针口第 1 脚 `ESP32_5V` 悬空。串口为 115200、8N1。S3 没有 GPIO25，GPIO26 属于存储器相关引脚，不能套用经典 ESP32 的 25/26 接法。参见[乐鑫 GPIO 说明](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/api-reference/peripherals/gpio.html)。

### 第一次观察

1. 按下文连接后，在 VOFA+ 中发 ASCII `ODOM` 加换行，或以 HEX 发送 `4F 44 4F 4D 0A`。每次重新连接都要重发。先看 ch0 是否递增。
2. 依次按小车前进时的滚动方向手转左前、右前、左后、右后轮。应分别只有 ch2、ch3、ch4、ch5 中对应的一路明显增加。反转时同一路应减少。若串轮或反号，先核对线束和方向。
3. 四轮通过后，断开电机动力，在平地直推一段已知距离。记录距离、起点和终点的 ch6，按下文计算系数。当前临时系数为 `0.0005f`，实际毫米系数等于直推毫米数除以 ch6 增量。配置为 0 时可读累计计数，不能行驶。

## 调试板接法

核对了本地 `ParamDeck_copy.eprj2` 的串口页、主板[网表](../hardware/netlist/主板.enet)与 PCB 网络。两块主控均为 STM32F405RGT6TR（LQFP-64，C2054141），主板两组 2.54 mm 直插四针排针（C32713270），调试板两组 2.54 mm 直插四针排针（PZ254V-11-04P，按型号搜）。调试板 3.3 V 双向串口电平转换器（TXU0202DCUR，VSSOP-8，按型号搜）需要目标侧参考电压。**断电接线，按脚号和网络核对，不能把主板 5V 引脚接到 VTREF。** 所有串口均为 115200、8N1。

### 实车常驻接法，CH1 接主板第二串口

S3 按上表接主板第一串口，保持不变。调试板另接自身电源，CH2 留空。主板第二串口用 [UART4 的 PC10 / PC11](https://www.st.com/resource/en/datasheet/stm32f405rg.pdf)，固件已初始化。

| 从 | 到 | 网络 |
|---|---|---|
| 主板第二串口（U20）1 脚 3V3 | 调试板 CH1（H1）1 脚 VTREF | +3V3_SYS → UART_CH1_VTREF_CONN |
| 调试板 USART2 PA2，经 CH1 第 2 脚 TX | 主板第二串口第 2 脚 RX，接 PC11 | UART_CH1_TX_CONN → RX_2 |
| 主板 UART4 PC10，经第二串口第 3 脚 TX | 调试板 CH1 第 3 脚 RX，接 PA3 | TX_2 → UART_CH1_RX_CONN |
| 主板第二串口第 4 脚 GND | 调试板 CH1 第 4 脚 GND | GND |

### 脱车检查，CH2 单接 ESP32

先断开 CH1 和 S3 到主板的线。S3 用原程序，调试板开 `DollyBot → Virtual pose → Virtual TX` 再连 App，进入 `RX data` 看摇杆和云台命令。只验证收发和模拟位姿，不支持完整实车回放。测完关 Virtual TX，断电恢复常驻接法。**同一块 S3 的 UART 不可同时接 CH2 和主板。** 有需要才给备用板配同款固件，两块不要同时抢同一个 VOFA+ 客户端。

| 从 | 到 | 网络 |
|---|---|---|
| S3 开发板 3V3 | 调试板 CH2（H4）1 脚 VTREF | 3V3 → UART_CH2_VTREF_CONN |
| 调试板 USART3 PB10，经 CH2 第 2 脚 TX | S3 开发板 GPIO18 RX | UART_CH2_TX_CONN → UART1_RX |
| S3 开发板 GPIO17 TX | 调试板 CH2 第 3 脚 RX，接 PB11 | UART1_TX → UART_CH2_RX_CONN |
| S3 开发板 GND | 调试板 CH2 第 4 脚 GND | GND |

若实际使用经典 ESP32-WROOM-32E（2.4 GHz 贴片模组，按型号搜），改用 `firmware/esp32` 和经典蓝牙 SPP。在主板与调试板中二选一接入。开发板独立供电，主板串口 1 脚 5V 悬空。

| 场景 | 从 | 到 | 网络 |
|---|---|---|---|
| 实车 | 经典 ESP32 GPIO25 TX | 主板第一串口第 2 脚 RX，接 PB11 | UART1_TX → RX_1 |
| 实车 | 主板 PB10 经第一串口第 3 脚 TX | 经典 ESP32 GPIO26 RX | TX_1 → UART1_RX |
| 实车 | 经典 ESP32 GND | 主板第一串口第 4 脚 GND | GND |
| 脱车 | 经典 ESP32 3V3 | 调试板 CH2 第 1 脚 VTREF | 3V3 → UART_CH2_VTREF_CONN |
| 脱车 | 调试板 PB10 经 CH2 第 2 脚 TX | 经典 ESP32 GPIO26 RX | UART_CH2_TX_CONN → UART1_RX |
| 脱车 | 经典 ESP32 GPIO25 TX | 调试板 CH2 第 3 脚 RX，接 PB11 | UART1_TX → UART_CH2_RX_CONN |
| 脱车 | 经典 ESP32 GND | 调试板 CH2 第 4 脚 GND | GND |

## 构建与下载

Windows 建议把整个分支克隆到纯英文短路径（如 `E:\DollyBot`）。本机 CMake 3.30.2 在中文路径配置调试板时会退出。保留 `firmware/shared` 与调试板目录的相对位置。

| 对象 | 操作 |
|---|---|
| 主板 | Keil 选 DollyBot_F405，Rebuild 后用 ST-Link / SWD 下载应用。先备份程序和轨迹，按应用扇区写，避免整片擦除 |
| 调试板 | 进入 [firmware/paramdeck](../firmware/paramdeck/)，用 Arm GNU、CMake 和 Ninja 依次运行 `cmake --preset Release`、`cmake --build --preset Release`。用 STM32CubeProgrammer 经 ST-Link / SWD 选 `build/Release/ParamDeck.elf` 下载。两块都是 F405，一次只接待写入那块的调试口 |
| ESP32 | 对应工程内 `idf.py menuconfig`、`idf.py build`，核对串口和分区后烧录。无自动复位时按住 BOOT、短按 EN 后松开 BOOT，选实际端口，烧完按 EN 重启 |
| 手机 | 在 `android` 运行 `.\gradlew.bat testDebugUnitTest assembleDebug`。安装 `app/build/outputs/apk/debug/app-debug.apk`。S3 走同网 Wi-Fi TCP 9001，按提示允许[本地网络访问](https://developer.android.com/about/versions/17/behavior-changes-17)。经典 ESP32 在系统中配对 DollyBot-ESP32，App 设备页刷新连接 |

手机和 S3 应能直接互通。S3 用随机挑战和 HMAC-SHA256 校验 App 密钥，后续数据未加密，VOFA+ 无单独认证，只在可信私有热点使用。S3 只连 App 时可将 VOFA+ 电脑 IP 留空。使用手机控制时调试板只读。

## 连接

1. 在电脑上运行 `ipconfig`，记下与小车位于同一网络的网卡 IPv4。实验室使用独立的私有 2.4 GHz Wi-Fi，或让 ESP32 加入电脑开的 2.4 GHz 热点。
2. 在所选工程目录中运行 `idf.py menuconfig`。进入 **DollyBot VOFA+**，填写 Wi-Fi 名称、WPA2 密码和电脑 IPv4，然后运行 `idf.py build`。电脑开热点时填写热点虚拟网卡的 IPv4。电脑地址留空时无线遥测关闭。配置会进入本机 `sdkconfig` 和编译产物，不要对外分发含密码的文件。经典 ESP32 若沿用旧 `sdkconfig`，在 **Partition Table** 选择 **Single factory app (large), no OTA**。S3 工程默认使用 16 MB Flash 和 USB Serial/JTAG 控制台。
3. 使用更新后的 STM32 和 ESP32 固件。首次用新版 ESP32 固件时需要一并更新分区表。在电脑的 VOFA+ 里选择 **TCP 服务端**，监听端口 **9000**，协议引擎选 **FireWater**，启动监听。ESP32 联网后会主动连到电脑。Windows 防火墙可给 VOFA+ 放行当前实验网络的入站连接。
4. 在 VOFA+ 的发送区以 ASCII 发送一条模式命令，末尾加换行（LF 或 CRLF）。也可以把命令绑定到 VOFA+ 按钮。连接时默认暂停采集，命令切换后只发送当前组，发送 `OFF` 暂停。TCP 断开后重新连接，需要重新选择一组。
5. 波形图 Δt 设为 20 ms。先隐藏 ch0、ch1，按组绑定实际需要的曲线。ch0 为 STM32 时间（ms），掉帧时用它计算间隔。ch1 是状态位。

## 命令与通道

四轮顺序为左前、右前、左后、右后。右移、前进和顺时针为正。相对单位 U 在里程标定后才对应毫米。

| 单发选组 | 当前组通道 |
|---|---|
| `SPEED` | ch2～5 四轮斜坡目标速度，ch6～9 四轮反馈速度（U/s），ch10～13 带方向 PWM（%） |
| `RATE` | ch2 目标角速度，ch3 实际角速度（°/s），ch4 差速输出（U/s） |
| `ANGLE` | ch2 目标航向，ch3 积分航向，ch4 最短角差（°），ch5 调参目标角速度或主模式回放阶段 |
| `ODOM` | ch2～5 累计计数，ch6 总和，ch7～8 X/Y，ch9 系数，ch10 静止毫秒，ch11 零偏，ch12 角速度，ch13 航向 |
| `X`、`Y` | ch2～4 目标、实际、误差，ch5 本轴速度指令，ch6 另一轴位置，ch7 航向误差，ch8 目标角速度，ch9 回放阶段，ch10 本轴速度，ch11 D 项 |
| `OFF` | 退出调参并停止波形。App 行驶时使用 App 停止 |

**状态位速查。** ch1 是各位之和。1 运动授权，2 IMU 有效，4 采零完成，8 系数有效，16 航向闭环，32 电压正常，64 电源故障，128 调参，256 待启动，512 静止满 5 秒，1024 手机接管，2048 授权超时，4096 调试板接管。失效字段可能填零。调试板看 `ESP` 后的累计收包数和当前采集组，发 ODOM 后数字应增加。若 `WAIT CH1` 先查参考电压、串口和主板固件。`REMOTE` 时先断手机或从电脑发 MAIN。

- 单轮页面改 Kp / Ki / Kff，每格 0.00005。TURN 改 Kp / Ki，YAW 改 Kp，STEPX、STEPY 改 Kp / Kd，普通每格 0.1，Kd 每格 0.05。ALL 只测试。停稳且未启动才能编辑。主板回传的是实际参数，调好记下后写回源码。
- 零偏在连续静止 5 秒内求均值，编码器增量须全零、角速度绝对值 <3 °/s、加速度模长接近 1 g。按 [ICM-42688-P 手册](https://product.tdk.com/system/files/dam/doc/product/sensor/mortion-inertial/imu/data_sheet/ds-000347-icm-42688-p-v1.6.pdf) 配置 `0x4F = 0x06`，1 kHz，三轴 ±2000 °/s，Z 轴每计数为 2000/32768 °/s。控制约 5 ms 一次，VOFA+ 约 20 ms 一帧，调试板 100 ms 一帧。
- 主板第二串口使用 `0x72` 和 `0x94`。调试板与无线采集可独立选组，只有发起试验的一端能控制该试验。调试板调车时，电脑按需要发被动选组命令。主板、调试板和 ESP32 共用 [tuning_wire.h](../firmware/shared/tuning_wire.h)，修改协议后重新编译并烧录受影响的板子。

## 试验命令和协议

单发 `LF`、`RF`、`LR`、`RR`、`ALL` 选轮。调角速度及其外环前单发 `ZERO` 并保持静止 5 秒，完成后才能选 `TURN`、`YAW`、`STEPX`、`STEPY`。每次选定后，确认 ch1 含 256，才周期发送 `GO` 或 `BACK`（100 ms）。先关闭周期发送，再用 `STOP` 中止或 `MAIN` 退出调参。运动期间切换到另一采集组会停止试验。

- `0x70` 为会话 0 的单字节选组，0～6 依次为 OFF、SPEED、RATE、ANGLE、ODOM、X、Y。ESP 每 250 ms 刷新，STM32 端 1 秒过期。刷新不授权运动。
- `0x71` 为会话 0 的单字节试验动作，编码见 [tuning_wire.h](../firmware/shared/tuning_wire.h)。桥接器仅根据收到的明确指令生成，独立递增序号。重复 GO 帧不能续期，新包只能续到本次固定结束时间。手机有会话时动作被忽略。
- `0x93` 为会话 0 的遥测，首字节为组号，随后为小端 float32。ESP 只向 VOFA+ 发送当前组的 FireWater 文本。App 的状态和轨迹数据走独立会话，主模式仍能看曲线。

[VOFA+ 命令配置](https://www.vofa.plus/docs/learning/start/data_cmd_parameter/) · [FireWater 数据格式](https://www.vofa.plus/docs/learning/dataengines/firewater/) · [ESP32 无线共存说明](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32/api-guides/coexist.html)
