# USB 规划：复合设备、DFU/OTA 与手柄输入调研

## 1. 当前 USB 拓扑

| USB 口 | 控制器/模式 | 主机识别 | 用途 |
|---|---|---|---|
| **USB1 FS / FUSB**（GPIO33/34） | USB Serial/JTAG（固定调试控制器） | `303a:1001` | 烧录、JTAG、调试日志/串口监控；**不是** HUSB 复合设备的一部分 |
| **USB2 HS / HUSB**（模组 pin33/34 USBDP/DM） | USB 2.0 HS OTG，当前固定 **Device** 模式 | `cafe:7015` **USBPods S31** | 单配置 6 接口复合设备：UAC2 声卡 + CDC ACM 控制台 + HID Consumer + MSC SD 卡 |

HUSB 当前接口/端点：

- 接口 0/1：UAC2 AudioControl + AudioStreaming（只播放，2ch 16/24-bit，HS 最高 192k/24，FS 最高 96k/24）；
- 接口 2/3：CDC ACM 串口控制台（WebUI/TUI/console）；
- 接口 4：HID Consumer（蓝牙耳机 AVRCP 媒体键转发给主机）；
- 接口 5：MSC（microSD 映射为 U 盘，BOT/SCSI 单 LUN，60KiB PSRAM 缓冲）。
- 端点使用：5 IN + 3 OUT；S31 HS DWC2 资源为 16 端点（8 IN）、总 FIFO 约 4096B。
- 硬件能力：`SOC_USB_OTG_PERIPH_NUM=1`、`SOC_USB_UTMI_PHY_NUM=1`、`SOC_USB_FSLS_PHY_NUM=0`；
  S31 只有 HUSB 这一路通用 OTG，FUSB 是专用 USB Serial/JTAG 控制器，不能改造成通用 USB FS Host。

## 2. USB DFU / OTA 复合接口（计划新增，尚未实现）

### 2.1 目标

在 HUSB 复合设备中增加 **USB DFU / DFU Runtime + OTA** 通道，使应用在正常运行状态下可以
通过 USB 由主机端工具升级固件，同时保留 FUSB USB Serial/JTAG 作为独立的烧录/救砖/调试口。

### 2.2 进入方式（必须与 FUSB 烧录区分）

- **FUSB（`303a:1001`）**：保持硬件 ROM 烧录/JTAG/日志口；应用损坏、分区损坏或首次烧录时使用，
  不依赖应用固件。
- **HUSB DFU（`cafe:7015` 复合设备内的 DFU 接口）**：仅在应用已运行时提供；不允许插上 USB
  自动进入 DFU，避免正常使用被误触发。
- 建议进入方式：
  1. 控制台显式命令（如 `dfu` / `usr ota`）；
  2. WebUI 固件升级按钮（POST action）；
  3. 可选：WAKEPIN/BOOT 组合键或 NVS 请求标志，重启后进入 DFU/OTA 模式。
- 进入前必须：停止 UAC2/蓝牙/本地播放、停止 USB MSC 读写、flush NVS、通知主机安全断开，
  再切换到 DFU Runtime/重启进入 DFU 模式；可设置超时自动退出（无主机操作时回到应用）。

### 2.3 代码/配置前置条件

- TinyUSB managed component 已包含 `dfu_device.c`、`dfu_rt_device.c` 源码，但当前
  `tusb_config.h` 未启用 `CFG_TUD_DFU` / `CFG_TUD_DFU_RUNTIME`，也还没有 DFU 描述符、
  `tud_dfu_*` 回调、接口编号及字符串描述符。
- DFU 主要走控制端点 EP0；仍必须更新复合配置描述符总长度、接口索引、字符串表与静态断言，
  并按主机缓存规则提升 `bcdDevice` 或分配独立 PID（不要复用旧描述符缓存）。
- 当前 `partitions.csv` 只有单个 `factory` app（4 MB）+ `coredump` + `storage`，没有 OTA
  分区/otadata。实现 OTA 前需要规划 `ota_0`/`ota_1`/`otadata`（或确定 DFU 直接写
  factory 的安全方案），同步调整 NVS/storage 偏移、升级兼容和构建守卫；16 MB Flash 空间足够，
  但改分区表需要迁移旧 NVS/音频存储数据的策略。
