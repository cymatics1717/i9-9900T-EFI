# 硬件与功能支持清单 — i9-9900T 黑苹果

- 采集时间：2027-01-01，本机实机输出（`system_profiler` / `ioreg` / `pmset` / `kmutil`）+ `worklog.md`（2026-12-29/30 验证记录）+ 工作区 EFI 配置解析
- 主系统：macOS 15.8.5 Sequoia（24H350），SMBIOS 伪装 iMac19,1（Intel 原生平台，Kernel Patch 0 条启用）
- 启动：EFIPART（disk0s3，3.2G）上的 OpenCore，两棵并行 EFI 树（`EFI/OC/` 与 `EFI.15.perfect/OC/`），每棵多份 config 副本并存
- 状态标记：✅ 已验证可用，⚠️ 部分可用/有限制，❌ 不可用，⏸ 有意关闭

## 一、硬件清单

| 部件 | 规格 | 状态 |
|---|---|---|
| 主板 | Coffee Lake 平台主板（型号未记录，LGA1151v2 + UEFI，定制 DSDT 基础） | ✅ |
| CPU | Intel Core i9-9900T，8 核 16 线程，2.10 GHz（35W T 系列） | ✅ |
| 内存 | 64 GB | ✅ |
| 核显 | Intel UHD Graphics 630（CoffeeLake-S GT2，共享显存最高 1536 MB） | ✅ |
| 显示器 | 2560×1440@60 原生面板（采集时输出 2048×1152@60，两种 1x 模式均已实测可切换） | ✅ |
| 有线网卡 | Intel 千兆以太网，IntelMausi 驱动（en0，1000baseT 全双工 loop） | ✅ |
| 无线网卡 | Intel Wireless（PCI 8086:24xx），AirportItlwm 2.4.1，当前 802.11ac 已连接 | ✅ |
| 蓝牙（内置） | Intel AX210 蓝牙模块（XH00 内部口 HS13，USB 8087:0032） | ✅ 已启用并实测可用（`AX210BTFix 1.1.0` + `IntelBluetoothFirmware 2.5.1` + `BlueToolFixup 2.7.2`） |
| 蓝牙（外置） | TP-Link UB500（Realtek RTL8761BU，2357:0604）USB 接收器 | ⚠️ 采集时未插入 |
| 声卡 | 板载 HD Audio（AppleALC + AppleALCU）：Built-in Input（内置麦克风）/ Line In / Built-in Output 齐全 | ✅ |
| USB 控制器 | 单个 Intel XHCI（Root Hub Simulation，USBToolBox 方案，UTBMap 26 性格口） | ⚠️ 见功能表 |
| USB 设备 | Logitech USB Receiver、BJX 2.4G Receiver 在线（常驻 Kernel USB 断言，睡眠唤醒源） | ✅ |
| 传感器 | VirtualSMC + SMCProcessor + SMCSuperIO（温度/风扇可读） | ✅ |
| 存储 | 2TB 盘：标准 EFI 209MB（仅固件文件，非启动盘）、EFIPART 3.2G（OpenCore 双树）、APFS 容器（Sequoia `hackintosh` 1.8TB Data 为主系统，另有 Tahoe 卷 12.6G 系统 + 100.2G Data） | ✅ |

## 二、功能支持（macOS 15.8.5 Sequoia 为主系统）

