#!/bin/sh
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
c++ -std=c++17 -O2 -Wall -Wextra "$DIR/test_logic.cpp" -o "$DIR/test_logic"
"$DIR/test_logic"
rm -f "$DIR/test_logic"
