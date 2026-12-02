#!/bin/sh
# Builds and runs the PC test: 7620 checks + renders the screens to out_*.ppm images.
# Needs a C++17 compiler (g++ or clang). On Windows, use WSL or MSYS2.
cd "$(dirname "$0")"
g++ -std=c++17 -O2 -I../PixelDeck host_test.cpp ../PixelDeck/textutil.cpp ../PixelDeck/romanize.cpp ../PixelDeck/geo_util.cpp ../PixelDeck/surface.cpp ../PixelDeck/ui.cpp -o host_test && ./host_test
