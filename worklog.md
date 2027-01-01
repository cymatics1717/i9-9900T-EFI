# Worklog — macOS 休眠与低功耗处理记录

日期：2026-12-29（晚）  
机器：黑苹果 `iMac19,1`（SMBIOS 伪装）/ Intel i9-9900T / UHD Graphics 630 / 64GB RAM  
系统：macOS 15.8.5 Sequoia（Darwin 24.6.0，x86_64）  
说明：本机还有 Tahoe（macOS 26）卷，本文档针对当前 Sequoia 系统与 EFIPART 上的 OpenCore。

## 1. 初始状态（诊断）

- `pmset -g custom`：AC 电源 `sleep=0`、`displaysleep=0`、`disksleep=0`（全部永不睡眠/关屏），`powernap=0`、`womp=0`、`proximitywake=0`，`tcpkeepalive=1`，`hibernatemode=0`，`standby=1`。
- `pmset -g log`：`Entering Sleep = 0`、`Wake from = 0`、`Failure = 0`；自 12-23 起每次开机 `Sleep/Wakes=0`，即机器历史上从未真正睡眠，全靠关机/重启过夜。
- Low Power Mode：`pmset` 输出中无此项，桌面 AC 机型默认关闭。
- 热状态：`pmset -g therm` 无热/性能警告，CPU_Speed_Limit=100，无降频。
- 显示：UHD 630，2048×1152@60Hz（Framebuffer `AppleIntelCFLGraphicsFramebuffer`）。
- USB：Logitech USB Receiver（0x14c00000，location 0x14c00000）、BJX 2.4G Receiver（location 0x14a00000）、Intel 蓝牙（内置，location 0x14d00000）。接收器有常驻 Kernel USB 断言。

## 2. 第一次处理：平衡省电方案（已回滚，见 §5）

- 工作区脚本：`power-save-balanced.sh`（语法校验通过）。目标：`displaysleep 10, sleep 30, disksleep 10, powernap 0, womp 0, proximitywake 0, networkoversleep 0, tcpkeepalive 0, hibernatemode 0, standby 1, lowpowermode 0`。
- 用户以 sudo 运行后生效（`pmset -g custom` 核实）。
- 22:02:41 手动睡眠测试失败：进入睡眠同一秒被 HID 秒醒（`DarkWake/FullWake due to HID Activity`，0 秒，WakeTime 0.471s），`AppleIntelFramebuffer` 睡眠/唤醒均 slow（1271/448ms），`apsd` 唤醒延迟 22.7s，显示器在 22:02:57、22:03:30 两次熄亮，用户按电源键重启（22:04:44，无 kernel panic）。判定为唤醒画面卡死/黑屏感知。

## 3. EFI 盘点（关键发现）

- 真正的 EFI 是 **EFIPART**（disk0s3，同一物理盘还有一块日志/工作分区性质目录），含 `EFI/BOOT/BOOTx64.efi` 与 `EFI/OC/OpenCore.efi`。
- disk0s1（标准 209MB EFI 分区）**不是** OpenCore 启动盘，内仅 `EFI/APPLE/FIRMWARE/IM191.fd`。曾误判，已纠正。
- EFIPART 上存在两棵完整 EFI 树：
  - `EFI/OC/`（主树，含 `config.plist`、`config-sequoia.plist`、`config-macos15.plist`、`config-macos26.plist` 四份副本，后三者与改动前主配置字节一致）
  - `EFI.15.perfect/OC/`（并行完整树，含单独的 `config.plist` 等多份副本）
- 启动参数（实时 `nvram boot-args` 与各配置 NVRAM 一致）：`darkwake=0 keepsyms=1 nvfbhidpi=1`。
- IGPU DeviceProperties：`AAPL,ig-platform-id = 0900a53e`（PciRoot(0x0)/Pci(0x2,0x0)）。
- Kext：Lilu 1.7.3、WhateverGreen 1.7.1、USBToolBox 1.2.0 + UTBMap（26 端口：HS01-14、SS01-10、USR1-2，HS13 connector=255 内置蓝牙）、IntelBluetoothFirmware；**USBWakeFixup.kext 存在但全部配置中均为禁用**；无 USBInjectAll/USBPorts（此机用 USBToolBox 方案）。
- ACPI：加载 `DSDT.aml`、`SSDT-AWAC.aml`、`SSDT-EC-USBX.aml`、`SSDT-PLUG.aml` 及 SSDT 2/3/8/11/12/13/14 等。
- 实测 SSDT-EC-USBX.aml 内无 `PNP0D10`/`WAKE` 字符串；ACPI 平面中 USBX@0 设备无 `_HID`/`_UID`（IOClass IOACPIPlatformDevice，`!registered !matched`）。

