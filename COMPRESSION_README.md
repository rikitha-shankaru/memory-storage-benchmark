# Compression Benchmark Instructions

## Running Compression Tests

To get the compression timings for the leaderboard form:

```bash
# Navigate to your project directory on Chameleon
cd ~/cs553-fall2025-hw4-liso

# Make sure the executable is built
make

# Run compression benchmarks
./compression_benchmark.sh
```

This will run:
1. **K=32 with compression (64GB RAM)**: Expected output ~24GB file
2. **K=32 with compression (4GB RAM)**: Expected output ~24GB file

## Understanding Compression

The `-c 6` flag discards the first 6 bytes of each 10-byte hash, reducing:
- 64GB dataset → 24GB dataset (with compression)
- Each hash goes from 10 bytes → 4 bytes (60% reduction)

This simulates storage compression where only partial hashes are stored.

## Expected Results Format

The script will output timings like:
```
K=32, Memory=65536MB, Compute=24, I/O=1, Compression=6, Time=XXX.XXX s
K=32, Memory=4096MB, Compute=24, I/O=1, Compression=6, Time=XXX.XXX s
```

Use these times for the leaderboard form fields.

## Storage Note

Compression benchmarks will generate 24GB files. Make sure you have sufficient disk space on your Chameleon instance.

## Time Estimates

Based on your current K=32 results:
- Without compression: ~760-900s
- With compression: Estimated 300-500s (smaller file = less I/O)

