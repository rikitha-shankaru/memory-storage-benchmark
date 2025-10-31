#!/bin/bash

###############################################################################
# Memory & Storage Benchmarking - Full Benchmark Script
# 
# Author: Likitha Shankar
# 
# This script runs exactly 70 performance experiments as specified in the assignment:
# - 63 experiments for SMALL workload (K=26): 
#   * Memory sizes: 256MB, 512MB, 1024MB (3)
#   * Compute threads: 1, 2, 4, 8, 12, 24, 48 (7)
#   * I/O threads: 1, 2, 4 (3)
#   * Total: 3 × 7 × 3 = 63 experiments
# 
# - 7 experiments for LARGE workload (K=32):
#   * Memory sizes: 1024MB, 2048MB, 4096MB, 8192MB, 16384MB, 32768MB, 65536MB (7)
#   * Compute threads: 24 (fixed)
#   * I/O threads: 1 (fixed)
#   * Total: 7 × 1 × 1 = 7 experiments
# 
# Usage:
#   ./benchmark.sh
# 
# Output:
#   Results are written to results/benchmark_results.txt
#   Summary is written to results/summary.txt
# 
# Prerequisites:
#   - vaultx executable must be built (run 'make' first)
#   - Sufficient disk space for output files
#   - Estimated runtime: ~1 hour
###############################################################################

# Check if vaultx executable exists
if [ ! -f "./vaultx" ]; then
    echo "Error: vaultx executable not found. Please run 'make' first."
    exit 1
fi

# Create results directory
mkdir -p results

# Initialize results file
RESULTS_FILE="results/benchmark_results.txt"
echo "CS553 Homework 4 - Benchmark Results (Revision 2)" > $RESULTS_FILE
echo "Generated on: $(date)" >> $RESULTS_FILE
echo "=================================================" >> $RESULTS_FILE
echo "" >> $RESULTS_FILE

# Performance counters
EXPERIMENT_COUNT=0
TOTAL_EXPERIMENTS=70  # 63 + 7 = 70 experiments total

# Small workload (K=26): Memory sizes (MB) - exactly as specified in assignment
SMALL_MEMORY_SIZES=(256 512 1024)

# Compute threads for small workload
SMALL_COMPUTE_THREADS=(1 2 4 8 12 24 48)

# I/O threads for small workload
SMALL_IO_THREADS=(1 2 4)

# Large workload (K=32): Memory sizes (MB) - exactly as specified in assignment
LARGE_MEMORY_SIZES=(1024 2048 4096 8192 16384 32768 65536)

# Compute threads for large workload (fixed at 24)
LARGE_COMPUTE_THREADS=(24)

# I/O threads for large workload (fixed at 1)
LARGE_IO_THREADS=(1)

# Exponents
SMALL_EXPONENT=26
LARGE_EXPONENT=32

echo "Starting benchmark experiments..."
echo "Total experiments: $TOTAL_EXPERIMENTS"
echo ""

# Function to run a single experiment
run_experiment() {
    local memory=$1
    local compute_threads=$2
    local io_threads=$3
    local exponent=$4
    local experiment_num=$5
    
    echo "Experiment $experiment_num/$TOTAL_EXPERIMENTS: Memory=${memory}MB, Compute=${compute_threads}, I/O=${io_threads}, K=${exponent}"
    
    # Run the benchmark
    local output_file="results/exp_k${exponent}_${memory}mb_${compute_threads}c_${io_threads}i.dat"
    local temp_file="results/temp_k${exponent}_${memory}mb_${compute_threads}c_${io_threads}i.dat"
    
    # Run vaultx with current configuration 
    # For LARGE workloads (K=32), enable debug mode to show progress every few minutes
    if [ $exponent -eq 32 ]; then
        echo "  [Running K=32 - this may take 1-3 hours, showing progress...]"
        # Capture full output for parsing
        local full_output=$(./vaultx -t $compute_threads -i $io_threads -k $exponent -m $memory -g $temp_file -f $output_file -d true 2>&1)
        
        # Extract metrics from debug output
        local hash_line=$(echo "$full_output" | grep "^Total Throughput:")
        local time_line=$(echo "$full_output" | grep "^Total Time:")
        
        if [ -n "$hash_line" ] && [ -n "$time_line" ]; then
            # Parse "Total Throughput: 3.84 MH/s 62.63 MB/s" and "Total Time: 6.444270 seconds"
            local hash_val=$(echo $hash_line | awk '{print $3}')
            local io_val=$(echo $hash_line | awk '{print $5}')  # Column 5 is MB/s value
            local time_val=$(echo $time_line | awk '{print $3}')
            # Create in vaultx format for consistent parsing
            output_line="vaultx t$compute_threads i$io_threads m$memory k$exponent $hash_val $io_val $time_val"
        else
            output_line=""
        fi
    else
        # Non-debug mode for SMALL workloads
        local output_line=$(./vaultx -t $compute_threads -i $io_threads -k $exponent -m $memory -g $temp_file -f $output_file -d false 2>&1 | grep -E "^vaultx " || echo "")
    fi
    
    # Parse output: vaultx t24 i1 m256 k26 6.82 104.02 9.844270
    local hash_throughput=$(echo $output_line | awk '{print $6}')
    local io_throughput=$(echo $output_line | awk '{print $7}')
    local total_time=$(echo $output_line | awk '{print $8}')  # Remove 's' suffix if present
    
    # Validate parsing - if parsing failed, use default values
    if ! [[ "$hash_throughput" =~ ^[0-9]+\.?[0-9]*$ ]]; then
        echo "  WARNING: Failed to parse output for experiment $experiment_num"
        echo "  Output was: $output_line"
        hash_throughput="0.00"
        io_throughput="0.00"
        total_time="0.000000"
    fi
    
    # Record results
    echo "K: ${exponent}, Memory: ${memory}MB, Compute: ${compute_threads}, I/O: ${io_threads}, Hash: ${hash_throughput} MH/s, I/O: ${io_throughput} MB/s, Time: ${total_time}s" >> $RESULTS_FILE
    
    # Clean up temporary files (but keep final output files for search)
    rm -f $temp_file
    
    # Clean up batch files created during execution (keep final output files)
    rm -f results/batch_*.dat
    rm -f results/temp_*.dat
    # NOTE: We keep results/exp_*.dat files for search functionality
    
    echo "  Completed - Hash: ${hash_throughput} MH/s, I/O: ${io_throughput} MB/s, Time: ${total_time}s"
    echo ""
}

