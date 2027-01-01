#!/bin/zsh
# 回滚电源设置到原来的永不睡眠状态
# 用法(在终端中,需要输入 sudo 密码):
#   sudo /bin/zsh "/Users/zuse/Documents/OC-EFI-i9-9900T/power-rollback.sh"

echo "=== 修改前 ==="
pmset -g custom

pmset -c sleep 0 displaysleep 0 disksleep 0 tcpkeepalive 1 powernap 0 womp 0

echo "=== 修改后(应为 sleep/displaysleep/disksleep 全 0,tcpkeepalive 1)==="
pmset -g custom