## 4. USBWakeFixup 启用尝试与定位

1. 先在 `EFI/OC/config.plist` 启用 USBWakeFixup（备份见 §8），重启后 `kmutil showloaded` 仍无输出。
2. 确认重启发生在修改之后、且四份副本读回均为启用 —— 推测实际启动使用的是 `EFI.15.perfect` 树（其中 USBWakeFixup 仍为禁用）。遂把启用同步到全部 4 份配置（备份见 §8）。
3. 再次重启仍未加载。手动测试：`sudo kmutil load -v -z -r "/Volumes/EFIPART/EFI/OC/Kexts" -b com.osy86.USBWakeFixup` 成功（`com.osy86.USBWakeFixup (1)`，2019 年二进制与 Sequoia 兼容）。结论：OC 注入失败点在启动配置选择/注入环节，而非 kext 不兼容。
4. 手动加载后 `ioreg -r -c USBWakeFixup` 仍无服务：personality 要求 `IONameMatch=PNP0D10` 且 `IOPropertyMatch {_UID=WAKE}`，而 USBX 设备两者皆无，故永远匹配不上。  

## 5. 回滚电源设置（保命步骤）

- 脚本：`power-rollback.sh`，用户已运行。恢复 `sleep 0, displaysleep 0, disksleep 0, tcpkeepalive 1, powernap 0, womp 0`（与初始状态一致）。此后至最终测试前，系统保持永不自动睡眠。

## 6. SSDT 补丁（最终 EFI 变更）

- 本机有 `/usr/local/bin/iasl`（20200528）。编写 `SSDT-USBWakeFixup.dsl`（源码保留于工作区）：对既有设备 `\_SB.USBX` 补 `Name (_HID, "PNP0D10")` 与 `Name (_UID, "WAKE")` 两项（原设备无此二名，纯增补，不改动原 SSDT-EC-USBX）。
- 编译：`iasl -p SSDT-USBWakeFixup SSDT-USBWakeFixup.dsl`，0 错误 0 警告，`SSDT-USBWakeFixup.aml`（89 字节，strings 含 PNP0D10/WAKE）。
- 将 .aml 复制到两个树的 ACPI 目录：`EFI/OC/ACPI/` 与 `EFI.15.perfect/OC/ACPI/`。
- 配置修改（每份先备份，PlistBuddy 手术式修改，`plutil -lint` 全部通过，差异复核仅为预期项）：
  - `EFI/OC/` 下 4 份配置：ACPI>Add 新增条目 `{Path: SSDT-USBWakeFixup.aml, Enabled: true, Comment: "SSDT-USBWakeFixup for USBWakeFixup"}`（USBWakeFixup 此前已启用）。
  - `EFI.15.perfect/OC/config.plist`：同上新增 ACPI 条目，并将 `USBWakeFixup.kext` Kernel>Add 由 `Enabled=false` 改为 `true`。

## 7. 验证结果

### 7.1 SSDT 与 kext 状态（重启后）

- `kmutil showloaded | grep -i wakefixup` → `com.osy86.USBWakeFixup (1)` 已在开机加载列表中（索引 73）✓
- `ioreg -p IOACPIPlane -r -n USBX -l` → USBX 节点现已 `registered, matched`，属性含 `"_UID" = "WAKE"`、`"name" = <"PNP0D10">`、`acpi-wake-type = 1` ✓
- `ioreg -r -c USBWakeFixup` → 仍无输出，`IOKitDiagnostics` 中 `"USBWakeFixup"=0`。即该 kext 本体已加载但未形成服务（其预期还依赖 USBX 带 `_PRW` 方法，本机没有）。**结论：USBWakeFixup 在此机为惰性状态，不作为睡眠修复的功臣记录，仅保留不影响启动。** 睡眠能工作靠的是后续受控测试证明的整机链路正常（见 7.2），与此 kext 无直接关系。

### 7.2 睡眠测试演进

