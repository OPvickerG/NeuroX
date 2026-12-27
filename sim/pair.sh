#!/bin/bash
# ./pair.sh <S3 sketch> <car sketch> <host_test folder> <out> : both real sketches in one program
set -e
./build.sh "$1" "$4" > /dev/null
g++ -std=gnu++17 -O2 -w -I "$3/stub" -DCAR_SKETCH="\"$2\"" -c pair/car_side.cpp -o car_side.o
g++ -std=gnu++17 -O2 -march=native -w -I. -include Arduino.h harness7.cpp fw_$4.cpp pair.cpp car_side.o -o pair_$4
ls pair_$4
