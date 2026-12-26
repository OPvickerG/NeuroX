#!/bin/sh
# Runs the car receiver on the PC with a fake ESP32 + radio (safety checks).
cd "$(dirname "$0")" && g++ -std=gnu++17 -Wall -Wno-unused-function -Wno-unused-variable -Wno-sign-compare -I stub test_car.cpp -o /tmp/test_car && /tmp/test_car