| 时间 | 条件 | 结果 | 结论 |
|---|---|---|---|
| 22:02:41 | 两接收器插着，刚启用平衡计时后立即手动睡眠 | 0 秒 HID 秒醒，画面亮灭两次后卡死，强制重启 | 当时判定唤醒失败；事后看含接收器在睡眠入口触发 HID 事件的干扰 |
| 22:33:18 | 接收器未按要求拔除；显示熄灭后 8 秒内按键 | 仅显示睡眠，未进入系统睡眠（powerd `darkwakelinger` 13 秒窗口内被唤醒事件打断，`Sleep/Wakes=0`）；22:34:43 重启 | 测试无效：未越过停留期 + 接收器仍插着且有 HID tickle |
| ~22:36（用户最终报告） | 两接收器拔除，有线 Rapoo 键盘，`pmset sleepnow` 后等待再按键 | 真正睡眠，键盘可唤醒，屏幕正常 | 睡眠/唤醒链路（XHCI+核显）本身正常 |
| 随后 | 两接收器重新插回，鼠标不触碰，`pmset sleepnow` 等待 30 秒 | 一直睡着不自醒，有线键盘唤醒成功 | 接收器在系统真睡眠后不再秒醒（初次秒醒发生在睡眠入口阶段的干扰窗口） |

### 7.3 最终处理决定

- 重新运行 `power-save-balanced.sh` 启用平衡计时：关屏 10 分钟、系统睡眠 30 分钟、硬盘睡眠 10 分钟、`tcpkeepalive=0`（睡眠期间网络保活关闭，Find My 等失效）、`powernap/womp` 保持 0、Low Power Mode 显式 0、`hibernatemode=0` 不变。
- boot-args 未改动（`darkwake=0 keepsyms=1 nvfbhidpi=1` 保持，实测睡眠唤醒正常，无需 `igfxonln=1`）。

## 8. 备份文件清单

配置备份（均与对应原文件同目录）：

- `EFI/OC/config.plist.bak-sleepfix-20261229-220756`（首次启用 USBWakeFixup 前）
- `EFI/OC/config-sequoia.plist.bak-20261229-sleepfix2`
- `EFI/OC/config-macos15.plist.bak-20261229-sleepfix2`
- `EFI/OC/config-macos26.plist.bak-20261229-sleepfix2`
- `EFI/OC/config.plist.bak-usbwakefix-ssdt`、`config-sequoia.plist.bak-usbwakefix-ssdt`、`config-macos15.plist.bak-usbwakefix-ssdt`、`config-macos26.plist.bak-usbwakefix-ssdt`
- `EFI.15.perfect/OC/config.plist.bak-usbwakefix-ssdt`

工作区脚本/源码：`power-save-balanced.sh`、`power-rollback.sh`、`SSDT-USBWakeFixup.dsl`、`SSDT-USBWakeFixup.aml`（均在 `/Users/zuse/Documents/OC-EFI-i9-9900T/`）。

## 9. 遗留与注意事项

- USBWakeFixup 本体已启用但无服务实例；若今后升级系统大版本或重做 EFI，建议重新评估是否保留。
- `ttyskeepawake=1` 未改动：存在活动终端/SSH 会话时可能推迟自动睡眠，属预期行为。
- 播放音频/视频时 `coreaudiod` 的 PrevIdle 断言会正常阻止睡眠；`cloudd` 的 NSURLSessionTask 断言为短时任务，属正常。
- 两份 EFI 树并存且大量配置副本是长期维护风险：每次修改 EFI 时须同步所有实际可能启动的配置（`EFI/OC/config*.plist` 与 `EFI.15.perfect/OC/config.plist`），或收敛为单一配置。

## 10. TP-Link UB500 蓝牙接收器集成（2026-12-30）