| 功能 | 状态 | 说明 |
|---|---|---|
| 图形加速 | ✅ | Metal 3，UHD 630（Lilu + WhateverGreen，`AAPL,ig-platform-id=0900a53e`） |
| 显示分辨率 | ✅ | 原生 2560×1440@60 与 2048×1152@60 双模式实测可切换（displayplacer，1x 模式）；Tahoe 卷对应修复见 worklog §11/§12 |
| 有线网络 | ✅ | IntelMausi，en0 千兆已连接 |
| Wi-Fi 上网 | ✅ | AirportItlwm，802.11ac 已连接（Sequoia 用 Kexts-Sequoia 版驱动，Tahoe 另有 Kexts-Tahoe 版） |
| 音频输入/输出 | ✅ | 板载麦克风/线路输入/输出齐全，AppleALC |
| 蓝牙 | ✅ 已验证可用 | 板载 Intel AX210（`8087:0032`，HS13 内置口）已通过自研零 USB 钩子 Lilu 插件 `AX210BTFix.kext v1.1.0` + `IntelBluetoothFirmware 2.5.1` + `BlueToolFixup 2.7.2` 彻底修复（worklog §15）；`IntelBTPatcher` 与 `RTLBluetoothFirmware` 停用。实测地址 `28:A0:6B:90:67:52`、`State: On`、固件 `v13719 c13719`、`Transport: USB`、`bluetoothd` `runs=1` 零 `718` 报错、CPU `0.6%`（3 分钟累计 1.7s），BLE 扫描已实时发现附近设备（`zuse’s iPhone`，RSSI -50） |
| 连续性（AirDrop/接力） | ❌ | itlwm 无 AWDL 且 UB500 不支持 Continuity（worklog §10） |
| USB 端口映射 | ⚠️ | UTBMap 26 性格口（HS01-14、SS01-10、USR1-2，HS13 内置蓝牙=255）；因单控制器超 15 口上限，配置中 `XhciPortLimit=True` 强制开启（官方标注仅调试用途，长期开启有数据与唤醒风险，建议后续收敛地图后关闭）。物理口逐口全量实测未做，仅接收器/蓝牙等在用设备位置已记录 |
| 睡眠（S3） | ✅ | 已验证：`pmset sleepnow` 真睡眠 + 有线键盘唤醒成功（worklog §7.2）；两接收器插回后系统真睡眠后不再秒醒（初次秒醒为睡眠入口窗口期 HID 干扰） |
| 自动睡眠计时 | ✅ | 平衡方案已启用：system sleep 30 分钟、displaysleep 10 分钟、disksleep 10 分钟（worklog §7.3）。注意 `ttyskeepawake=1`：活动终端/SSH 会话存在时可推迟自动睡眠 |
| 休眠到磁盘 / standby | ✅（2027-01-01 启用并验证） | `hibernatemode=3`（睡眠写 `/var/vm/sleepimage`，实测 2.0G 压缩镜像）+ `standby=1`、`standbydelaylow=3600`（睡 1 小时后关断内存电源转休眠，唤醒从磁盘恢复）；60 秒延时下睡 313 秒唤醒恢复正常后已改回 3600。脚本：`power-save-hibernate.sh`；回滚：`pmset -c hibernatemode 0 standbydelaylow 86400 standbydelayhigh 86400` |
| 低功耗策略 | ✅ | powernap=0、womp=0、proximitywake=0、tcpkeepalive=0、networkoversleep=0（睡眠期不保活网络，Find My 等失效） |
| CPU 电源管理 | ✅ | Intel 原生 XCPM + HWPEnabler，`com.intel.driver.EnergyDriver` 已加载，真实 C-state 空闲（对比 AMD 机为假电源管理） |
| 传感器数据 | ✅ | SMCProcessor/SMCSuperIO 已加载，温度/风扇可读 |
| USBWakeFixup | ⚠️ | kext 已加载但无服务实例（缺 USBX `_PRW`，worklog §7.1），对睡眠无实际作用，仅保留不影响启动 |
| 多系统 | ✅ | Sequoia（主）+ Tahoe 卷并存于同一 APFS 容器；Tahoe 的 2560×1440@1x 显示修复已改 EFI 与用户级偏好，系统级 WindowServer plist 尚待 `sudo fix-tahoe-resolution.sh` 补齐（§11） |
| Secure Boot | ⏸ | `SecureBootModel=Disabled`（UB500 的 RTLBluetoothFirmware 前置条件之一） |

## 三、已知限制与风险

1. **双 EFI 树 + 多配置副本并存**是本项目最大维护风险：`EFI/OC/config*.plist`（4 份）与 `EFI.15.perfect/OC/config.plist` 须同步修改，或收敛为单一配置（worklog §9）。
2. **工作区副本与 EFIPART 现行配置已不一致**：工作区 `EFI/OC/config.plist` 中 IntelBluetoothFirmware 仍为启用、无 RTLBluetoothFirmware 条目，与 EFIPART 按 §10 修改后的状态不同（EFIPART 为真实启动源）；后续应以 EFIPART 为准同步回工作区。
3. **XhciPortLimit=True** 长期开启存在官方警告风险；地图收敛到 ≤15 口后应关闭并复测睡眠。
4. **UB500 易失固件**：睡眠 USB 断电后可能丢失补丁固件，重插/重启由 RTLBluetoothFirmware 重新上传；新设备发现窗口较短、挑时序（上游已知限制）。
5. **主板型号未记录**：后续如需，先从主板丝印或 BIOS 信息补录。

## 四、当前已加载第三方驱动（采集时，Sequoia 会话）

Lilu 1.7.3、VirtualSMC 1.3.8、SMCProcessor、SMCSuperIO、WhateverGreen 1.7.1、IntelMausi 1.0.8、AppleALC 1.9.8、AppleALCU、HWPEnabler、USBToolBox 1.2.0（+ UTBMap）、USBWakeFixup（惰性）、AirportItlwm 2.4.1、IntelBluetoothFirmware 2.5.1、AX210BTFix 1.1.0、BlueToolFixup 2.7.2、Intel EnergyDriver。

未加载：IntelBTPatcher（停用，Sequoia XHCI 冻结）、IntelBluetoothInjector（停用，Monterey+ 无需）、RTLBluetoothFirmware（按 §15 停用，改用板载 AX210）、SMCLightSensor、SMCBatteryManager、RealtekR1000SL、HibernationFixup、VoodooHDA、USBInjectAll、USBPorts（本机用 USBToolBox 方案替代）。

启动参数（Sequoia 实时 NVRAM）：`darkwake=0 keepsyms=1 nvfbhidpi=1`（Tahoe 配置已按 §11 移除 `nvfbhidpi=1`）。

详细处理记录见 `worklog.md`（§1–§12），离线部署见 `offline-manual.md`。
