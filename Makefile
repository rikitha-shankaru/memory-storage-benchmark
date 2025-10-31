###############################################################################
# Memory & Storage Benchmarking - Build Configuration
# 
# Author: Likitha Shankar
# 
# This Makefile provides build targets for the vaultx benchmarking executable.
# 
# Available build targets:
#   make                    - Default build with GCC/G++ (pthread)
#   make vaultx-openmp      - Build with Clang++ and OpenMP (better parallel performance)
#   make chameleon          - Build optimized for Chameleon Cloud
#   make vaultx-openmp-chameleon - Build with Clang++/OpenMP for Chameleon
#   make clean              - Remove build artifacts
#   make help               - Display all available targets
# 
# Configurable constants (can be overridden at make time):
#   make NONCE_SIZE=6 HASH_SIZE=10
# 
# Prerequisites:
#   - GCC/G++ with C++17 support (default)
#   - Clang++ with OpenMP support (for OpenMP builds)
#   - BLAKE3 source files (blake3.c, blake3_portable.c, blake3_dispatch.c)
###############################################################################

# Configurable constants (can be overridden at make time)
# e.g., make NONCE_SIZE=6 HASH_SIZE=10
NONCE_SIZE ?= 6
HASH_SIZE ?= 10

# Compiler and flags
CXX = g++
CC = gcc
CXXFLAGS = -std=c++17 -O3 -Wall -Wextra -pthread -DNONCE_SIZE=$(NONCE_SIZE) -DHASH_SIZE=$(HASH_SIZE)
CFLAGS = -O3 -Wall -Wextra
LDFLAGS = -pthread

# Clang with OpenMP (faster)
CLANG_CXX = clang++
CLANG_CXXFLAGS = -std=c++17 -O3 -Wall -Wextra -fopenmp -pthread
CLANG_LDFLAGS = -fopenmp -pthread

# Chameleon-specific optimizations
CHAMELEON_CXXFLAGS = -std=c++17 -O3 -Wall -Wextra -pthread -march=native -mtune=native
CHAMELEON_CFLAGS = -O3 -Wall -Wextra -march=native -mtune=native

# Directories
SRC_DIR = .
BUILD_DIR = build
BLAKE3_DIR = blake3

# Source files
MAIN_SRC = $(SRC_DIR)/main.cpp
BLAKE3_SRC = $(SRC_DIR)/blake3.c $(SRC_DIR)/blake3_portable.c $(SRC_DIR)/blake3_dispatch.c

# Object files
MAIN_OBJ = $(BUILD_DIR)/main.o
BLAKE3_OBJ = $(BUILD_DIR)/blake3.o $(BUILD_DIR)/blake3_portable.o $(BUILD_DIR)/blake3_dispatch.o

# Target executable
TARGET = vaultx

# Default target
all: $(TARGET)

# Create build directory
$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# Compile main source
$(MAIN_OBJ): $(MAIN_SRC) | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Compile BLAKE3 source files
$(BUILD_DIR)/blake3.o: $(SRC_DIR)/blake3.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/blake3_portable.o: $(SRC_DIR)/blake3_portable.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/blake3_dispatch.o: $(SRC_DIR)/blake3_dispatch.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Link executable
$(TARGET): $(MAIN_OBJ) $(BLAKE3_OBJ)
	$(CXX) $(LDFLAGS) $^ -o $@

# Clean build artifacts
clean:
	rm -rf $(BUILD_DIR) $(TARGET)

# Install dependencies (BLAKE3)
deps:
	@if [ ! -d "$(BLAKE3_DIR)" ]; then \
		echo "Cloning BLAKE3 repository..."; \
		git clone https://github.com/BLAKE3-team/BLAKE3.git $(BLAKE3_DIR); \
	fi

# Run small benchmark (1GB)
bench-small: $(TARGET)
	./$(TARGET) -t 8 -i 1 -k 26 -m 128 -g temp.dat -f output.dat

# Run large benchmark (64GB)
bench-large: $(TARGET)
	./$(TARGET) -t 8 -i 1 -k 32 -m 1024 -g temp.dat -f output.dat

# Run verification
verify: $(TARGET)
	./$(TARGET) -f output.dat -v

# Run print test
print: $(TARGET)
	./$(TARGET) -f output.dat -p 8

# Run search test
search: $(TARGET)
	./$(TARGET) -f output.dat -s 1000 -q 4

# Run all performance experiments
benchmark: $(TARGET)
	chmod +x benchmark.sh
	./benchmark.sh