- 设备：TP-Link UB500 Adapter，VID `0x2357` / PID `0x0604`，USB 2.0、全速，插于后置口（location `0x14b00000`，HS11），序列号/MAC `901F943FEFBE`，需 500mA。系统直接由 `bluetoothd` 接管（`UsbExclusiveOwner = bluetoothd`），无需额外第三方驱动，靠现有 BlueToolFixup 2.7.2 提供 BCM 类 personality 与厂商 ID 伪装（Vendor ID 0x004C）。
- 热插拔当时（15:29）：控制器即切换为 UB500，`Chipset: THIRD_PARTY_DONGLE, Firmware: v34657 c11, State: On`。
- 冷启动冲突（15:33 重启后）：`Address: NULL, State: Off, Chipset: BCM_4350C2, Firmware: v0 c0`；`bluetoothd` 反复启停（runs 13→17，exit code 1，spawn scheduled）。判定为内置英特尔蓝牙（8087:0032，IntelBluetoothFirmware 2.5.1）与 UB500 双控制器冷启动抢占冲突。
- 修复（15:37）：在全部 5 份配置中将 `IntelBluetoothFirmware.kext` 由 `Enabled=true` 改为 `false`（`EFI/OC/` 下 config.plist、config-sequoia.plist、config-macos15.plist、config-macos26.plist 与 `EFI.15.perfect/OC/config.plist`），每份备份为 `.bak-disable-intelbt-20261230-153708`，PlistBuddy 手术式修改，`plutil -lint` 通过，差异仅此一项。WiFi 不受影响（由 AirportItlwm 驱动）。
- 重启后验证通过：`Address: 90:1F:94:3F:EF:BE, State: On, Chipset: THIRD_PARTY_DONGLE, Firmware: v34657 c11`；`kmutil` 仅剩 BlueToolFixup、无 IntelBluetoothFirmware。
- 发现功能故障定位：控制器可 On、可读地址，但搜索不到任何设备、本机也无法被发现；热拔插复位无效。查明 UB500 芯片为 Realtek RTL8761BU（2357:0604），出厂仅 ROM 固件、必须由驱动上传补丁固件（Linux btrtl 同理），macOS 无此驱动，故表现为可枚举可初始化但扫描无效。此前 15:29 热插拔时显示的 `Transport: USB` 与冷启动后的 `Transport: UART` 均属 BlueToolFixup 克隆 personality 的表象，不作判据。
- 集成 `RTLBluetoothFirmware.kext`（开源项目 bennetzakaria/RTLBluetoothFirmware v1.0.0 预编译版，bundle `com.opendev.RTLBluetoothFirmware` 版本 1.2.0，x86_64，adhoc 签名；zip 已存工作区 `RTLBluetoothFirmware-v1.0.0.zip`）：复制到两棵树的 `OC/Kexts/`；全部 5 份配置备份为 `.bak-rtl8761bu-20261230-154402` 后，在 Kernel>Add 末尾（BlueToolFixup 之后）新增条目 `{BundlePath: RTLBluetoothFirmware.kext, ExecutablePath: Contents/MacOS/RTLBluetoothFirmware, PlistPath: Contents/Info.plist, Arch: x86_64, MinKernel: 21.0.0, Enabled: true}`，校验通过。既有先决条件均已满足：`SecureBootModel=Disabled`、NVRAM 中 `bluetoothExternalDongleFailed=00`（1 字节）与 `bluetoothInternalControllerInfo=`（14 字节全零）及其 Delete 条目齐全，未改动。
- 集成后验证（2026-12-30 15:45 重启）：`kmutil` 已加载 RTLBluetoothFirmware；日志出现 `RTLBluetoothFirmware selected configuration 1`（UB500 Adapter）；固件版本由 ROM 的 `v34657 c11` 变为补丁版 `v55586 c57286`，确认固件上传成功。手机「一加 Ace 2」可被发现并连接（RSSI -64）；用户按 offline-manual §10 的搜索方法（配对模式重置、关闭手机蓝牙避免抢连、近距离、反复重开蓝牙设置页重启扫描）成功搜到蓝牙音箱。音箱配对完成度与实际音频播放、睡眠唤醒后固件保持及自动重连尚待用户最终确认。
- 已知限制（上游说明）：新设备发现窗口短、较挑时序，已配对设备重连正常；睡眠若 USB 断电导致易失固件丢失，重新插拔或重启会由 kext 重新上传；不支持 Apple Continuity（接力/AirDrop 需 genuineness Apple 蓝牙+WiFi 硬件）。
- 回滚 RTL 集成：将各配置的 `.bak-rtl8761bu-20261230-154402` 覆盖回去即可（Kexts 目录内残留 .kext 文件不被引用即不加载）；回滚内置英特尔蓝牙则用 `.bak-disable-intelbt-20261230-153708`。
- 回滚：将各配置的 `.bak-disable-intelbt-20261230-153708` 覆盖回去即可恢复内置英特尔蓝牙。

## 11. Tahoe 分辨率清晰度修复（2026-12-30）

