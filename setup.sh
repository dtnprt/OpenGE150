#!/usr/bin/env bash
# Toolchain + Python-Pakete für Firmware-Build, Emulation und NAM-Tests (Debian/Ubuntu)
set -e
sudo apt-get install -y gcc-arm-none-eabi binutils-arm-none-eabi libnewlib-arm-none-eabi gcc g++ make python3-pip tio
pip install --user unicorn capstone pyelftools numpy pyocd
echo
echo "Optional: Referenz-NAM bauen (für nam/ref/ref_render.cpp):"
echo "  git clone https://github.com/sdatkinson/NeuralAmpModelerCore && sudo apt install libeigen3-dev"
echo "Optional: Ghidra für re/ghidra_scripts (headless-Analyse)."
