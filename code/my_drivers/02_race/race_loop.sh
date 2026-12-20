#!/bin/bash
set -e
ROUNDS=${1:-5}
DIR=$(cd "$(dirname "$0")" && pwd)
for ((k = 1; k <= ROUNDS; k++)); do
    echo "== 第 $k 轮 =="
    sudo "$DIR/race_test.sh" 10 100 | grep -E 'plain|atomic|mutex|spin'
done
