#!/bin/sh
# For agents using Git Bash: configure, build and test one phase, showing only what matters.
# Usage: tools/build.sh <phase> <real modules, separated by ;> [ctest arguments, e.g. -L ink]
cd "$(dirname "$0")/.." || exit 1
phase=$1; real=$2; shift 2
dir=build/$phase; mkdir -p "$dir"
cmd //c "tools\\dev.cmd cmake --preset phase -DWB_REAL=$real -B $dir $WB_CMAKE" > "$dir/configure.log" 2>&1 || { tail -40 "$dir/configure.log"; exit 1; }
cmd //c "tools\\dev.cmd cmake --build $dir -- -k 0" > "$dir/build.log" 2>&1
r=$?
grep -E "error|warning C|FAILED:|unresolved" "$dir/build.log" | sort -u | head -${WB_LINES:-50}
[ $r = 0 ] || exit 1
echo "build ok"
[ "$1" = none ] || cmd //c "tools\\dev.cmd ctest --test-dir $dir --output-on-failure -j 4 $*" 2>&1 | tail -${WB_LINES:-50}