- 诊断：面板物理分辨率 2560×1440@60（EDID，Vendor 0x09E5/Product 0x2556）。Sequoia 的 WindowServer 保存模式为 2560×1440@1x（Mode 1，像素级直通，清晰）；Tahoe 卷的系统级与每用户 `com.apple.windowserver.plist` 保存模式为 1280×720@2x（Mode 39，逻辑分辨率减半）——此即 Tahoe 下界面巨大、文字发虚的原因。两系统 EFI 的 IGPU 注入（`AAPL,ig-platform-id=0900a53e`、UEFI Resolution=Max、Lilu 1.7.3/WhateverGreen 1.7.1）经逐项 diff 完全一致，显示相关差异仅 SMBIOS（iMac19,1/iMac20,1）与 Tahoe 的 `-no_compat_check`；Tahoe 仍自带 `AppleIntelCFLGraphicsFramebuffer`（物理输出确为 2560×1440）。
- EFI 改动：`config-macos26.plist`（EFIPART 主树与工作区副本）boot-args 由 `darkwake=0 keepsyms=1 nvfbhidpi=1 -no_compat_check` 改为 `darkwake=0 keepsyms=1 -no_compat_check`（移除 `nvfbhidpi=1`，不再发布 @2x 缩放模式，默认回落到 EDID 首选的 2560×1440@1x）。Sequoia 配置未动（其保存模式本就是 1x）。备份：两处均为 `config-macos26.plist.bak-tahoe-hidpi-20261230-195654`，`plutil -lint` 通过，diff 仅此一项。代价：Tahoe 下不再提供 @2x 大字符模式，如需可加回该 boot-arg。
- 系统侧改动：将 Sequoia 对该显示器的整条模式记录（校验后仅模式相关字段不同）移植进 Tahoe 卷的两份 WindowServer 配置。准备文件与原文件备份在工作区 `tahoe-resolution-fix/`（`*.orig-backup-20261230-195654`，二进制 plist，lint 通过）；每用户文件（`ByHost/com.apple.windowserver.AAE1AD13-*.plist`）已直接写入并核验为 2560×1440@1x；系统级文件需 root，待用户在 Sequoia 运行 `sudo /bin/zsh ".../fix-tahoe-resolution.sh"` 补齐（脚本自带备份与 lint）。
- 验证（待用户启动 Tahoe 后）：`system_profiler SPDisplaysDataType` 应显示 `Resolution: 2560 x 1440`、`UI Looks like: 2560 x 1440`，且 Tahoe 不再自动回到 1280×720。若 Tahoe 设置中 2560×1440@1x 不可选（驱动模式表变化），回滚见备份清单，改在 Tahoe 设置里手动选该分辨率。
- 回滚：EFI 恢复上述 `.bak-tahoe-hidpi-*`；Tahoe 卷恢复 `tahoe-resolution-fix/*.orig-backup-*` 两文件到原路径（系统级文件同样用 sudo 脚本方式装回）。

## 12. 本地机原生 2560×1440 与 2048×1152 双模式核验（2026-12-30）

- 本地显示器（UHD 630，Vendor 0x09E5/Product 0x2556）原生模式 2560×1440@60（输出时序 2720×1481、241.70MHz）。核验时发现当前会话已被手动切至 2048×1152@60（20:05 写入 WindowServer 偏好）。
- 安装 `displayplacer`（`/usr/local/bin/displayplacer`，brew）枚举模式表：2560×1440 与 2048×1152 均在列（mode 1 / mode 35，均为 scaling off 的 1x 模式；列表中无 @2x 超采样模式，`nvfbhidpi=1` 对 Intel 模式表无此效果）。
- 实测双向切换均成功（2560×1440@60 ↔ 2048×1152@60，`system_profiler` 与 displayplacer 当前模式一致）。关键机制：切到 2048×1152 时输出时序不变，仍是原生 2560×1440@60（241.70MHz、像素计数 4028320=2720×1481），即由核显管道缩放帧缓冲后以原生信号输出、显示器不做二次拉伸，故视觉清晰度与原生接近。
- 最终默认定回原生 2560×1440@60 并核验系统偏好已落盘（Mode 1、Resolution 1.0、2560×1440@60）。Tahoe 侧 §11 的移植默认（2560×1440@1x）与移除 `nvfbhidpi=1` 不影响这两个 1x 模式的可用性，2048×1152 在 Tahoe 设置中同样可切换；Tahoe 系统级偏好文件仍待用户运行 `fix-tahoe-resolution.sh`（见 §11）。
- 切回 2048×1152：`displayplacer "id:0CDD2579-DCCB-A2D7-668B-0BD3942B0F7C res:2048x1152 hz:60 color_depth:8 enabled:true scaling:off origin:(0,0) degree:0"`。

