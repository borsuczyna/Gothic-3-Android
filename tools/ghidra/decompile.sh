#!/bin/sh
# Decompiles the DLLs of the game with Ghidra (headless) into C, one file per DLL.
#   decompile.sh <ghidra folder> <folder with the DLLs> <output folder> [DLL ...]
# The output (and the DLLs) stay outside the repository.
G="$1"; D="$2"; O="$3"; shift 3
[ $# -gt 0 ] || set -- Script_Game.dll Script.dll Game.dll Engine.dll
P=$(mktemp -d)
mkdir -p "$O"
for d in "$@"; do
  "$G/support/analyzeHeadless" "$P" g3 -import "$D/$d" -overwrite \
    -scriptPath "$(dirname "$0")" -postScript DecompileAll.java "$O" > "$O/$d.log" 2>&1
  echo "$d: $(grep -c '^// ==== ' "$O/$d.c" 2>/dev/null) functions"
done
rm -rf "$P"
