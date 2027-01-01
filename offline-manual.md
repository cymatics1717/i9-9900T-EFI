# 离线操作手册 — 休眠与电源（自查 / 复测 / 回滚）

适用：本机黑苹果 iMac19,1 / i9-9900T / macOS 15.8.5，OpenCore 位于 EFIPART 分区（`/Volumes/EFIPART/`）。  
原则：**先回滚保命，再定位问题**。任何 EFI 改动前先备份配置；睡眠测试必须有人在机旁，禁止无人值守首测。

## 1. 当前生效配置（2026-12-29 处理后）

电源（AC，平衡方案）：

| 项 | 值 | 含义 |
|---|---|---|
| `displaysleep` | 10 | 10 分钟关屏 |
| `sleep` | 30 | 30 分钟系统睡眠 |
| `disksleep` | 10 | 10 分钟硬盘睡眠（NVMe 上基本无感） |
| `tcpkeepalive` | 0 | 睡眠期间不保活网络（Find My/网络唤醒失效） |
| `powernap` / `womp` | 0 / 0 | 不做暗唤醒维护、不响应网络唤醒 |
| `hibernatemode` | 0 | RAM 睡眠（台式机标准，不写 hibernatefile） |
| `lowpowermode` | 0 | 桌面 AC 不强制低功耗模式 |

EFI 要点：

- 启动参数：`darkwake=0 keepsyms=1 nvfbhidpi=1`（已实测睡眠唤醒正常，不要无故改动）。
- `USBWakeFixup.kext` 已在全部配置中启用；新增 `SSDT-USBWakeFixup.aml`（给 \_SB.USBX 补 `_HID=PNP0D10`、`_UID="WAKE"`）。该 kext 实际无服务实例、属惰性加载，见 worklog §7.1。
- 改 EFI 时必须同步两棵树：`/Volumes/EFIPART/EFI/OC/config*.plist` 与 `/Volumes/EFIPART/EFI.15.perfect/OC/config.plist`，否则可能改了不生效。

## 2. 快速核查命令

```bash
pmset -g custom                                     # 查看当前电源计时
pmset -g assertions                                 # 看谁在阻止睡眠（见 §5 分流）
kmutil showloaded 2>/dev/null | grep -i wakefixup   # kext 是否加载
ioreg -p IOACPIPlane -r -n USBX -l -w0 2>/dev/null | grep -E "_UID|PNP0D10"  # SSDT 是否生效
system_profiler SPUSBDataType 2>/dev/null | grep -i receiver                 # 接收器是否插着
timeout 60 pmset -g log 2>/dev/null | grep -v Assertions | grep -E "Sleep|Wake|DarkWake|Failure" | tail -n 40   # 睡眠/唤醒/失败日志
```

## 3. 标准睡眠复测流程（每次大改后做一遍）

1. 有线键盘插在后置 USB 口。接收器可插可拔（已验证插着也能正常睡眠）；但测试时不要触碰鼠标。
2. 终端运行：`pmset sleepnow`
3. **等满 30 秒**不要碰任何键盘鼠标（系统有约 13 秒 darkwakelinger 停留期，期内按键只会唤醒显示器、测不到真睡眠）。
4. 按有线键盘任意键。记录三件事：是否真睡下（风扇/灯光停转）、键盘能否唤醒、醒来屏幕是否正常。
5. 唤醒后用 §2 最后一条命令看日志：应有 `Entering Sleep state` 与对应的 `Wake ... due to HID Activity`，且无 `Failure`。

终端 Tab 切换（键盘操作用）：下一页 `⌘⇧]`，上一页 `⌘⇧[`，直达 `⌘1~9`。

## 4. 自动睡眠验证

运行 §3 通过后，让机器闲置 35 分钟，应自动关屏并进入睡眠，按键盘可唤醒。若不睡：先看 §2 的 assertions，常见为音频播放（coreaudiod，正常）、同步类后台短任务（正常，稍等）、活动终端会话（`ttyskeepawake=1` 的预期行为）。

## 5. 故障分流表