- 建议流程：DFU/OTA 接收固件 → 校验镜像（应用描述符/长度/CRC，后续可选签名）→ 写 OTA
  分区 → 设置启动分区 → 重启；失败保留旧分区回滚。低电量或写入异常时拒绝升级，避免变砖。
- 主机端工具：Linux `dfu-util` / 自定义 USB control 工具；Windows DFU 驱动/WinUSB；
  WebUI/本地上位机提供进度与错误提示。

### 2.4 风险与验收

- 需回归：正常 USB 枚举不能被 DFU 接口破坏；DFU 进入/退出后 UAC2/CDC/MSC/HID 恢复；
  FUSB 仍可随时烧录救砖；升级中断电后能回滚/重新升级；Windows/Linux 识别一致。
- 在实现前，FUSB 仍是唯一可靠烧录/恢复路径；不要把 DFU 作为首次烧录手段。

## 3. HUSB 可增加/精简功能调研摘要

### 可增加（Device 模式）

| 功能 | 价值 | 主要代价 |
|---|---|---|
| **DFU/OTA（本计划）** | 应用侧 USB 升级，保留 FUSB 救砖 | 分区表、DFU 描述符/回调、校验/回滚 |
| **UAC2 麦克风输入** | ES8389 ADC/模拟麦（I2S1_DIN=GPIO19）作为 USB Mic，变双向声卡 | 增加 IN ISO 端点、UAC2 输入实体、ES8389 驱动 |
| UAC1 兼容模式 | 兼容老主机/游戏机 | 第二套描述符/配置或独立 PID |
| HID 键盘/鼠标/厂商 HID | S31 控制电脑或自定义上位机 | 端点/描述符；Windows raw HID 需 WinUSB |
| CDC ECM/NCM/RNDIS 网卡 | USB 网络/WiFi 桥接 | WiFi/lwIP + CPU/PSRAM/蓝牙共存压力 |
| MSC 只读/多 LUN | 防误写或暴露配置盘 | 需新 LUN 管理/主机兼容性 |

### 可精简

| 精简项 | 收益 | 代价 |
|---|---|---|
| 去 UAC2 | 少 ISO 端点/中断/音频类处理，CPU0 更轻 | 不能当 USB 声卡，主机格式/PipeWire 联动失效 |
| 去 HID Consumer | 少一个 IN 中断端点和媒体键泵 | 耳机 AVRCP 媒体键不能转发给电脑 |
| 去 MSC | 省 60KiB PSRAM 缓冲 + worker + SD 共享竞争 | 电脑看不到 SD 卡 |
| 去 CDC | 描述符/端点和任务最小 | WebUI/TUI/console 与主机联动全部失效 |

建议把 UAC2/HID/MSC 做成 Kconfig 可选组合（默认保持当前全功能），不要长期分叉源码；
每次改描述符都提升 `bcdDevice`/PID 并跑完整枚举回归。

## 4. 游戏手柄控制屏幕：三方案调研

> **后续目标方案 B：独立掌机/模拟器，不接电脑，采用 HUSB HS OTG Host + 外部 5V/CC 改板。**
> **当前阶段不实现 Host 端口**：现有功能板没有设计 USB Host 所需的 CC DFP/DRP + 5V VBUS
> 输出电路（BQ24075RGTR 不提供 5V OTG 升压），因此本次软件保持 HUSB Device 复合设备，
> 不实现 Host 模式、2.4G 接收机/PS 手柄 Host 支持或 Device↔Host 模式切换。方案 B 保留为
> 后续硬件改板目标；改板具备 Host 供电/CC 电路后再实施。FUSB 继续保留作烧录/JTAG/调试口。
> 详细硬件与固件前置条件见下文方案 B。

前提：RM690B0 QSPI 屏幕驱动、LVGL 页面/焦点系统和输入事件抽象目前尚未实现；手柄接入前
先完成显示与输入框架。USB 手柄控制屏幕/FC/GBA 模拟器在软件上可行，但需要先解决硬件角色
与供电。

### 方案 A：蓝牙手柄（使用手柄时不做蓝牙音乐）

