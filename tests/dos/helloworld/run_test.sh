#!/bin/bash

# the clipboard is the user's
export LXA_CLIPBOARD=0

cd "$(dirname "$0")"
../../test_runner.sh "../../../target/x86_64-linux/bin/lxa" "../../../src/rom/lxa.rom" "helloworld" "expected.out" "actual.out"
