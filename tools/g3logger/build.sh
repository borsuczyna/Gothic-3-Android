#!/bin/sh
# Builds the logger (the stand-in Script_Game.dll) with mingw for 32-bit Windows:
#   apt-get install g++-mingw-w64-i686
set -e
cd "$(dirname "$0")"
i686-w64-mingw32-g++ -std=c++17 -O2 -shared -static -static-libgcc -static-libstdc++ \
  -Wall -Wno-unused-function -o Script_Game.dll g3logger.cpp g3logger.def
echo "built: $(pwd)/Script_Game.dll"
