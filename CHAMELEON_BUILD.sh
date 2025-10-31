#!/bin/bash

###############################################################################
# Memory & Storage Benchmarking - Chameleon Cloud Build Script
# 
# Author: Likitha Shankar
# 
# This script builds the vaultx executable optimized for Chameleon Cloud servers
# using Clang compiler with OpenMP support for improved parallel performance.
# 
# Features:
# - Uses Clang++ with OpenMP for better parallel hash generation and sorting
# - Includes native CPU optimizations (-march=native -mtune=native)
# - Automatically installs OpenMP dependencies if needed
# 
# Usage:
#   ./CHAMELEON_BUILD.sh
# 
# Prerequisites:
#   - Ubuntu/Debian-based system (tested on Ubuntu 24.03)
#   - sudo access for installing dependencies
# 
# Output:
#   Creates vaultx-openmp-chameleon executable optimized for Chameleon servers
###############################################################################

echo "======================================"
echo "Building vaultx with Clang + OpenMP"
echo "======================================"
echo ""

# Create build directory
mkdir -p build

# Step 1: Check OpenMP installation
if ! ldconfig -p | grep -q libomp; then
    echo "WARNING: OpenMP not found. Installing..."
    sudo apt-get update
    sudo apt-get install -y libomp-dev
fi

# Step 2: Build with pure Clang (all files)
echo "Compiling main.cpp with Clang++..."
clang++ -std=c++17 -O3 -fopenmp -flto -pthread -march=native -mtune=native -I. \
    -c main.cpp -o build/main_openmp.o

echo "Compiling blake3.c with Clang..."
clang -O3 -march=native -mtune=native -c blake3.c -o build/blake3.o

echo "Compiling blake3_portable.c with Clang..."
clang -O3 -march=native -mtune=native -c blake3_portable.c -o build/blake3_portable.o

echo "Compiling blake3_dispatch.c with Clang..."
clang -O3 -march=native -mtune=native -c blake3_dispatch.c -o build/blake3_dispatch.o

# Step 3: Link everything
echo "Linking with Clang++..."
clang++ -O3 -flto -fopenmp -pthread \
    build/main_openmp.o build/blake3.o build/blake3_portable.o build/blake3_dispatch.o \
    -o vaultx-openmp

# Step 4: Verify build
if [ -f "./vaultx-openmp" ]; then
    echo ""
    echo "✅ Build successful: vaultx-openmp"
    echo ""
    echo "Quick test:"
    ./vaultx-openmp -h
    
    echo ""
    echo "Usage: ./vaultx-openmp -t 24 -i 1 -m 256 -k 26 -g temp.dat -f out.dat -d false"
else
    echo "❌ Build failed!"
    exit 1
fi

