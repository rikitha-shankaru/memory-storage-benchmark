# Memory & Storage Benchmarking

**Author**: Likitha Shankar

## Overview

This project implements a high-performance memory and storage benchmarking system that generates sorted BLAKE3 hashes and writes them to disk. The benchmark explores the performance characteristics of different memory configurations, threading levels, and I/O patterns.

**Assignment Requirements (Revision 2):**
- Generate 2^26 (SMALL) or 2^32 (LARGE) BLAKE3 hashes of 10 bytes each
- Use 6-byte NONCE for hash generation
- Store records in sorted order (sorted by 10-byte hash)
- Run exactly 70 experiments: 63 for SMALL workload + 7 for LARGE workload
- Generate 4 separate performance plots as specified
- Implement search functionality with difficulty levels

## Features

- **BLAKE3 Hash Generation**: Generates 2^26 (SMALL) or 2^32 (LARGE) BLAKE3 hashes
- **External Merge Sort**: Efficiently sorts large datasets that don't fit in memory
- **Multi-threading**: Parallel hash generation, sorting, and I/O operations (pthread and OpenMP)
- **Memory Management**: Configurable memory limits for different workloads
- **Compression (optional)**: Reduce stored size by truncating leading hash bytes via `-c N`
- **Performance Analysis**: Assignment's 70 experiments with plotting; optional compression runs
- **Verification**: Built-in verification and search functionality

## Project Structure

```
├── main.cpp              # Main benchmark implementation
├── blake3.h              # BLAKE3 header file
├── blake3.c              # BLAKE3 implementation
├── blake3_portable.c     # Portable BLAKE3 code
├── blake3_dispatch.c     # BLAKE3 CPU feature dispatch
├── blake3_impl.h         # BLAKE3 internal implementation header
├── Makefile              # Build configuration
├── benchmark.sh          # Full benchmark script (70 experiments)
├── test_examples.sh      # Test script for assignment examples
├── compression_benchmark.sh  # Compression benchmark script
├── CHAMELEON_BUILD.sh    # Chameleon cloud build script
├── plot_results.py       # Performance plotting script
├── COMPRESSION_README.md # Compression benchmark documentation
├── README.md             # This file
├── results/              # Benchmark results directory
└── plots/                # Generated performance plots
```

## Building

### Prerequisites

- **Chameleon Cloud**: Ubuntu 24.03 instance (required for evaluation)
- **Local Development**: Linux/Unix system for development
- GCC/G++ compiler with C++17 support (default)
- Clang++ compiler (optional, for OpenMP builds)
- Python 3 with matplotlib and pandas (for plotting)

### Chameleon Cloud Setup

**Quick Chameleon Setup**:
```bash
# 1. Launch Ubuntu 24.03 instance on Chameleon
# 2. Connect via SSH
ssh -i your-key.pem ubuntu@your-instance-ip

# 3. Install dependencies
sudo apt update && sudo apt install -y build-essential python3 python3-pip

# 4. Clone repository
git clone https://github.com/datasys-classrooms/cs553-fall2025-hw4-liso.git
cd cs553-fall2025-hw4-liso

# 5. Build and test
make clean && make
./vaultx -h
```

### Compilation

```bash
# Build the project (default: GCC)
make

# Build with Clang + OpenMP (faster parallel performance)
make vaultx-openmp

# Build optimized for Chameleon Cloud
make chameleon

# Build with Clang + OpenMP for Chameleon
make vaultx-openmp-chameleon

# Clean build artifacts
make clean

# View all available targets
make help
```

### Chameleon-Specific Targets

```bash
# Build optimized for Chameleon Cloud (with native CPU optimizations)
make chameleon

# Test Chameleon build
make test-chameleon

# Build with Clang + OpenMP (Chameleon optimized)
make vaultx-openmp-chameleon

# Use Chameleon build script
./CHAMELEON_BUILD.sh
```

## Usage

### Basic Usage

```bash
# Generate 1GB dataset with 8 threads and 128MB memory
./vaultx -t 8 -i 1 -k 26 -m 128 -g temp.dat -f output.dat

# Generate 64GB dataset with 16 threads and 1GB memory
./vaultx -t 16 -i 1 -k 32 -m 1024 -g temp.dat -f output.dat

# Generate 64GB (K=32) with compression (store ~24GB by discarding 6 leading bytes)
./vaultx -t 24 -i 1 -k 32 -m 16384 -c 6 -g temp.dat -f k32_comp.dat -d true
```

### Command Line Arguments

