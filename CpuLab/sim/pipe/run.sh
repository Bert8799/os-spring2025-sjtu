#!/bin/bash

# Global config
iaddq=true  # If true, add TFLAGS=-i; if false, don't add
clean_build=true
base_path=".."
LINE_CHAR="="
LINE_COLOR="\033[0;32m"
RESET_COLOR="\033[0m"
LINE_WIDTH=80

print_line() {
    local line
    line=$(printf "%0.s$LINE_CHAR" $(seq 1 $LINE_WIDTH))
    echo -e "${LINE_COLOR}${line}${RESET_COLOR}"
}

if [ ! -d "$base_path" ]; then
    echo "Base path does not exist: $base_path"
    exit 1
fi

# 1. Build pipe simulator
cd "$base_path/pipe" || { echo "Failed to enter pipe directory"; exit 1; }
$clean_build && make clean
make VERSION=full || { echo "make VERSION=full failed"; exit 1; }
print_line

# 2. Validate YIS results
cd "$base_path/pipe" || { echo "Failed to enter pipe directory"; exit 1; }
make drivers || { echo "make drivers failed"; exit 1; }
"$base_path/misc/yis" sdriver.yo || { echo "yis sdriver.yo failed"; exit 1; }
"$base_path/misc/yis" ldriver.yo || { echo "yis ldriver.yo failed"; exit 1; }
print_line

# 3. First correctness check - ssim
cd "$base_path/pipe" || { echo "Failed to enter pipe directory"; exit 1; }
./correctness.pl || { echo "correctness.pl failed"; exit 1; }
print_line

# 4. Run y86-code benchmark tests
cd "$base_path/y86-code" || { echo "Failed to enter y86-code directory"; exit 1; }
make testpsim || { echo "make testpsim failed"; exit 1; }
print_line

# 5. Run ptest regression tests
cd "$base_path/ptest" || { echo "Failed to enter ptest directory"; exit 1; }
if [ "$iaddq" = true ]; then
    make SIM="$base_path/pipe/psim" TFLAGS=-i || { echo "make with TFLAGS=-i failed"; exit 1; }
else
    make SIM="$base_path/pipe/psim" || { echo "make failed"; exit 1; }
fi
print_line

# 6. Second correctness check - psim
cd "$base_path/pipe" || { echo "Failed to enter pipe directory"; exit 1; }
./correctness.pl -p || { echo "Second correctness.pl failed"; exit 1; }
print_line
