#!/bin/bash

#bash build.sh install

# the clipboard is the user's
export LXA_CLIPBOARD=0

LXA=$(cd "$(dirname "$0")/../.." && pwd)/usr/bin/lxa

echo "SYS:Samples/RGBBoxes" | "${LXA}"
echo "SYS:Samples/SimpleGad" | "${LXA}"




