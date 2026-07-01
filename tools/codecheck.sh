#!/usr/bin/env bash

set -e

LANG=C make -C hvrd/build clean
LANG=C make -C hvrd/build 2> gcc.log
LANG=C make -C gpl/build/libhvrdl C=2 2> sparse.log
LANG=C make -C hvrd/build/hvrdl   C=2 2>> sparse.log
python tools/gccsparse2gitlab.py sparse sparse.log sparse.json
python tools/gccsparse2gitlab.py gcc    gcc.log gcc.json

cppcheck . --force --enable=all --xml --xml-version=2 2> cppcheck.xml
python tools/cppcheck2gitlab.py cppcheck.xml cppcheck.json

jq -s 'add' cppcheck.json sparse.json gcc.json > codecheck.json