## 13. OpenCore 1.0.8 → 1.0.9 升级与优化（2027-01-01）

- 版本确认：EFIPART 与仓库副本的 `OpenCore.efi` md5 与官方 1.0.8 RELEASE 逐字一致（`d5533fad…`，626688 字节），即升级前为 1.0.8；目标 1.0.9 官方 RELEASE（2026-12-31 发布）`OpenCore.efi` 630784 字节（md5 `62f08bca…`），`BOOTx64.efi` 在 1.0.9 未变化。
- 1.0.9 新增差异（官方 Changelog + Sample.plist 逐项语义 diff + 发布包文件 diff）：① 配置必填新增 `PlatformInfo.Generic.DeviceColors`（空数据）与 `UEFI.AppleInput.SimpleTextInputEx`（Sample 默认 `Disabled`）；② NVRAM  picker 背景色变量由旧 GUID `4D1EDE05…/DefaultBackgroundColor` 迁移到新 GUID `4D1FDA02…/background-color`（含 Delete 列表）；③ Sample 驱动表新增 `apfs_aligned.efi` 条目并微调 `HideVerbose`（本机不使用，未引入）；④ 修复 `RebuildAppleMemoryMap`/`SyncRuntimePermissions` 的内存映射尺寸潜在错误（本机两项均为 `false`，不直接相关）、W^X 固件 booter patch 兼容、OpenHfsPlus >8 分片文件、AppleRtcRam 读取黑名单等；⑤ OpenCanopy 改进（按钮配色、密码输入点、C CapsLock 指示需另行更新 OcBinaryData——经核对 EFIPART 的 Resources 为完整主题包且与发布包内占位 Resources 无共同文件，未覆盖）；⑥ 新增 `SlingKicker.efi` 工具（本机 `Misc > Tools` 无启用项，未引入）。
- 实际升级文件（EFIPART 主树 `EFI/OC`、`EFI.15.perfect/OC` 两棵树同步，及 GitHub 仓库副本）：`OpenCore.efi` 及本机在用且已变更的 11 个驱动（AudioDxe、CrScreenshotDxe、FirmwareSettingsEntry、OpenCanopy、OpenHfsPlus、OpenLegacyBoot、OpenLinuxBoot、Ps2KeyboardDxe、ResetNvramEntry、ToggleSipEntry、XhciDxe）。
- 配置优化（EFIPART 主树 4 份配置 + `EFI.15.perfect` 配置 + 仓库 scrubbed 两份配置，共 7 份同等手术）：新增 `DeviceColors`（空）、新增 `SimpleTextInputEx = Disabled`、背景色变量按新 GUID 迁移（含 Delete）；程序化校验确认除上述预期项外无其他语义变化。驱动未做删减（网络栈/PS2/多文件系统驱动保留以兼容选择器中的其他系统条目）、Booter Quirks 未改动。
- 验证：1.0.9 `ocvalidate` 对全部 7 份配置均为 `No issues found`，`plutil -lint` 通过；仓库 SMBIOS 仍为全零占位符、未泄漏。启动验证待用户重启（选择器、Sequoia 启动、Tahoe 换配置启动各一次）。
- 备份与回滚：EFIPART 两棵树的原 `OpenCore.efi`、11 个旧驱动（`Drivers.bak-oc108-20270101-144245/`）及各配置备份后缀 `.bak-oc109-20270101-144245`；回滚即用备份覆盖 `OpenCore.efi`、驱动与配置。官方包可经 `gh release download <1.0.8|1.0.9> -R acidanthera/OpenCorePkg` 重取。
- GitHub：仓库 `cymatics1717/i9-9900T-EFI` 已提交并推送 commit `dda25c6`（14 个文件），与远程同步。

## 14. 工作区副本与文档同步（2027-01-01）

