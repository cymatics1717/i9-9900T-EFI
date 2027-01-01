#!/bin/zsh
# 休眠到磁盘 + standby 方案 - i9-9900T / iMac19,1 黑苹果, macOS 15.8.5
# 用法(在终端中,需要输入一次 sudo 密码):
#   sudo /bin/zsh "/Users/zuse/Documents/OC-EFI-i9-9900T/power-save-hibernate.sh"
#
# 修改后: 在平衡计时(sleep 30 / displaysleep 10 / disksleep 10)之上启用:
#   hibernatemode 3    睡眠时把内存写一份到 /var/vm/sleepimage(断电不丢状态),唤醒仍优先走内存快速恢复
#   standby 1          睡眠超过 standbydelaylow 后关断内存电源,整机睡眠功耗近零,唤醒需从磁盘读回(慢数秒)
#   standbydelaylow 3600   睡眠 1 小时后转入 standby(原 86400=24 小时,实际等于不启用)
#   standbydelayhigh 86400 保持默认(电池阈值场景,本机 AC 无电池影响极小)
#   tcpkeepalive/powernap/womp/proximitywake/networkoversleep 保持 0
#   Low Power Mode 显式 0(桌面 AC 机型)
# 未改动:     ttyskeepawake=1(有活动终端/SSH 会话时可能推迟自动睡眠)
#
# 前置条件: /var/vm/sleepimage 需要足够空间(上限约等于内存 64GB,实际压缩写入)。
#   2027-01-01 盘点时 Data 卷仅剩约 51Gi,必须先腾出 >=70Gi 空闲再做 standby 转休眠测试,
#   否则镜像写不完整时关断内存会丢失运行状态。

set -u

echo "=== 修改前 ==="
pmset -g custom
echo "--- sleepimage ---"
ls -lh /var/vm/sleepimage 2>/dev/null || echo "(不存在,首次休眠后生成)"
echo "--- 空间 ---"
df -h /System/Volumes/Data | tail -1

# AC 电源休眠设置,一次写入多项
pmset -c displaysleep 10 sleep 30 disksleep 10 \
  powernap 0 womp 0 proximitywake 0 networkoversleep 0 \
  tcpkeepalive 0 hibernatemode 3 standby 1 \
  standbydelaylow 3600 standbydelayhigh 86400

# Low Power Mode: 桌面机型显式关闭(不支持时忽略,不影响上面的计时设置)
pmset -c lowpowermode 0 2>/dev/null || echo "提示: lowpowermode 设置未生效(桌面 AC 默认关闭,可忽略)"

echo "=== 修改后 ==="
pmset -g custom

cat <<'EOF'

=== 后续验证(请在电脑前手动做,脚本不会自动触发睡眠)===
1. 先确保 Data 卷空闲 >=70Gi(df -h /System/Volumes/Data),不够先腾空间。
2. 手动睡一次,验证镜像写入与唤醒:
     pmset sleepnow
   (确认真的黑屏入睡后,按键盘唤醒;唤醒后应用/窗口状态应与睡前一致)
3. 唤醒后检查镜像与日志:
     ls -lh /var/vm/sleepimage
     pmset -g log | grep -E "Entering|Wake from|Hibernate|Failure" | tail -n 30
4. 如第 2 步正常,再验证 standby 转休眠(可选,耗时约 2 分钟):
     sudo pmset -c standbydelaylow 60
     pmset sleepnow        # 睡下后等约 90 秒再按键盘唤醒
   唤醒后确认状态恢复,随即将延时改回正式值:
     sudo pmset -c standbydelaylow 3600
5. 长时验证: 放置过夜(>1 小时睡眠)后唤醒,应能从磁盘恢复。

=== 回滚到平衡省电方案(hibernatemode 0,纯内存睡眠)===
sudo pmset -c hibernatemode 0 standbydelaylow 86400 standbydelayhigh 86400
回滚到永不睡眠:
sudo pmset -c sleep 0 displaysleep 0 disksleep 0 tcpkeepalive 1 powernap 0 womp 0
EOF