| 现象 | 最可能原因 | 处理 |
|---|---|---|
| 睡眠瞬间秒醒（日志 `0 secs` + `HID Activity`） | 有线/无线 HID 设备在睡眠入口产生事件；键鼠被碰 | 确认无人触碰后重试；仍秒醒则逐个拔接收器隔离，换到机箱后置 USB2 口重试 |
| 真睡下但键盘唤不醒，电源键可唤醒 | BIOS USB 唤醒/ErP 设置，或 XHCI 无 `_PRW` | 进 BIOS：ErP 关闭（或 S4+S5 不启用）、USB 键盘唤醒开启、Fast Boot 关闭、S3/软关机状态下 USB 供电开启；改后 §3 复测 |
| 能唤醒但屏幕黑屏/花屏 | 核显唤醒未上线 | 备份配置后在 boot-args 末尾加 `igfxonln=1`，重启，§3 复测；无效再试移除 `darkwake=0`（两个变量不要同时改） |
| 显示能亮但桌面卡死/无响应 | 唤醒通知延迟（日志 `Delays to Wake`） | 等 30 秒再操作；持续出现则减少开机自启项后复测，并把日志发我分析 |
| 根本睡不下去 | 有进程持有 PreventUserIdleSystemSleep | `pmset -g assertions` 看 named 条目；音频类为正常，下载/同步类任务结束后即恢复 |
| 睡眠后自动重启 | 掉电/唤醒失败回滚 | 查 `/Library/Logs/DiagnosticReports/*.panic` 与 pmset 日志的 `Failure`；先按 §6 回滚电源计时，不要反复试 |

## 6. 回滚电源设置（随时可用，恢复到永不睡眠）

```bash
sudo /bin/zsh "/Users/zuse/Documents/OC-EFI-i9-9900T/power-rollback.sh"
```

等价一行命令：

```bash
sudo pmset -c sleep 0 displaysleep 0 disksleep 0 tcpkeepalive 1 powernap 0 womp 0
```

重新启用平衡方案：

```bash
sudo /bin/zsh "/Users/zuse/Documents/OC-EFI-i9-9900T/power-save-balanced.sh"
```

## 7. 回滚 EFI 修改

每份配置修改前都有同目录备份（清单见 worklog §8）。恢复示例（以主树默认配置为例，其余文件同理替换文件名）：

```bash
cd /Volumes/EFIPART/EFI/OC
cp config.plist.bak-usbwakefix-ssdt config.plist        # 恢复到加 SSDT 前
# 如需连 USBWakeFixup 启用也一并撤销，再恢复到更早备份：
cp config.plist.bak-sleepfix-20261229-220756 config.plist
```

对 `config-sequoia.plist`、`config-macos15.plist`、`config-macos26.plist` 用各自的 `.bak-usbwakefix-ssdt` / `.bak-20261229-sleepfix2`；对第二棵树用 `/Volumes/EFIPART/EFI.15.perfect/OC/config.plist.bak-usbwakefix-ssdt`。`SSDT-USBWakeFixup.aml` 文件留在 ACPI 目录内无害（配置不引用即不加载），也可手动删除。

## 8. BIOS 检查清单（仅当 USB 唤醒失效时进 BIOS 核对，当前机器无需改动）

- ErP：关闭（或仅 S5；开了 S4+S5 会切断 S3 USB 供电导致键盘唤不醒）。
- Wake by USB / Power On By USB Keyboard：开启。
- Fast Boot：关闭。
- CSM：关闭（与 OpenCore 常规要求一致）。
- Above 4G Decoding：开启（既有设置保持）。

## 9. 维护提醒

- EFIPART 上有两棵 EFI 树和多份配置副本（含 `config copy*.plist`、`EFI.old.good`、`EFI.15.perfect` 内多份副本）。今后改配置：先确认实际启动树，再同步所有可能被选用的副本，改前逐个备份、改后 `plutil -lint` 并做差异核对。
- 不要同时改多个变量（boot-args、SSDT、kext 逐个验证），每次改动后按 §3 复测。
- 大版本升级 macOS 前，先按 §6 回滚电源计时并保留当前 EFI 备份目录；升级后先验证 §2 核查项再谈睡眠。

