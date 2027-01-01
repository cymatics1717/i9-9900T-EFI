#!/bin/zsh
# 将 Tahoe 系统级 WindowServer 显示模式改为 Sequoia 的 2560x1440@1x 原生模式
# 用法(在 Sequoia 中运行,需要输入 sudo 密码):
#   sudo /bin/zsh "/Users/zuse/Documents/OC-EFI-i9-9900T/fix-tahoe-resolution.sh"
# 前置:每用户模式文件已直接写入 Tahoe 卷;此脚本只补系统级文件(root 所有)。
# 回滚:将 tahoe-resolution-fix/com.apple.windowserver.plist.orig-backup-* 装回原路径即可。

set -e
WS="/Users/zuse/Documents/OC-EFI-i9-9900T/tahoe-resolution-fix"
TARGET="/Volumes/Tahoe - Data/Library/Preferences/com.apple.windowserver.plist"
SRC="$WS/com.apple.windowserver.plist.new"

if [[ ! -f "$TARGET" ]]; then
  echo "未找到 Tahoe 数据卷:$TARGET" >&2
  exit 1
fi
if [[ ! -f "$SRC" ]]; then
  echo "未找到已准备的模式文件:$SRC" >&2
  exit 1
fi

TS=$(date +%Y%m%d-%H%M%S)
cp -p "$TARGET" "$WS/com.apple.windowserver.plist.pre-sudo-$TS.bak"
echo "已备份原文件到 $WS/com.apple.windowserver.plist.pre-sudo-$TS.bak"

install -o root -g admin -m 0644 "$SRC" "$TARGET"
plutil -lint "$TARGET"
echo "=== 完成:下次启动 Tahoe 应为 2560x1440@1x(与 Sequoia 一致)==="
echo "验证方法:启动 Tahoe 后运行 system_profiler SPDisplaysDataType,应显示 Resolution: 2560 x 1440 且 UI Looks like: 2560 x 1440(不再是 1280 x 720)。"
