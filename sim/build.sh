#!/bin/bash
# ./build.sh ../firmware/NeuroX_Car_Sender/NeuroX_Car_Sender.ino car   -> sim_car (gesture constants can be overridden: T_BLINK_FIRM=0.8 ./sim_car)
python3 - "$1" fw_$2.cpp <<'P'
import re,sys
s=open(sys.argv[1]).read()
def f(m): return f'{m[1]}{m[2]}{m[3]} = getenv("T_{m[2].strip()}")?({m[1].split()[2]})atof(getenv("T_{m[2].strip()}")):{m[4]};'
a=s.find('// 4. GESTURE CONSTANTS'); b=s.find('// 5. TYPES')
if a>0: s=s[:a]+re.sub(r'(static const (?:float|uint32_t|uint8_t)\s+)([A-Z0-9_]+)(\s*)= ([^;]+);',f,s[a:b])+s[b:]
s=s.replace('#include <Arduino.h>','#include <Arduino.h>\n#include <cstdlib>',1)
open(sys.argv[2],'w').write(s)
P
g++ -std=gnu++17 -O2 -march=native -w -I. -include Arduino.h harness7.cpp fw_$2.cpp -o sim_$2 2>&1 | grep -E "error" ; ls sim_$2