## 10. TP-Link UB500 蓝牙接收器（2026-12-30 起集成）

当前状态：UB500 为系统唯一蓝牙控制器。为避免冷启动双控制器冲突，全部配置中 `IntelBluetoothFirmware.kext` 已禁用（备份后缀 `.bak-disable-intelbt-20261230-153708`），内置英特尔蓝牙不再工作，WiFi 不受影响。不要在无测试的情况下把 IntelBluetoothFirmware 重新启用，否则可能重现 `bluetoothd` 反复启停、蓝牙 Off 的问题。

核查命令：

```bash
system_profiler SPBluetoothDataType 2>/dev/null | grep -E "Address|State|Chipset|Firmware"
kmutil showloaded 2>/dev/null | grep -i -E "intelbluetooth|bluetoolfixup"
```

正常输出：地址 `90:1F:94:3F:EF:BE`、State `On`、Chipset `THIRD_PARTY_DONGLE`、Firmware `v55586 c57286`（补丁版；若为 ROM 版 `v34657 c11` 说明固件未上传，见下方固件驱动一节）；kext 有 BlueToolFixup 与 RTLBluetoothFirmware、无 IntelBluetoothFirmware。若蓝牙为 Off，先在控制中心/系统设置里拨开开关再核查；若地址变回英特尔蓝牙或 NULL，说明 IntelBluetoothFirmware 被重新加载，检查配置是否被覆盖（见 worklog §10 的备份清单恢复）。`Transport: UART/USB` 的显示不作判据。

配对与睡眠复测：

1. 蓝牙设备置于配对模式，在「系统设置 → 蓝牙」配对（音频设备同时验播放、HID 设备验输入）。
2. `pmset sleepnow`，等满 30 秒，用有线键盘唤醒，再运行上面的核查命令：地址/State 不变即算通过；已配对设备应能自动重连（HID 设备可能需按其连接键）。

回滚（改回内置英特尔蓝牙）：将各配置的 `.bak-disable-intelbt-20261230-153708` 覆盖回原文件名后重启。

固件驱动（RTL8761BU 必需）：

- UB500 出厂无固件，靠 `RTLBluetoothFirmware.kext`（bennetzakaria/RTLBluetoothFirmware，已装入两棵树 Kexts 并在全部配置中启用，备份后缀 `.bak-rtl8761bu-20261230-154402`）每次开机上传补丁固件。固件版本正常时为补丁版 `v55586 c57286`；若显示 ROM 版 `v34657 c11` 则固件未上传，下面的搜索必然失败——先查 `kmutil showloaded 2>/dev/null | grep -i RTLBluetooth` 是否加载，及日志 `log show --last boot --predicate 'eventMessage CONTAINS "RTLBluetoothFirmware"'`，再重启或重插 UB500。
- 搜不到新设备（尤其蓝牙音箱）时按此循环：①音箱重新进入配对模式（多数音箱配对模式只维持 1~2 分钟）；②关掉手机蓝牙避免被抢连；③音箱放离接收器 1 米内；④打开「系统设置 → 蓝牙」保持页面打开，约 10 秒无结果就关掉重开该页（或开关蓝牙）重启扫描，重复 3~5 轮。命令行增强法：`brew install blueutil` 后循环 `for i in {1..10}; do blueutil --inquire 8; done`，看到音箱出现立即去设置页配对。
- 睡眠后蓝牙若消失或固件变回 ROM 版：重新插拔 UB500（kext 会重新上传）或重启；已配对设备在控制器恢复后自动重连。
- 回滚 RTL 驱动集成：将各配置的 `.bak-rtl8761bu-20261230-154402` 覆盖回原文件名后重启（Kexts 内残留文件不被引用即不加载）。

## 11. OpenCore 1.0.9 与副本同步（2027-01-01 起）