- 工作区 `EFI/` 副本（`/Users/zuse/Documents/OC-EFI-i9-9900T/EFI`）已同步到 1.0.9：`OpenCore.efi`/`BOOTx64.efi`、11 个升级驱动、四份配置（与 EFIPART 逐字一致，md5 核验）由 EFIPART 覆盖同步；补齐工作区缺失的 `RTLBluetoothFirmware.kext`。覆盖前备份：`OpenCore.efi.bak-oc108-20270101-144638`、`Drivers.bak-oc108-20270101-144638/`、各配置 `.bak-oc109-20270101-144638`。其余启用 kext 二进制经 md5 核对与 EFIPART 一致，未改动；既有历史备份文件保留未删。
- 文档：`offline-manual.md` 新增 §11（1.0.9 版本与配置要点、核查命令、回滚、启动验证）；仓库 `README.md` 标注 OpenCore 1.0.9 并随 §13 的提交后单独推送。

## 13. 休眠到磁盘 + standby 启用并验证（2027-01-01）

- 新增脚本 `power-save-hibernate.sh`（沿用平衡脚本风格）：`hibernatemode 3`（睡眠写 `/var/vm/sleepimage`，唤醒优先走内存）、`standby 1`、`standbydelaylow 3600`、`standbydelayhigh 86400`，其余平衡项不变（sleep 30 / displaysleep 10 / disksleep 10 / tcpkeepalive 0 / powernap 0 / womp 0）。此前 `hibernatemode=0` 且 `standbydelaylow=86400`，实际为纯内存睡眠、standby 等于不启用。
- 前置条件处理：启用前 Data 卷仅剩约 51Gi（内存 64GB），用户腾空后测试时约 104Gi。
- 验证（手动两轮，均键盘唤醒、无失败）：① 10:17 `pmset sleepnow` 入睡/唤醒正常，`HibernateStats hibmode=3 standbydelaylow=3600`，生成 `/var/vm/sleepimage`（2.0G，压缩镜像）；② 临时 `standbydelaylow=60` 后 10:18 入睡 313 秒（远超 60 秒转休眠延时），10:23 键盘唤醒状态恢复正常，随后延时改回 3600（`pmset -g` 复核）。注：pmset 日志不为 standby 转换单独记行，唤醒仍记 `Wake from Normal Sleep [CDNVA] due to XDCI/HID Activity` 后跟 HibernateStats 行，以 sleepimage 存在与两轮干净唤醒为判据。
- 回滚：`sudo pmset -c hibernatemode 0 standbydelaylow 86400 standbydelayhigh 86400`（回平衡纯内存睡眠）；或重跑 `power-save-balanced.sh` 并补上延时回滚。

## 15. 板载 Intel AX210（8087:0032）蓝牙支持：自研 `AX210BTFix.kext v1.1.0`（2027-01-01，已实机验证通过）

- **根因定位**：回溯 2026-12-23 根因报告（`~/coding/IntelBluetoothFirmware/ax210-bluetooth-root-cause-report.md`）并反汇编本机 Sequoia 15.8.5（`24H350`）与 Tahoe 26.7.5（`25G450`）`/usr/sbin/bluetoothd` 确认：
  1. `IntelBluetoothFirmware 2.5.1` 已可正常上传固件，但 `bluetoothd` 在启动 LE 扫描时通过 `OI_HCICMD_Send`（`0xab` = `0x200B` Legacy Scan / `0xd7` = `0x2041` Extended Scan）传入 `Own_Address_Type = 1`（Random），此时控制器尚未设置随机地址，AX210 严格按规范返回 `HCI 0x12`（`OI_STATUS 718`），触发 `0x1006b5253`（`"Scan stopped improperly with result 718 -- restart"`）调用 `Bluetooth error - restarting`，导致无限崩溃循环。
  2. 原生 `IntelBTPatcher.kext` 通过挂钩内核 `IOUSBHostDevice::deviceRequest` 改写扫描地址类型，但在 Sequoia 上导致 XHCI 死锁冻结（历史 5 次复现）。