- 当前 S31 BT 控制器配置为 `CONFIG_BTDM_CTRL_MODE_BR_EDR_ONLY=y`，协议栈现有 A2DP/AVRCP，
  没有 HID Host；BLE 控制器未启用。
- 经典 BR/EDR HID 手柄（部分 8BitDo/PS4 兼容模式等）可研究基于 BTstack 增加 HID Host；
  BLE HID 手柄需要启用 BLE controller + BLE HID host，占用更多内部 RAM/CPU，并与音频
  编码共存压力大。不同手柄（Xbox XInput、PS5、Switch Pro）协议/配对差异需要逐个适配。
- 优点：不占用 USB-C；HUSB 仍可接电脑做复合设备；无线。
- 代价：BT 协议栈开发量和兼容性风险最大；若手柄工作时必须停掉蓝牙音乐（CPU1/射频独占策略），
  音频只能走有线 I2S1/本地模拟器；不建议在当前 LDAC/AAC-ELD CPU 余量下同时跑 BT 音乐。
- 适用：明确要求无线、能接受停蓝牙音乐，且选经典 BR/EDR HID 手柄或接受 BLE 成本。

### 方案 B：HUSB HS 做 Host，外部提供 5V

- S31 HUSB 控制器硬件支持 OTG Host（`usb_phy_otg_set_mode(USB_OTG_MODE_HOST)`，HS UTMI）
  和 HID Host 协议；但当前 `usb_new_phy` 固定 DEVICE，managed TinyUSB 组件只编译 device
  源码，没有 host core/hcd_dwc2/HID host，需要自行补 Host 栈。
- 同一 HUSB 口不能同时是 Device 和 Host：进入手柄 Host 模式后，**UAC2 声卡、CDC 控制台、
  MSC U 盘、HID 转发都不存在**；需要显式模式切换（例如独立“游戏/手柄模式”），退出后再
  切回 PC 复合设备。
- 硬件前提：
  1. 必须由外部/电池侧提供 5V VBUS 输出并有电流限制/开关；当前 BQ24075RGTR 是充电管理，
     不能当 5V OTG 升压；SH1.0-10P 的 +5V 只是外部输入；
  2. USB-C 口 CC 角色需要 DFP/DRP（Rp）或使用独立 USB-A Host 口；如果当前 C 口硬件固定为
     UFP（Rd 下拉），直接插 C-to-C 手柄无法工作。
- 优点：复用手头 HS 端口和 S31 OTG 硬件，硬件成本最低（前提是改 VBUS/CC 可行）；全速/高速
  手柄带宽足够。
- 代价：固件需移植 USB Host + HID Host，并处理模式切换；与 PC 复合功能互斥；手柄协议兼容
  （通用 HID/D-input 最容易，Xbox XInput 等需额外 quirk）。
- 适用：设备独立运行（不接电脑）为主，偶尔插 USB 手柄玩模拟器/控屏；能接受 Game 模式期间
  没有 PC USB 声卡/U 盘。

#### 方案 B 已确认的设计边界（当前不实现，待硬件改板后实施）

- **当前状态**：功能板未做 USB Host 电路，本阶段不做 Host 端口；HUSB 继续固定 Device 模式并
  对接电脑复合设备（UAC2/CDC/HID/MSC）。2.4G USB 接收机将来在 Host 模式下可视为标准 HID
  设备直接插入（接收机自带射频，S31 只读 HID；非标准/私有协议接收机需额外适配，且需实测与
  S31 Bluetooth 2.4GHz 共存）。
- **使用场景**：独立掌机/模拟器，HUSB 插 USB 手柄控制屏幕内容；主机模式期间不接电脑，
  不提供 UAC2 声卡/CDC 控制台/MSC U 盘/HID 转发；需要 PC USB 复合功能时切回 Device 模式。
- **硬件改板要求**：
  1. USB-C/HUSB 口支持 Host/DFP 角色（CC 使用 Rp/DRP，或专用 Host 口），不能固定 UfP Rd；
  2. 为手柄提供 5V VBUS 输出：建议独立 5V 升压/电源路径 + VBUS 开关 + 限流/ESD，
     不依赖 BQ24075RGTR（充电管理无 5V 升压）；需要确认电池供电时手柄电流余量；
  3. 保留 USB1 FUSB（GPIO33/34）为烧录/JTAG 调试口。