| Option | Description | Default |
|--------|-------------|---------|
| `-t, --threads NUM` | Number of compute threads | 1 |
| `-i, --iothreads NUM` | Number of I/O threads | 1 |
| `-k, --exponent NUM` | Exponent k (26 for SMALL, 32 for LARGE) | 26 |
| `-m, --memory NUM` | Memory size in MB | 1 |
| `-c, --compression NUM` | Discard leading hash bytes [0..10] to shrink output | 0 |
| `-g, --tempfile NAME` | Temporary output file name | temp.dat |
| `-f, --file NAME` | Final output file name | output.dat |
| `-p, --print NUM` | Print specified number of records | - |
| `-s, --search NUM` | Search specified number of records | - |
| `-q, --difficulty NUM` | Set search difficulty in bytes | 4 |
| `-v, --verify` | Enable verification test | - |
| `-d, --debug [true\|false]` | Turn debug on/off | false |
| `-h, --help` | Display help message | - |

### Examples

```bash
# Debug mode with progress output
./vaultx -t 8 -i 1 -k 26 -m 128 -g temp.dat -f output.dat -d true

# Non-debug mode (clean output)
./vaultx -t 8 -i 1 -k 26 -m 128 -g temp.dat -f output.dat -d false

# Verify sorted order
./vaultx -f output.dat -v

# Print first 8 records
./vaultx -f output.dat -p 8

# Search for 1000 records with 4-byte difficulty
./vaultx -f output.dat -s 1000 -q 4
```

## Benchmarking

### Test Examples

```bash
# Run all assignment examples to verify functionality
./test_examples.sh
```

### Full Benchmark (70 experiments)

```bash
# Run full benchmark (takes ~1 hour)
./benchmark.sh
```

**SMALL Workload (K=26): 63 experiments**
- **Memory sizes**: 256MB, 512MB, 1024MB (3)
- **Compute threads**: 1, 2, 4, 8, 12, 24, 48 (7)
- **I/O threads**: 1, 2, 4 (3)
- **Total**: 3 × 7 × 3 = 63 experiments

**LARGE Workload (K=32): 7 experiments**
- **Memory sizes**: 1024MB, 2048MB, 4096MB, 8192MB, 16384MB, 32768MB, 65536MB (7)
- **Compute threads**: 24 (fixed)
- **I/O threads**: 1 (fixed)
- **Total**: 7 × 1 × 1 = 7 experiments

### Performance Analysis

```bash
# Generate performance plots
python3 plot_results.py results/benchmark_results.txt
```

This creates 4 separate plots as required by the assignment:
1. **K=26, I/O=1**: Hash throughput vs Memory Size and Compute threads
2. **K=26, I/O=2**: Hash throughput vs Memory Size and Compute threads  
3. **K=26, I/O=4**: Hash throughput vs Memory Size and Compute threads
4. **K=32, I/O=1, Compute=24**: Hash throughput vs Memory Size

Additional outputs:
- Summary heatmap showing all configurations
- Analysis report with best/worst configurations
- Performance insights and recommendations

### Latest Results (from `results/benchmark_results.txt`)

SMALL workload (K=26):
- Best configuration: memory 256MB or 512MB, compute 12, I/O 1
- Throughput: 8.63 MH/s, I/O 164.57 MB/s
- Total time: 7.778 s

LARGE workload (K=32):
- Best configuration: memory 16384MB (16GB), compute 24, I/O 1
- Total time: 760.477 s (Hash 5.65 MH/s, I/O 107.72 MB/s)
- Reference points: 64GB RAM → 786.601 s; 4GB RAM → 921.940 s

To regenerate the summary table with the latest numbers, open `results/summary.txt` (kept in sync with `results/benchmark_results.txt`).

### Compression Benchmarks

Compression is enabled via `-c N` (discard N leading bytes from each 10‑byte hash). For leaderboard compression timings, run:

```bash
# Build if needed
make

# Run compression benchmarks for K=32 (24GB outputs)
./compression_benchmark.sh

# View results
cat results/compression_results.txt
```

Expected output files live under `results/` and include timings for:
- K=32, memory 65536MB (64GB), compression 6
- K=32, memory 4096MB (4GB), compression 6

See `COMPRESSION_README.md` for detailed compression benchmark instructions.

### Helper Scripts

- `benchmark.sh`: assignment's 70 experiments (K=26 grid + K=32 sweep)
- `compression_benchmark.sh`: runs K=32 compressed experiments for the leaderboard
- `test_examples.sh`: quick functional checks for assignment examples
- `CHAMELEON_BUILD.sh`: build script optimized for Chameleon Cloud
- `plot_results.py`: generates plots from `results/benchmark_results.txt`

