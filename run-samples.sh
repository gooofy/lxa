#!/bin/bash

#bash build.sh install

# the clipboard is the user's
export LXA_CLIPBOARD=0

LXA=/home/guenter/projects/amiga/lxa/usr/bin/lxa

echo "SYS:Samples/RGBBoxes" | ${LXA}
echo "SYS:Samples/SimpleGad" | ${LXA}