# Install plotting dependencies
install-plot-deps:
	python3 -m venv venv
	venv/bin/pip install matplotlib pandas

# Generate performance plots
plots: install-plot-deps
	venv/bin/python3 plot_results.py results/benchmark_results.txt

# Build optimized for Chameleon
chameleon: $(TARGET)
	@echo "Building optimized version for Chameleon..."

# Compile main source for Chameleon
$(BUILD_DIR)/main_chameleon.o: $(MAIN_SRC) | $(BUILD_DIR)
	$(CXX) $(CHAMELEON_CXXFLAGS) -c $< -o $@

# Compile BLAKE3 source for Chameleon
$(BUILD_DIR)/blake3_simple_chameleon.o: $(BLAKE3_SRC) | $(BUILD_DIR)
	$(CC) $(CHAMELEON_CFLAGS) -c $< -o $@

# Link executable for Chameleon
vaultx_chameleon: $(BUILD_DIR)/main_chameleon.o $(BUILD_DIR)/blake3_simple_chameleon.o
	$(CXX) $(LDFLAGS) $^ -o $@

# Test Chameleon build
test-chameleon: vaultx_chameleon
	./vaultx_chameleon -t 4 -i 1 -k 20 -m 128 -g temp.dat -f output.dat -d false
	./vaultx_chameleon -f output.dat -v

# Build with Clang + OpenMP (faster)
vaultx-openmp: $(BUILD_DIR)
	@echo "Building with Clang + OpenMP..."
	$(CLANG_CXX) $(CLANG_CXXFLAGS) -c main.cpp -o build/main_openmp.o
	$(CC) $(CFLAGS) -c blake3.c -o build/blake3.o
	$(CC) $(CFLAGS) -c blake3_portable.c -o build/blake3_portable.o
	$(CC) $(CFLAGS) -c blake3_dispatch.c -o build/blake3_dispatch.o
	$(CLANG_CXX) $(CLANG_LDFLAGS) build/main_openmp.o build/blake3.o build/blake3_portable.o build/blake3_dispatch.o -o vaultx-openmp

# Build with Clang + OpenMP for Chameleon (with native optimizations)
vaultx-openmp-chameleon: $(BUILD_DIR)
	@echo "Building with Clang + OpenMP (Chameleon optimized)..."
	$(CLANG_CXX) $(CLANG_CXXFLAGS) -march=native -mtune=native -c main.cpp -o build/main_openmp_chameleon.o
	$(CC) $(CFLAGS) -march=native -mtune=native -c blake3.c -o build/blake3_chameleon.o
	$(CC) $(CFLAGS) -march=native -mtune=native -c blake3_portable.c -o build/blake3_portable_chameleon.o
	$(CC) $(CFLAGS) -march=native -mtune=native -c blake3_dispatch.c -o build/blake3_dispatch_chameleon.o
	$(CLANG_CXX) $(CLANG_LDFLAGS) build/main_openmp_chameleon.o build/blake3_chameleon.o build/blake3_portable_chameleon.o build/blake3_dispatch_chameleon.o -o vaultx-openmp-chameleon

# Test OpenMP builds
test-openmp: vaultx-openmp
	./vaultx-openmp -t 4 -i 1 -k 20 -m 128 -g temp.dat -f output.dat -d false

# Run search benchmark
search-bench: vaultx
	chmod +x search_benchmark.sh
	./search_benchmark.sh

# Help target
help:
	@echo "Available targets:"
	@echo "  all          - Build the vaultx executable"
	@echo "  clean        - Remove build artifacts"
	@echo "  deps         - Install BLAKE3 dependency"
	@echo "  bench-small  - Run small benchmark (1GB)"
	@echo "  bench-large  - Run large benchmark (64GB)"
	@echo "  verify       - Verify output file"
	@echo "  print        - Print sample records"
	@echo "  search       - Run search test"
	@echo "  benchmark    - Run all 49 performance experiments"
	@echo "  install-plot-deps - Install plotting dependencies"
	@echo "  plots        - Generate performance plots"
	@echo "  chameleon    - Build optimized for Chameleon"
	@echo "  test-chameleon - Test Chameleon build"
	@echo "  vaultx-openmp - Build with Clang + OpenMP (faster)"
	@echo "  vaultx-openmp-chameleon - Build OpenMP for Chameleon"
	@echo "  test-openmp  - Test OpenMP build"
	@echo "  help         - Show this help message"

.PHONY: all clean deps bench-small bench-large verify print search benchmark install-plot-deps plots chameleon test-chameleon vaultx-openmp vaultx-openmp-chameleon test-openmp search-bench help