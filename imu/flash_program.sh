#!/bin/bash
# Flash script for HA3 IMU sub-applications
# This script uses picotool to upload both applications to the Pico

set -e
BUILD_DIR="${1:-build}"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

echo -e "${YELLOW}HA3 IMU Application Flashing Script${NC}"
echo "========================================"

# Check if picotool is available
if ! command -v picotool &> /dev/null; then
    echo -e "${RED}Error: picotool not found. Please install it first.${NC}"
    echo "Installation: https://github.com/raspberrypi/picotool"
    exit 1
fi

# Check if build files exist
if [ ! -f "${BUILD_DIR}/application1.uf2" ]; then
    echo -e "${RED}Error: ${BUILD_DIR}/application1.uf2 not found${NC}"
    echo "Please build the project first with CMake"
    exit 1
fi

if [ ! -f "${BUILD_DIR}/application2.bin" ]; then
    echo -e "${RED}Error: ${BUILD_DIR}/application2.bin not found${NC}"
    echo "Please build the project first with CMake"
    exit 1
fi

# Put device in BOOTSEL mode if connected
echo -e "${YELLOW}Waiting for Pico in BOOTSEL mode...${NC}"
sleep 2

# Flash Application 1 at base address
echo -e "${YELLOW}Flashing Application 1 (Gesture Recognition) at 0x10000000...${NC}"
picotool load ${BUILD_DIR}/application1.uf2 -v
sleep 1

# Flash Application 2 at offset address
echo -e "${YELLOW}Flashing Application 2 (Air-Writing) at 0x10140000...${NC}"
picotool load ${BUILD_DIR}/application2.bin --offset 0x10140000 -v -x
sleep 1

echo -e "${GREEN}Flashing complete!${NC}"
echo "========================================"
echo "Application 1 (Gesture Recognition) at 0x10000000"
echo "Application 2 (Air-Writing) at 0x10140000"
echo ""
echo "Boot sequence:"
echo "1. Device starts with Application 1"
echo "2. Perform gestures: ring -> triangle -> wing"
echo "3. On correct sequence, switches to Application 2"
echo "4. Record air-written characters (default 3)"
echo "5. Sends trajectories to server for OCR"
echo "6. Returns to Application 1 on logout"
echo ""