当前状态：EFIPART 主树、备用树 `EFI.15.perfect`、工作区 `EFI/` 副本与 GitHub 仓库（https://github.com/cymatics1717/i9-9900T-EFI）均为 OpenCore **1.0.9**（`OpenCore.efi` md5 `62f08bca…`；`BOOTx64.efi` 在 1.0.9 无变化）。工作区副本的四份配置与 EFIPART 逐字一致（真实序列号版），缺失的 `RTLBluetoothFirmware.kext` 已补齐；仓库副本为序列号剔除版（见仓库 README），改配置时两边都要同步、仓库版不要填真实序列号。

1.0.9 配置要点（已应用于全部在用配置）：

- 必填新增键：`PlatformInfo > Generic > DeviceColors`（空数据）、`UEFI > AppleInput > SimpleTextInputEx = Disabled`；缺失时 1.0.9 `ocvalidate` 报 2 个错误。
- 背景色变量已迁移：删除旧 `4D1EDE05…/DefaultBackgroundColor`（Add 与 Delete），改在 `4D1FDA02…` 下写 `background-color`（值四字节全零）并加入其 Delete 列表。
- 二进制：`OpenCore.efi` 与 11 个在用驱动已更新至 1.0.9（AudioDxe、CrScreenshotDxe、FirmwareSettingsEntry、OpenCanopy、OpenHfsPlus、OpenLegacyBoot、OpenLinuxBoot、Ps2KeyboardDxe、ResetNvramEntry、ToggleSipEntry、XhciDxe）。`Resources` 保持 EFIPART 完整主题，未用发布包占位资源覆盖。

核查命令：

```bash
md5 -q /Volumes/EFIPART/EFI/OC/OpenCore.efi   # 期望 62f08bcad316b267877fb81e4dc59011
plutil -lint /Volumes/EFIPART/EFI/OC/config.plist /Volumes/EFIPART/EFI/OC/config-macos26.plist
# ocvalidate 随发布包获取(本机不常驻保存):
# gh release download 1.0.9 -R acidanthera/OpenCorePkg -p "OpenCore-1.0.9-RELEASE.zip"
# 解压后 Utilities/ocvalidate/ocvalidate <配置文件> 期望 No issues found
```

回滚：EFIPART 两棵树与工作区副本均留有备份——`OpenCore.efi.bak-oc108-20270101-144245`、旧驱动目录 `Drivers.bak-oc108-20270101-144245/`、配置备份后缀 `.bak-oc109-20270101-144245`（EFIPART）与工作区同名后缀（时间戳 `20270101-144638`）。把备份覆盖回原文件名并重启即恢复 1.0.8。二进制本体也可从官方发布重取（版本号见上）。

升级后首次启动需验证：选择器出现、Sequoia 正常进桌面、换 Tahoe 配置能进 Tahoe 桌面；任一失败先回滚不要反复试。


## 12. 板载 Intel AX210 蓝牙支持（2027-01-01 起替代 UB500）

当前状态：已切换为板载 Intel AX210（`8087:0032`，HS13 内置口）作为唯一蓝牙控制器，驱动组合为 `IntelBluetoothFirmware 2.5.1` + 自研零 USB 钩子 `AX210BTFix 1.1.0` + `BlueToolFixup 2.7.2`；`IntelBTPatcher`（Sequoia XHCI 冻结）与 `RTLBluetoothFirmware`（UB500）保持停用。支持 Sequoia 15.8.5（`24H350`）与 Tahoe 26.7.5（`25G450`）。

核查命令：

```bash
system_profiler SPBluetoothDataType 2>/dev/null | grep -E "Address|State|Chipset|Firmware|Transport"
kmutil showloaded 2>/dev/null | grep -iE "ax210|intelbluetooth|bluetoolfixup"
ioreg -r -c AppleACPIPlatformExpert -d 1 -l | grep -i "ax210bt"
ps aux | grep "[/]usr/sbin/bluetoothd"
```

正常输出：地址 `28:A0:6B:90:67:52`、`State: On`、固件 `v13719 c13719`、`Transport: USB`；4 处 `ax210bt-*` 补丁计数均为 `1`；`bluetoothd` 稳定运行且空闲 CPU < 1%。紧急关闭补丁可在 boot-args 加 `-ax210btoff`；回滚至 UB500 方案可将各配置 `.bak-ax210bt-20270101` 覆盖回原文件后重启。
