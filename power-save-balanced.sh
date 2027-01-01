#!/bin/zsh
# 平衡省电方案 - i9-9900T / iMac19,1 黑苹果, macOS 15.8.5
# 用法(在终端中,需要输入一次 sudo 密码):
#   sudo /bin/zsh "/Users/zuse/Documents/OC-EFI-i9-9900T/power-save-balanced.sh"
#
# 修改前状态: sleep/displaysleep/disksleep 全为 0(永不睡眠),tcpkeepalive=1
# 修改后:     关屏 10 分钟,系统睡眠 30 分钟,硬盘睡眠 10 分钟
#             tcpkeepalive=0(睡眠期间不再保活网络,省电但 Find My 等网络唤醒功能失效)
#             powernap/womp/proximitywake/networkoversleep 保持 0,hibernatemode 保持 0
#             Low Power Mode 明确设为 0(桌面 AC 机型不强制开启,开启会限制 CPU 性能)
# 未改动:     ttyskeepawake=1(有活动终端/SSH 会话时可能推迟自动睡眠,如需彻底按计时睡眠可再设为 0)

set -u

echo "=== 修改前 ==="
pmset -g custom

# AC 电源(本机无电池,台式机)平衡设置,一次写入多项
pmset -c displaysleep 10 sleep 30 disksleep 10 \
  powernap 0 womp 0 proximitywake 0 networkoversleep 0 \
  tcpkeepalive 0 hibernatemode 0 standby 1

# Low Power Mode: 桌面机型显式关闭(不支持时忽略,不影响上面的计时设置)
pmset -c lowpowermode 0 2>/dev/null || echo "提示: lowpowermode 设置未生效(桌面 AC 默认关闭,可忽略)"

echo "=== 修改后 ==="
pmset -g custom

cat <<'EOF'

=== 后续验证(请在电脑前手动做,脚本不会自动触发睡眠)===
1. 手动睡一次测试 USB 接收器(Logitech/BJX 2.4G)是否秒醒、键盘能否唤醒:
     pmset sleepnow
   (睡下后按键盘/鼠标唤醒;如无法唤醒,轻按机箱电源键)
2. 唤醒后检查日志:
     pmset -g log | grep -E "Entering|Wake from|DarkWake|Failure" | tail -n 30
3. 放着不动 30 分钟后,看是否自动睡眠:
     pmset -g assertions
   若仍不睡,多为 coreaudiod(播放音频/视频时正常阻止)或 ttyskeepawake 引起。

=== 回滚到原来的永不睡眠 ===
sudo pmset -c sleep 0 displaysleep 0 disksleep 0 tcpkeepalive 1 powernap 0 womp 0
EOF