- **固件实现前置**：
  1. 补 USB Host 栈和 HID Host（当前工程仅编译 TinyUSB Device，需引入 host core/DWC2 host/
     HID host 并实现报告描述符解析）；
  2. 增加 Device/Host 模式切换状态机和控制入口（控制台命令/WebUI/按键），切换时停止并
     安全卸载当前 USB 设备栈，Host 模式结束再恢复 Device 复合设备；
  3. 统一输入事件层（按钮/摇杆/十字键/扳机）→ LVGL 焦点/页面控制或 FC/GBA 模拟器输入；
  4. 完成 RM690B0 QSPI 驱动和 LVGL 显示后才能实际“用手柄控制屏幕内容”；
  5. 注意 CPU0 资源：Host HID 轮询开销小，但屏幕/模拟器运行需预留 CPU0 余量；
     音频输出可继续走蓝牙或 I2S1（需按模拟器/播放场景评估 CPU 预算），不依赖 USB 声卡。
- **验收清单**：USB-C 5V VBUS 输出与 CC Host 识别、FUSB 烧录正常、通用 USB HID 手柄枚举、
  按键/摇杆映射和热插拔、Host→Device 模式恢复复合设备、长时间手柄+屏幕运行稳定。

### 方案 C：独立 USB Host 口（外部 USB FS Host 芯片）

- 不能直接把 S31 的 FUSB 改造成独立 USB FS Host：S31 只有 1 个通用 OTG 控制器（HUSB），
  FUSB 是专用 USB Serial/JTAG（`USB_PHY_CTRL_SERIAL_JTAG`），`SOC_USB_FSLS_PHY_NUM=0`。
- 可行做法是新增独立硬件 USB FS Host 端口/桥接芯片：
  - MAX3421E（SPI，USB FS/LS Host，支持 HID；常见模块）；
  - CH559/CH554 等带 USB Host 的单片机（UART/SPI 与 S31 通信）；
  - 由外部芯片解析 USB HID 手柄报告，通过 UART/SPI 发给 S31 输入子系统；
  - 独立 5V VBUS 开关/限流，USB-C/A Host 口按手柄供电设计。
- 优点：HUSB 可继续同时接电脑（UAC2+CDC+MSC+HID），FUSB 继续烧录调试；手柄走独立端口，
  互不冲突；FS 12Mbps 足够 HID 手柄轮询。
- 代价：增加 BOM/PCB 面积/引脚和 5V 供电设计，需要新板或飞线验证；需写桥接芯片驱动和
  HID 报告映射；S31 端 CPU 开销很小。

### 结论建议

| 方案 | 硬件改动 | 固件工作量 | 同时接电脑复合设备 | 蓝牙音乐 | 推荐场景 |
|---|---|---|---|---|---|
| A 蓝牙手柄 | 无（需选兼容手柄） | 高（HID Host/BLE/手柄协议） | 可以 | 不建议/用户接受停 | 无线优先 |
| **B HUSB HS Host + 外部 5V（后续目标，当前不实现）** | 中（CC/5V VBUS） | 中高（补 Host 栈/模式切换） | **不可以** | 可以（视模式） | **独立掌机/模拟器、最低成本；待硬件改板** |
| C 独立 USB FS Host | 高（加 Host 芯片/口/5V） | 中（桥接 + 输入映射） | **可以** | 可以 | 想同时连电脑和手柄/长期方案 |

**后续目标选择：方案 B（HUSB HS Host + 外部 5V/CC 改板），但当前硬件没有 Host 电路，本阶段不做
Host 端口、不切换 Host 模式，HUSB 保持 Device 复合设备。** 将来功能板改版补齐 USB-C CC
DFP/DRP 与 5V VBUS 输出/限流后，再实现 USB Host/HID Host、Device↔Host 模式切换、手柄/2.4G
接收机输入映射；该模式下无 PC USB 声卡/读卡器。方案 C 保留为以后若需要“同时接电脑复合设备 +
手柄控屏”时的升级路径；方案 A 蓝牙手柄作为后续无线可选项，优先经典 BR/EDR HID 以避开 BLE
内存/共存成本。当前实现优先级仍为：驱动/显示/audio/既有 USB Device 功能，不投入 Host 端口。