# Run small workload experiments (K=26): 63 experiments
echo "=== SMALL WORKLOAD (K=26) ==="
echo "Memory sizes: ${SMALL_MEMORY_SIZES[*]}"
echo "Compute threads: ${SMALL_COMPUTE_THREADS[*]}"
echo "I/O threads: ${SMALL_IO_THREADS[*]}"
echo "Total experiments: 3 × 7 × 3 = 63"
echo ""

for io_threads in "${SMALL_IO_THREADS[@]}"; do
    echo "=== I/O Threads: $io_threads ==="
    
    for memory in "${SMALL_MEMORY_SIZES[@]}"; do
        for compute_threads in "${SMALL_COMPUTE_THREADS[@]}"; do
            EXPERIMENT_COUNT=$((EXPERIMENT_COUNT + 1))
            run_experiment $memory $compute_threads $io_threads $SMALL_EXPONENT $EXPERIMENT_COUNT
        done
    done
done

# Run large workload experiments (K=32): 7 experiments
echo "=== LARGE WORKLOAD (K=32) ==="
echo "Memory sizes: ${LARGE_MEMORY_SIZES[*]}"
echo "Compute threads: ${LARGE_COMPUTE_THREADS[*]}"
echo "I/O threads: ${LARGE_IO_THREADS[*]}"
echo ""

for memory in "${LARGE_MEMORY_SIZES[@]}"; do
    for compute_threads in "${LARGE_COMPUTE_THREADS[@]}"; do
        for io_threads in "${LARGE_IO_THREADS[@]}"; do
            EXPERIMENT_COUNT=$((EXPERIMENT_COUNT + 1))
            run_experiment $memory $compute_threads $io_threads $LARGE_EXPONENT $EXPERIMENT_COUNT
            
            # Clean up ALL temporary files after each LARGE experiment to save space
            rm -f results/*.dat
        done
    done
done

echo "All experiments completed!"
echo "Results saved to: $RESULTS_FILE"

# Generate summary statistics
echo ""
echo "Generating summary statistics..."

# Create summary file
SUMMARY_FILE="results/summary.txt"
echo "CS553 Homework 4 - Benchmark Summary (Revision 2)" > $SUMMARY_FILE
echo "Generated on: $(date)" >> $SUMMARY_FILE
echo "================================================" >> $SUMMARY_FILE
echo "" >> $SUMMARY_FILE

# Find best and worst configurations
echo "Best configurations by metric:" >> $SUMMARY_FILE
echo "" >> $SUMMARY_FILE

# Sort by hash throughput
echo "Top 5 by Hash Throughput (MH/s):" >> $SUMMARY_FILE
grep "Hash:" $RESULTS_FILE | sort -k6 -nr | head -5 >> $SUMMARY_FILE
echo "" >> $SUMMARY_FILE

# Sort by I/O throughput
echo "Top 5 by I/O Throughput (MB/s):" >> $SUMMARY_FILE
grep "I/O:" $RESULTS_FILE | sort -k8 -nr | head -5 >> $SUMMARY_FILE
echo "" >> $SUMMARY_FILE

# Sort by total time (fastest)
echo "Top 5 by Total Time (fastest):" >> $SUMMARY_FILE
grep "Time:" $RESULTS_FILE | sort -k10 -n | head -5 >> $SUMMARY_FILE
echo "" >> $SUMMARY_FILE

echo "Summary saved to: $SUMMARY_FILE"
echo ""
echo "Benchmark completed successfully!"
echo "Check results/ directory for detailed output files."
echo ""
echo "Next steps:"
echo "1. Run 'python3 plot_results.py results/benchmark_results.txt' to generate plots"
echo "2. Analyze results and identify best/worst configurations"
echo "3. Update hw4-report.md with findings"