- **零 USB 钩子修复方案**：自研极简 Lilu 插件 `AX210BTFix.kext v1.0.0`（源码与构建脚本：`~/Documents/OC-EFI-i9-9900T/AX210BTFix/`，SHA-256 `2aad15b15471b25966b5cf877c888e73c296aa62643cc3cca571bf80421ed481`），仅通过单个 `_cs_validate_page` 钩子匹配 `/usr/sbin/bluetoothd`，**零 `IOUSBHostFamily` 钩子**，兼容 SIP 开启，同时覆盖 Sequoia `24H350` 与 Tahoe `25G450` 各 4 处唯一特征码（均经干跑反汇编校验）：
  - Sequoia `24H350`：`0x1001f280d`（`pageOff 0x80d`，LE Scan Group 1 `Own_Address_Type -> 0`）、`0x1001f2ee0`（`0xee0`，Group 2 ExtScan `-> 0`）、`0x1001f2fc6`（`0xfc6`，Group 2 LegScan `-> 0`）、`0x1001c822a`（`0x22a`，`g_useAdvSetRandomAddr = 1`）。
  - Tahoe `25G450`：`0x10022438c`（`0x38c`）、`0x100224a70`（`0xa70`）、`0x100224b0d`（`0xb0d`）、`0x1001f8180`（`0x180`）。
  - 紧急开关 boot-args：`-ax210btoff`（禁用整个插件）、`-ax210btadvoff`（仅禁用扩展广播地址补丁）。
- **部署与配置变更**（两棵 EFIPART 树 `EFI/OC/` 4 份配置 + `EFI.15.perfect/OC/config.plist` + 工作区副本全部同步，每份改动前已备份 `.bak-ax210bt-20270101`，`plutil -lint` 与语义 diff 全通过）：
  - `IntelBluetoothFirmware.kext`：`Enabled = true`
  - `AX210BTFix.kext`：新增于 `BlueToolFixup.kext` 之前（`Enabled = true`，`Arch = x86_64`，`MinKernel = 24.0.0`，`MaxKernel = 25.99.99`）
  - `BlueToolFixup.kext`：保持 `Enabled = true`
  - `IntelBTPatcher.kext`、`IntelBluetoothInjector.kext`、`RTLBluetoothFirmware.kext`：`Enabled = false`
- **回滚**：将各配置对应的 `.bak-ax210bt-20270101` 覆盖回原文件后重启即可（或引导参数加 `-ax210btoff` 临时禁用补丁）。

### §15 实机验证记录（2027-01-01 20:47 → 20:56）

1. **`v1.0.0` 首启验证（20:47）**：`local.AX210BTFix (1.0.0)` + `BlueToolFixup (2.7.2)` + `IntelBluetoothFirmware (2.5.1)` 全部加载，控制器 `28:A0:6B:90:67:52`、`State: On`、`v13719 c13719`、`Transport: USB`，`bluetoothd` `runs=1` 零崩溃；但 `ps` 发现 `bluetoothd` CPU 占 `13.8%`，日志显示 `multipleAdvStartCb` 每 5ms 报扩展广播 `STATUS 718`。反汇编定位 Sequoia `24H350` 真正的 `g_useAdvSetRandomAddr` 写入口为 `0x1001c826b`（`pageOff 0x26b`，写 `0x100a44df0`），而非 `0x1001c822a`（写 `tech`）。
2. **`v1.1.0` 复测通过（20:56）**：修正 `0x1001c826b`（SHA-256 `dfc51684c1f90cdd00bc1b0cc47fb648f757ed983eb50d0043097f9ad3193bf1`）同步部署至双 EFIPART 树与工作区并重启验证：
   - `kmutil showloaded`：`local.AX210BTFix (1.1.0)`、`as.acidanthera.BlueToolFixup (2.7.2)`、`com.zxystd.IntelBluetoothFirmware (2.5.1)` 全部加载。
   - `ioreg` 遥测：`ax210bt-loaded=1`、`ax210bt-started=1`、`ax210bt-kernel=24`、`ax210bt-pagehook=1`、`ax210bt-scan1=1`、`ax210bt-scan2-ext=1`、`ax210bt-scan2-leg=1`、`ax210bt-adv-setaddr=1`（全部 4 处补丁精准命中 1 次）。
   - `SPBluetoothDataType`：`Address: 28:A0:6B:90:67:52`、`State: On`、`Firmware Version: v13719 c13719`、`Transport: USB`。
   - `bluetoothd`：`pid=88`、`runs=1`、`last exit code = (never exited)`、CPU 降至 `0.6%`（开机 3 分钟累计 CPU 仅 `1.70s`），日志 **0 条** `STATUS 718` / `failed to start` / `Bluetooth error - restarting`；实时 BLE 扫描已稳定发现附近设备（`zuse’s iPhone`，RSSI `-50`，Ch 37）。
