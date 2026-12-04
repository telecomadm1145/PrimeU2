#!/bin/sh
# Fetch the native dependencies built from source for Android.
set -e
cd "$(dirname "$0")"
mkdir -p deps
fetch() { # dir url tag
  [ -d "deps/$1" ] || git clone --depth 1 -b "$3" "$2" "deps/$1"
}
fetch SDL2 https://github.com/libsdl-org/SDL release-2.30.9
fetch unicorn https://github.com/unicorn-engine/unicorn 2.0.1.post1
fetch capstone https://github.com/capstone-engine/capstone 4.0.2
