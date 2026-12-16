#!/bin/bash
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
cc -Wall -Wextra -Werror -shared -fPIC startup.c -o "$tmp/startup.so" -lX11 -lXrandr -ldl
cc -Wall -Wextra -Werror test.c -o "$tmp/test" -lX11
xvfb-run -a -s '-screen 0 1920x1080x24' env WXWORK_GEOMETRY="$tmp/geometry" \
    LD_PRELOAD="$tmp/startup.so" "$tmp/test"