## Output Format

### Debug Mode
```
[0.05] HashGen 25.00%: 5.96 MH/s : I/O 0.00 MB/s
[0.10] HashGen 50.00%: 5.96 MH/s : I/O 0.00 MB/s
[0.15] HashGen 75.00%: 5.96 MH/s : I/O 0.00 MB/s
[0.17] HashGen 100.00%: 5.96 MH/s : I/O 0.00 MB/s
[0.17] Shuffle 25.00%: 0.00 MH/s : I/O 0.00 MB/s
[0.17] Shuffle 50.00%: 0.00 MH/s : I/O 0.00 MB/s
[0.17] Shuffle 75.00%: 0.00 MH/s : I/O 0.00 MB/s
[0.17] Shuffle 100.00%: 0.00 MH/s : I/O 0.00 MB/s
Total Throughput: 5.96 MH/s 0.00 MB/s
Total Time: 0.176000 seconds
```

### Non-Debug Mode
```
vaultx t8 i1 m128 k26 5.96 0.00 0.176000
```

## Data Format

Each record is 16 bytes in memory:
- **Hash**: 10 bytes (BLAKE3 hash)
- **Nonce**: 6 bytes (random nonce)

On disk, records are stored based on compression settings:
- Without compression (`-c 0`): 16 bytes per record (10-byte hash + 6-byte nonce)
- With compression (`-c N`): (10-N) bytes hash + 6 bytes nonce per record

Records are sorted by hash value and written in binary format.

## Performance Characteristics

The benchmark measures:
- **Hash Throughput**: Million hashes per second (MH/s)
- **I/O Throughput**: Megabytes per second (MB/s)
- **Total Time**: Total execution time in seconds

## Verification

The system includes built-in verification:
- **Sorted Order**: Verifies records are sorted by hash
- **Zero Nonces**: Counts records with zero nonces
- **Total Records**: Validates record count

## Search Functionality

The search feature allows:
- **Random Search**: Generate random search patterns
- **Difficulty Levels**: Search by prefix length (3, 4, 5 bytes)
- **Performance Metrics**: Measure search throughput and latency
- **Binary Search**: Efficient binary search on sorted hash prefixes

## Troubleshooting

### Common Issues

1. **Compilation Errors**: Ensure GCC/G++ supports C++17, or use Clang
2. **Memory Issues**: Use appropriate memory limits for your system
3. **File Permissions**: Ensure write permissions for output files
4. **Plotting Errors**: Install matplotlib and pandas: `pip3 install matplotlib pandas`
5. **OpenMP Support**: For OpenMP builds, ensure Clang is installed with OpenMP support

### Chameleon-Specific Issues

1. **Instance Limits**: Monitor CPU, memory, and storage usage
2. **Network Issues**: Ensure stable connection for long-running benchmarks
3. **Storage Performance**: Use SSD storage for better I/O performance
4. **Thread Configuration**: Match thread count to available CPU cores
5. **Build Issues**: Use `CHAMELEON_BUILD.sh` or `make vaultx-openmp-chameleon` for optimized builds

### Performance Tips

1. **Memory Configuration**: Use appropriate memory limits based on dataset size (e.g., 1GB for 64GB datasets)
2. **Thread Count**: Match thread count to CPU cores for optimal performance
3. **I/O Threads**: Use 1-2 I/O threads for most workloads
4. **OpenMP Build**: Use `make vaultx-openmp` for better parallel performance
5. **Storage**: Use fast SSD storage for better I/O performance

## Implementation Details

### Architecture

- **Hash Generation**: Multi-threaded BLAKE3 hash generation using pthread or OpenMP
- **Sorting**: External merge sort for large datasets that don't fit in memory
- **I/O**: Binary file I/O with configurable threading
- **Memory Management**: Configurable memory limits and batching

### Algorithms

- **BLAKE3**: Full BLAKE3 cryptographic hash library implementation
- **External Merge Sort**: Two-phase sorting (sort chunks in memory, then merge sorted chunks)
- **Threading**: Pthread-based parallel processing with optional OpenMP support for improved performance

### Build Options

- **Default Build**: GCC/G++ with pthread support
- **OpenMP Build**: Clang++ with OpenMP for better parallel performance
- **Chameleon Build**: Optimized with native CPU features (`-march=native -mtune=native`)

## License

This project is part of CS553 Cloud Computing coursework at Illinois Institute of Technology.

## Contact

For questions or issues, please contact the course instructor or TAs.
