#!/bin/bash
if [ "$(id -u)" -ne 0 ]; then
    echo "请用 sudo 运行：需要写 /sys 的 reset 和 /dev/race_dev" >&2
    exit 1
fi
DEV=/dev/race_dev
STATS=/sys/class/race_dev/race_dev/stats
RESET=/sys/class/race_dev/race_dev/reset
P=${1:-10}
N=${2:-100}
TOTAL=$((P * N))

echo 1 > "$RESET" || exit 1
echo "并发 $P 进程 × $N 次 = $TOTAL 次写入"

start=$(date +%s%N)
for i in $(seq "$P"); do
    ( for j in $(seq "$N"); do echo x > "$DEV"; done ) &
done
wait
end=$(date +%s%N)

echo "--- stats ---"
cat "$STATS"
echo "--- 判读：atomic/mutex/spin 应恰好等于 $TOTAL；plain 通常小于 $TOTAL ---"
echo "耗时 $(( (end - start) / 1000000 )) ms"
