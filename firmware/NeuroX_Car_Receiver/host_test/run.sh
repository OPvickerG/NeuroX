#!/bin/sh
# Runs the car receiver on the PC with a fake ESP32 + radio (safety checks), with both settings of OLD_SENDERS.
cd "$(dirname "$0")" || exit 1
F="-std=gnu++17 -Wall -Wno-unused-function -Wno-unused-variable -Wno-sign-compare -I stub"
g++ $F test_car.cpp -o /tmp/test_car && /tmp/test_car || exit 1
sed 's/OLD_SENDERS = false;/OLD_SENDERS = true; /' ../NeuroX_Car_Receiver.ino > /tmp/car_old.ino
g++ $F -DSKETCH='"/tmp/car_old.ino"' test_car.cpp -o /tmp/test_car2 || exit 1
/tmp/test_car2 > /tmp/car2.txt; r=$?; grep -E "FAIL|checks" /tmp/car2.txt; exit $r
