#!/bin/sh
# Fetch the version of OnbrightFlasher this was tested with, and add our wiring check.
# It has no open source licence, so its code is not included in this repository.
set -eu
cd "$(dirname "$0")"
commit=1d54d9091ea72b62884d337d1b90822fa8934020
if [ -e programmer ]; then
  echo "programmer/ already exists; remove it to fetch again" >&2
  exit 1
fi
git clone --quiet https://github.com/mightymos/OnbrightFlasher.git programmer/upstream
git -C programmer/upstream checkout --quiet "$commit"
mkdir programmer/src
for file in programmer/upstream/*.ino programmer/upstream/*.cpp programmer/upstream/*.h; do
  tr -d '\r' < "$file" > "programmer/src/$(basename "$file")"
done
patch -d programmer -p1 < onbright-flasher.patch
echo "Ready: now run 'pio run -t upload' in this folder"
