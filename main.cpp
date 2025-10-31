/*
 * Memory & Storage Benchmarking - Main Implementation
 * 
 * Author: Likitha Shankar
 * 
 * This program implements a high-performance memory and storage benchmarking system
 * that generates sorted BLAKE3 hashes and writes them to disk. The benchmark explores
 * the performance characteristics of different memory configurations, threading levels,
 * and I/O patterns.
 * 
 * Features:
 * - Multi-threaded BLAKE3 hash generation (pthread or OpenMP)
 * - External merge sort for large datasets that don't fit in memory
 * - Configurable memory limits and batching
 * - Parallel I/O operations
 * - Optional compression (truncates leading hash bytes)
 * - Built-in verification and search functionality
 * 
 * Usage:
 *   ./vaultx -t <threads> -i <iothreads> -k <exponent> -m <memory_mb> -g <tempfile> -f <outputfile>
 * 
 * Example:
 *   ./vaultx -t 8 -i 1 -k 26 -m 128 -g temp.dat -f output.dat -d true
 * 
 * Command Line Arguments:
 *   -t, --threads: Number of compute threads (default: 1)
 *   -i, --iothreads: Number of I/O threads (default: 1)
 *   -k, --exponent: Exponent k for 2^K iterations (default: 26)
 *   -m, --memory: Memory size in MB (default: 1)
 *   -c, --compression: Discard N leading hash bytes (default: 0)
 *   -g, --tempfile: Temporary file name (default: temp.dat)
 *   -f, --file: Final output file name (default: output.dat)
 *   -p, --print: Print N records
 *   -s, --search: Search N records
 *   -q, --difficulty: Search difficulty in bytes (default: 4)
 *   -v, --verify: Verify sorted order
 *   -d, --debug: Enable debug output (default: false)
 *   -h, --help: Display help message
 */

#include <iostream>
#include <vector>
#include <array>
#include <thread>
#include <mutex>
#include <queue>
#include <condition_variable>
#include <chrono>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <atomic>
#include <future>
#include <iomanip>
#include <sstream>
#include <random>

// OpenMP support
#ifdef _OPENMP
#include <omp.h>
#endif

// BLAKE3 includes
extern "C" {
#include "blake3.h"
}

// Constants (can be overridden at compile time via -D flags)
#ifndef NONCE_SIZE
#define NONCE_SIZE 6
#endif
#ifndef HASH_SIZE
#define HASH_SIZE 10
#endif
#define RECORD_SIZE (HASH_SIZE + NONCE_SIZE)

// Record structure
typedef struct {
    uint8_t hash[HASH_SIZE];
    uint8_t nonce[NONCE_SIZE];
    uint32_t bucket_index;  // For sorting
} Record;

// Global variables for configuration
struct Config {
    std::string approach = "for";  // Parallelization mode: "task" or "for"
    int num_threads = 1;           // Hashing threads
    int num_iothreads = 1;         // I/O threads
    int compression = 0;            // Compression: hash bytes to discard (leading bytes)
    int effective_hash_size = HASH_SIZE; // Effective hash size on disk after compression
    int exponent = 26;             // Exponent k for 2^K iterations
    int memory_mb = 1;             // Memory size in MB
    std::string tempfile = "temp.dat";     // Temporary file (intermediate output)
    std::string output_file = "output.dat"; // Final output file
    bool print_mode = false;
    bool search_mode = false;
    int difficulty = 4;
    bool verify_mode = false;
    bool debug_mode = false;
    int print_count = 0;
    int search_count = 0;
    int batch_size = 1024;         // Batch size
    
    // Helper to get on-disk record size
    size_t on_disk_record_size() const {
        return static_cast<size_t>(effective_hash_size + NONCE_SIZE);
    }
} config;

// Performance counters
std::atomic<uint64_t> records_generated{0};
std::atomic<uint64_t> bytes_written{0};
std::chrono::high_resolution_clock::time_point start_time;

// Thread-safe progress reporting
std::mutex progress_mutex;
std::mutex io_mutex;

// I/O thread pool for parallel file operations
void parallel_file_write(const std::vector<Record>& records, const std::string& filename, int num_threads) {
    // Ensure directory exists
    size_t last_slash = filename.find_last_of("/");
    if (last_slash != std::string::npos) {
        std::string dir = filename.substr(0, last_slash);
        if (system(("mkdir -p " + dir).c_str()) != 0) {
            std::cerr << "Error: Failed to create directory " << dir << std::endl;
            exit(1);
        }
    }
    
    if (num_threads <= 1) {
        // Single-threaded write with compression support
        std::ofstream file(filename, std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Error: Failed to open file " << filename << std::endl;
            exit(1);
        }
        
        size_t rec_size = config.on_disk_record_size();
        std::vector<uint8_t> buffer;
        buffer.resize(records.size() * rec_size);
        
        size_t offset = 0;
        for (const auto& rec : records) {
            // Write only the last effective_hash_size bytes of hash
            std::memcpy(&buffer[offset], rec.hash + (HASH_SIZE - config.effective_hash_size), config.effective_hash_size);
            offset += config.effective_hash_size;
            std::memcpy(&buffer[offset], rec.nonce, NONCE_SIZE);
            offset += NONCE_SIZE;
        }
        
        file.write(reinterpret_cast<const char*>(buffer.data()), buffer.size());
        if (file.fail()) {
            std::cerr << "Error: Failed to write to file " << filename << std::endl;
            exit(1);
        }
        file.close();
        {
            std::lock_guard<std::mutex> lock(io_mutex);
            bytes_written += records.size() * rec_size;
        }
        return;
    }
    
    // Multi-threaded write
    std::vector<std::thread> io_threads;
    std::vector<std::ofstream> files(num_threads);
    
    // Open files for each thread
    for (int i = 0; i < num_threads; i++) {
        std::string thread_filename = filename + ".part" + std::to_string(i);
        files[i].open(thread_filename, std::ios::binary);
        if (!files[i].is_open()) {
            std::cerr << "Error: Failed to open thread file " << thread_filename << std::endl;
            return;
        }
    }
    
    // Distribute work among I/O threads
    int records_per_thread = records.size() / num_threads;
    
    for (int i = 0; i < num_threads; i++) {
        int start_idx = i * records_per_thread;
        int end_idx = (i == num_threads - 1) ? records.size() : (i + 1) * records_per_thread;
        
        io_threads.emplace_back([&records, &files, i, start_idx, end_idx]() {
            size_t rec_size = config.on_disk_record_size();
            int count = end_idx - start_idx;
            std::vector<uint8_t> buf(static_cast<size_t>(count) * rec_size);
            
            size_t off = 0;
            for (int idx = start_idx; idx < end_idx; idx++) {
                const Record& r = records[idx];
                std::memcpy(&buf[off], r.hash + (HASH_SIZE - config.effective_hash_size), config.effective_hash_size);
                off += config.effective_hash_size;
                std::memcpy(&buf[off], r.nonce, NONCE_SIZE);
                off += NONCE_SIZE;
            }
            
            files[i].write(reinterpret_cast<const char*>(buf.data()), buf.size());
            if (files[i].fail()) {
                std::cerr << "Error: Failed to write to thread file " << i << std::endl;
            }
        });
    }
    
    // Wait for all I/O threads to complete
    for (auto& thread : io_threads) {
        thread.join();
    }
    
    // Close all files
    for (auto& file : files) {
        file.close();
    }
    
    // Merge partial files into final file
    std::ofstream final_file(filename, std::ios::binary);
    if (!final_file.is_open()) {
        std::cerr << "Error: Failed to open final file " << filename << std::endl;
        // Clean up partial files (fix error handling)
        for (int i = 0; i < num_threads; i++) {
            std::string thread_filename = filename + ".part" + std::to_string(i);
            if (std::remove(thread_filename.c_str()) != 0) {
                // File might not exist, which is okay
            }
        }
        return;
    }
    
    for (int i = 0; i < num_threads; i++) {
        std::string thread_filename = filename + ".part" + std::to_string(i);
        std::ifstream part_file(thread_filename, std::ios::binary);
        
        if (!part_file.is_open()) {
            std::cerr << "Error: Failed to open partial file " << thread_filename << std::endl;
            final_file.close();
            // Clean up remaining partial files (fix error handling)
            for (int j = i; j < num_threads; j++) {
                std::string cleanup_filename = filename + ".part" + std::to_string(j);
                if (std::remove(cleanup_filename.c_str()) != 0) {
                    // File might not exist, which is okay
                }
            }
            return;
        }
        
        final_file << part_file.rdbuf();
        part_file.close();
        if (std::remove(thread_filename.c_str()) != 0) {
            // File might not exist, which is okay
        }
    }
    final_file.close();
    
    {
        std::lock_guard<std::mutex> lock(io_mutex);
        bytes_written += records.size() * config.on_disk_record_size();
    }
}

void print_progress(const std::string& stage, double percentage, double throughput, double io_rate) {
    std::lock_guard<std::mutex> lock(progress_mutex);
    auto now = std::chrono::high_resolution_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time).count() / 1000.0;
    
    std::cout << "[" << std::fixed << std::setprecision(2) << elapsed << "] " 
              << stage << " " << std::setprecision(2) << percentage << "%: " 
              << std::setprecision(2) << throughput << " MH/s : I/O " 
              << std::setprecision(2) << io_rate << " MB/s" << std::endl;
}

// Hash generation function with compression support
// Generate hashes using BLAKE3 with random nonces
void generate_hashes(std::vector<Record>& records, int start_idx, int end_idx) {
    // Initialize hasher and random generator ONCE per function call
    blake3_hasher hasher;
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<uint64_t> dis(0, (1ULL << 48) - 1);
    
    // Use local counter to reduce atomic contention
    uint64_t local_count = 0;
    const uint64_t UPDATE_INTERVAL = 10000; // Update atomic counter every 10k records
    
    for (int i = start_idx; i < end_idx; i++) {
        // Create random 48-bit nonce (fits in 6 bytes)
        uint64_t nonce_value = dis(gen);
        
        // Store nonce in little-endian byte order
        for (int j = 0; j < NONCE_SIZE; j++) {
            records[i].nonce[j] = (nonce_value >> (j * 8)) & 0xFF;
        }
        
        // Compute BLAKE3 hash of the nonce (reuse hasher, reinit each time)
        blake3_hasher_init(&hasher);
        blake3_hasher_update(&hasher, records[i].nonce, NONCE_SIZE);
        blake3_hasher_finalize(&hasher, records[i].hash, HASH_SIZE);
        
        // Compression is handled during writing (only write effective_hash_size bytes)
        // No action needed here - the hash is generated fully and stored in memory
        
        local_count++;
        
        // Batch update atomic counter to reduce contention
        if (local_count >= UPDATE_INTERVAL) {
            records_generated.fetch_add(local_count, std::memory_order_relaxed);
            local_count = 0;
        }
    }
    
    // Add remaining count (if any records generated)
    if (local_count > 0) {
        records_generated.fetch_add(local_count, std::memory_order_relaxed);
    }
}



// Thread pool for hash generation with OpenMP support
void hash_generation_thread_pool(std::vector<Record>& records, int num_threads) {
#ifdef _OPENMP
    // Use OpenMP parallel for - more efficient
    omp_set_num_threads(num_threads);
    
    #pragma omp parallel
    {
        // Thread-local RNG and hasher - initialized ONCE per thread
        unsigned seed = omp_get_thread_num() + std::chrono::high_resolution_clock::now().time_since_epoch().count();
        std::mt19937 gen(seed);
        std::uniform_int_distribution<uint64_t> dis(0, (1ULL << 48) - 1);
        blake3_hasher hasher;  // Create ONCE per thread
        
        #pragma omp for nowait
        for (int i = 0; i < static_cast<int>(records.size()); i++) {
            // Create random 48-bit nonce
            uint64_t nonce_value = dis(gen);
            for (int j = 0; j < NONCE_SIZE; j++) {
                records[i].nonce[j] = (nonce_value >> (j * 8)) & 0xFF;
            }
            
            // Compute BLAKE3 hash (reinit hasher for each hash)
            blake3_hasher_init(&hasher);
            blake3_hasher_update(&hasher, records[i].nonce, NONCE_SIZE);
            blake3_hasher_finalize(&hasher, records[i].hash, HASH_SIZE);
            
            records[i].bucket_index = (records[i].hash[0] << 24) | 
                                      (records[i].hash[1] << 16) | 
                                      (records[i].hash[2] << 8) | 
                                      records[i].hash[3];
        }
    }
#else
    // Fall back to std::thread
    int total_records = records.size();
    int records_per_thread = total_records / num_threads;
    
    std::vector<std::thread> threads;
    
    for (int i = 0; i < num_threads; i++) {
        int start_idx = i * records_per_thread;
        int end_idx = (i == num_threads - 1) ? total_records : (i + 1) * records_per_thread;
        
        threads.emplace_back(generate_hashes, std::ref(records), start_idx, end_idx);
    }
    
    for (auto& thread : threads) {
        thread.join();
    }
#endif
}

// Comparison function for sorting
bool compare_records(const Record& a, const Record& b) {
    return memcmp(a.hash, b.hash, HASH_SIZE) < 0;
}

// Parallel sorting function with OpenMP support
void parallel_sort(std::vector<Record>& records, int num_threads) {
    if (num_threads <= 1 || records.size() < 1000) {
        // Use single-threaded sort for small datasets or single thread
        std::sort(records.begin(), records.end(), compare_records);
        return;
    }
    
#ifdef _OPENMP
    // Use OpenMP if available (better parallel performance)
    omp_set_num_threads(num_threads);
    
    int total_records = static_cast<int>(records.size());
    
    // Sort each chunk in parallel
    #pragma omp parallel
    {
        int num_omp_threads = omp_get_num_threads();
        int thread_id = omp_get_thread_num();
        int chunk_size = (total_records + num_omp_threads - 1) / num_omp_threads;
        size_t start_idx = thread_id * chunk_size;
        size_t end_idx = std::min(start_idx + static_cast<size_t>(chunk_size), records.size());
        
        std::sort(records.begin() + start_idx, records.begin() + end_idx, compare_records);
    }
    
    // Merge sorted chunks sequentially
    // Get actual number of chunks from OpenMP
    int actual_chunks = omp_get_max_threads();
    int chunk_size_for_merge = (total_records + actual_chunks - 1) / actual_chunks;
    
    for (int i = 1; i < actual_chunks; i++) {
        size_t start_idx = 0;
        size_t merge_point = i * chunk_size_for_merge;
        size_t end_idx = std::min(start_idx + static_cast<size_t>((i + 1) * chunk_size_for_merge), records.size());
        
        std::inplace_merge(records.begin() + start_idx,
                          records.begin() + merge_point,
                          records.begin() + end_idx,
                          compare_records);
    }
#else
    // Fall back to std::thread
    size_t chunk_size = records.size() / num_threads;
    std::vector<std::thread> sort_threads;
    
    for (int i = 0; i < num_threads; i++) {
        size_t start_idx = i * chunk_size;
        size_t end_idx = (i == num_threads - 1) ? records.size() : (i + 1) * chunk_size;
        
        sort_threads.emplace_back([&records, start_idx, end_idx]() {
            std::sort(records.begin() + start_idx, records.begin() + end_idx, compare_records);
        });
    }
    
    for (auto& thread : sort_threads) {
        thread.join();
    }
    
    // Merge sorted chunks using std::inplace_merge
    for (int i = 1; i < num_threads; i++) {
        size_t start_idx = 0;
        size_t end_idx = (i + 1) * chunk_size;
        if (end_idx > records.size()) end_idx = records.size();
        
        std::inplace_merge(records.begin() + start_idx, 
                          records.begin() + (i * chunk_size), 
                          records.begin() + end_idx, 
                          compare_records);
    }
#endif
}




// Verification function
bool verify_sorted_file(const std::string& filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "Error: Could not open file " << filename << std::endl;
        return false;
    }
    
    // Get file size
    file.seekg(0, std::ios::end);
    uint64_t file_size = file.tellg();
    file.seekg(0, std::ios::beg);
    
    std::cout << "verifying sorted order by bucketIndex of final stored file..." << std::endl;
    std::cout << "Size of '" << filename << "' is " << file_size << " bytes." << std::endl;
    
    std::vector<uint8_t> prev_hash(config.effective_hash_size);
    std::vector<uint8_t> cur_hash(config.effective_hash_size);
    std::array<uint8_t, NONCE_SIZE> cur_nonce{};
    bool first_record = true;
    uint64_t total_records = 0;
    uint64_t sorted_count = 0;
    uint64_t zero_nonces = 0;
    auto verify_start = std::chrono::high_resolution_clock::now();
    
    const size_t rec_size = config.on_disk_record_size();
    std::vector<uint8_t> rec_buf(rec_size);
    
    while (file.read(reinterpret_cast<char*>(rec_buf.data()), rec_size)) {
        total_records++;
        
        std::memcpy(cur_hash.data(), rec_buf.data(), config.effective_hash_size);
        std::memcpy(cur_nonce.data(), rec_buf.data() + config.effective_hash_size, NONCE_SIZE);
        
        // Check for zero nonces
        bool is_zero_nonce = true;
        for (int i = 0; i < NONCE_SIZE; i++) {
            if (cur_nonce[i] != 0) {
                is_zero_nonce = false;
                break;
            }
        }
        if (is_zero_nonce) {
            zero_nonces++;
        }
        
        if (!first_record) {
            if (std::memcmp(prev_hash.data(), cur_hash.data(), config.effective_hash_size) < 0) {
                sorted_count++;
            }
        } else {
            first_record = false;
            sorted_count++;
        }
        
        // Progress reporting
        static bool reported_25 = false, reported_50 = false, reported_75 = false, reported_100 = false;
        double progress = (double)total_records / (file_size / rec_size) * 100.0;
        
        if (progress >= 25.0 && !reported_25) {
            auto current_time = std::chrono::high_resolution_clock::now();
            auto elapsed_seconds = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - verify_start).count() / 1000.0;
            double io_rate = (total_records * rec_size / 1024.0 / 1024.0) / elapsed_seconds;
            print_progress("Verify", 25.0, 0.0, io_rate);
            reported_25 = true;
        } else if (progress >= 50.0 && !reported_50) {
            auto current_time = std::chrono::high_resolution_clock::now();
            auto elapsed_seconds = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - verify_start).count() / 1000.0;
            double io_rate = (total_records * rec_size / 1024.0 / 1024.0) / elapsed_seconds;
            print_progress("Verify", 50.0, 0.0, io_rate);
            reported_50 = true;
        } else if (progress >= 75.0 && !reported_75) {
            auto current_time = std::chrono::high_resolution_clock::now();
            auto elapsed_seconds = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - verify_start).count() / 1000.0;
            double io_rate = (total_records * rec_size / 1024.0 / 1024.0) / elapsed_seconds;
            print_progress("Verify", 75.0, 0.0, io_rate);
            reported_75 = true;
        } else if (progress >= 100.0 && !reported_100) {
            auto current_time = std::chrono::high_resolution_clock::now();
            auto elapsed_seconds = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - verify_start).count() / 1000.0;
            double io_rate = (total_records * rec_size / 1024.0 / 1024.0) / elapsed_seconds;
            print_progress("Verify", 100.0, 0.0, io_rate);
            reported_100 = true;
        }
        
        prev_hash = cur_hash;
    }
    
    std::cout << "sorted=" << sorted_count << " not_sorted=" << (total_records - sorted_count) 
              << " zero_nonces=" << zero_nonces << " total_records=" << total_records << std::endl;
    
    return sorted_count == total_records;
}

// Print records function
void print_records(const std::string& filename, int count) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "Error: Could not open file " << filename << std::endl;
        return;
    }
    
    Record record;
    int printed = 0;
    uint64_t offset = 0;
    
    while (file.read(reinterpret_cast<char*>(&record), sizeof(Record)) && printed < count) {
        std::cout << "[" << offset << "] ";
        
        // Check if record is blank (all zeros)
        bool is_blank = true;
        for (int i = 0; i < HASH_SIZE; i++) {
            if (record.hash[i] != 0) {
                is_blank = false;
                break;
            }
        }
        
        if (is_blank) {
            std::cout << "BLANK nonce: BLANK" << std::endl;
        } else {
            // Print hash as hex
            for (int i = 0; i < HASH_SIZE; i++) {
                std::cout << std::hex << std::setfill('0') << std::setw(2) 
                          << static_cast<int>(record.hash[i]);
            }
            std::cout << " ";
            
            // Print nonce as decimal (little-endian, matching the writing format)
            uint64_t nonce_value = 0;
            for (int i = 0; i < NONCE_SIZE; i++) {
                nonce_value |= (static_cast<uint64_t>(record.nonce[i]) << (i * 8));
            }
            std::cout << std::dec << nonce_value << std::endl;
        }
        
        printed++;
        offset += sizeof(Record);
    }
}

// Search function
void search_records(const std::string& filename, int count, int difficulty) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "Error: Could not open file " << filename << std::endl;
        return;
    }
    
    // Get file size
    file.seekg(0, std::ios::end);
    uint64_t file_size = file.tellg();
    file.seekg(0, std::ios::beg);
    
    uint64_t num_records = file_size / sizeof(Record);
    
    std::cout << "searches=" << count << " difficulty=" << difficulty << std::endl;
    std::cout << "Parsed k : " << config.exponent << std::endl;
    std::cout << "Nonce Size : " << NONCE_SIZE << std::endl;
    std::cout << "Record Size : " << sizeof(Record) << std::endl;
    std::cout << "Hash Size : " << HASH_SIZE << std::endl;
    std::cout << "On-disk Record Size : " << sizeof(Record) << std::endl;
    std::cout << "Number of Buckets : " << num_records << std::endl;
    std::cout << "Number of Records in Bucket : " << 1 << std::endl;
    std::cout << "Number of Hashes : " << num_records << std::endl;
    std::cout << "File Size to be read (bytes) : " << file_size << std::endl;
    std::cout << "File Size to be read (GB) : " << std::fixed << std::setprecision(6) 
              << file_size / (1024.0 * 1024.0 * 1024.0) << std::endl;
    std::cout << "Actual file size on disk : " << file_size << " bytes" << std::endl;
    
    // Random number generator for search patterns
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<uint64_t> dis(0, num_records - 1);
    
    int found_queries = 0;
    int total_matches = 0;
    int notfound = 0;
    int total_seeks = 0;
    int total_comps = 0;
    auto search_start = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < count; i++) {
        // Generate random search query based on difficulty
        uint8_t search_pattern[HASH_SIZE];
        std::uniform_int_distribution<uint8_t> byte_dis(0, 255);
        
        // Generate random bytes for first 'difficulty' bytes
        for (int j = 0; j < difficulty; j++) {
            search_pattern[j] = byte_dis(gen);
        }
        
        // Fill rest with zeros to ensure prefix-only matching
        for (int j = difficulty; j < HASH_SIZE; j++) {
            search_pattern[j] = 0;
        }
        
        // Print search pattern (first difficulty bytes)
        std::cout << "[" << i << "] ";
        for (int j = 0; j < difficulty; j++) {
            std::cout << std::hex << std::setfill('0') << std::setw(2) 
                      << static_cast<int>(search_pattern[j]);
        }
        
        // Binary search for prefix matches
        auto search_start_time = std::chrono::high_resolution_clock::now();
        uint64_t left = 0, right = num_records - 1;
        uint64_t first_match_pos = num_records;
        int seeks = 0;
        int comps = 0;
        int matches_in_query = 0;
        
        // Binary search to find FIRST position where prefix matches
        while (left <= right) {
            seeks++;
            uint64_t mid = left + (right - left) / 2;
            
            file.seekg(mid * sizeof(Record), std::ios::beg);
            Record record;
            if (!file.read(reinterpret_cast<char*>(&record), sizeof(Record))) {
                break;
            }
            
            comps++;
            int cmp = memcmp(search_pattern, record.hash, difficulty);
            
            if (cmp == 0) {
                first_match_pos = mid;
                right = mid - 1;  // Continue searching left
            } else if (cmp < 0) {
                right = mid - 1;
            } else {
                left = mid + 1;
            }
        }
        
        // Count all records matching this prefix
        if (first_match_pos < num_records) {
            file.seekg(first_match_pos * sizeof(Record), std::ios::beg);
            uint64_t current_pos = first_match_pos;
            
            while (current_pos < num_records) {
                Record record;
                if (!file.read(reinterpret_cast<char*>(&record), sizeof(Record))) {
                    break;
                }
                
                // Check if prefix still matches
                if (memcmp(search_pattern, record.hash, difficulty) != 0) {
                    break;
                }
                
                matches_in_query++;
                
                // Print match
                std::cout << " MATCH ";
                for (int j = 0; j < HASH_SIZE; j++) {
                    std::cout << std::hex << std::setfill('0') << std::setw(2) 
                              << static_cast<int>(record.hash[j]);
                }
                std::cout << " ";
                
                // Print nonce as decimal
                uint64_t record_nonce = 0;
                for (int j = 0; j < NONCE_SIZE; j++) {
                    record_nonce |= (static_cast<uint64_t>(record.nonce[j]) << (j * 8));
                }
                std::cout << std::dec << record_nonce;
                
                // Print timing only for first match
                if (matches_in_query == 1) {
                    auto match_time = std::chrono::high_resolution_clock::now();
                    auto match_duration = std::chrono::duration_cast<std::chrono::microseconds>(match_time - search_start_time).count() / 1000.0;
                    std::cout << " time=" << std::fixed << std::setprecision(3) << match_duration 
                              << " ms comps=" << comps;
                }
                std::cout << std::endl;
                
                current_pos++;
            }
            
            found_queries++;
            total_matches += matches_in_query;
        } else {
            notfound++;
            auto search_end_time = std::chrono::high_resolution_clock::now();
            auto search_duration = std::chrono::duration_cast<std::chrono::microseconds>(search_end_time - search_start_time).count() / 1000.0;
            std::cout << " NOTFOUND time=" << std::fixed << std::setprecision(3) << search_duration 
                      << " ms comps=" << comps << std::endl;
        }
        
        total_seeks += seeks;
        total_comps += comps;
    }
    
    auto search_end = std::chrono::high_resolution_clock::now();
    auto total_time = std::chrono::duration_cast<std::chrono::microseconds>(search_end - search_start).count() / 1000.0;
    
    std::cout << std::dec;  // Reset to decimal format before printing summary
    std::cout << "Search Summary: requested=" << count << " performed=" << count 
              << " found_queries=" << found_queries << " total_matches=" << total_matches 
              << " notfound=" << notfound << std::endl;
    std::cout << "total_time=" << std::fixed << std::setprecision(6) << total_time / 1000.0 
              << " s avg_ms=" << std::fixed << std::setprecision(3) << total_time / count 
              << " ms searches/sec=" << std::fixed << std::setprecision(3) 
              << (count * 1000.0) / total_time << std::endl;
    std::cout << "total_seeks=" << total_seeks << " avg_seeks_per_search=" 
              << std::fixed << std::setprecision(3) << static_cast<double>(total_seeks) / count 
              << " total_comps=" << total_comps << " avg_comps_per_search=" 
              << std::fixed << std::setprecision(3) << static_cast<double>(total_comps) / count 
              << " avg_matches_per_found=" << std::fixed << std::setprecision(3) 
              << (found_queries > 0 ? static_cast<double>(total_matches) / found_queries : 0.0) << std::endl;
}

// Parse command line arguments
void parse_arguments(int argc, char* argv[]) {
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        
        if (arg == "-a" || arg == "--approach") {
            if (i + 1 < argc) {
                config.approach = argv[++i];
            }
        } else if (arg == "-t" || arg == "--threads") {
            if (i + 1 < argc) {
                int threads = std::stoi(argv[++i]);
                if (threads <= 0) {
                    std::cerr << "Error: Number of threads must be positive" << std::endl;
                    exit(1);
                }
                config.num_threads = threads;
            }
        } else if (arg == "-i" || arg == "--iothreads") {
            if (i + 1 < argc) {
                int iothreads = std::stoi(argv[++i]);
                if (iothreads <= 0) {
                    std::cerr << "Error: Number of I/O threads must be positive" << std::endl;
                    exit(1);
                }
                config.num_iothreads = iothreads;
            }
        } else if (arg == "-c" || arg == "--compression") {
            if (i + 1 < argc) {
                int compression = std::stoi(argv[++i]);
                if (compression < 0 || compression >= HASH_SIZE) {
                    std::cerr << "Error: Compression must be between 0 and " << (HASH_SIZE-1) << std::endl;
                    exit(1);
                }
                config.compression = compression;
                config.effective_hash_size = HASH_SIZE - config.compression;
            }
        } else if (arg == "-k" || arg == "--exponent") {
            if (i + 1 < argc) {
                int exponent = std::stoi(argv[++i]);
                if (exponent < 0 || exponent > 32) {
                    std::cerr << "Error: Exponent must be between 0 and 32" << std::endl;
                    exit(1);
                }
                config.exponent = exponent;
            }
        } else if (arg == "-m" || arg == "--memory") {
            if (i + 1 < argc) {
                int memory = std::stoi(argv[++i]);
                if (memory <= 0) {
                    std::cerr << "Error: Memory size must be positive" << std::endl;
                    exit(1);
                }
                config.memory_mb = memory;
            }
        } else if (arg == "-f" || arg == "--file") {
            if (i + 1 < argc) {
                config.output_file = argv[++i];
            }
        } else if (arg == "-g" || arg == "--file_final") {
            if (i + 1 < argc) {
                config.tempfile = argv[++i];
            }
        } else if (arg == "-b" || arg == "--batch-size") {
            if (i + 1 < argc) {
                config.batch_size = std::stoi(argv[++i]);
            }
        } else if (arg == "-p" || arg == "--print") {
            config.print_mode = true;
            if (i + 1 < argc) {
                config.print_count = std::stoi(argv[++i]);
            }
        } else if (arg == "-s" || arg == "--search") {
            config.search_mode = true;
            if (i + 1 < argc) {
                config.search_count = std::stoi(argv[++i]);
            }
        } else if (arg == "-q" || arg == "--difficulty") {
            if (i + 1 < argc) {
                config.difficulty = std::stoi(argv[++i]);
            }
        } else if (arg == "-v" || arg == "--verify") {
            config.verify_mode = true;
        } else if (arg == "-d" || arg == "--debug") {
            if (i + 1 < argc) {
                std::string debug_value = argv[++i];
                config.debug_mode = (debug_value == "true" || debug_value == "1");
            } else {
                config.debug_mode = true;
            }
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: ./vaultx [OPTIONS]\n";
            std::cout << "Options:\n";
            std::cout << "-a, --approach [task|for]\tParallelization mode (default: for)\n";
            std::cout << "-t, --threads NUM\t\tHashing threads (default: all cores)\n";
            std::cout << "-i, --iothreads NUM\t\tNumber of I/O threads to use (default: 1)\n";
            std::cout << "-c, --compression NUM\t\tCompression: number of hash bytes to discard from the\n";
            std::cout << "\t\t\t\tend (0..HASH_SIZE)\n";
            std::cout << "-k, --exponent NUM\t\tExponent k for 2^K iterations (default: 26)\n";
            std::cout << "-m, --memory NUM\t\t\tMemory size in MB (default: 1)\n";
            std::cout << "-f, --file NAME\t\t\tFinal output file (moved/renamed to at end)\n";
            std::cout << "-g, --file_final NAME\t\tTemporary file (intermediate output)\n";
            std::cout << "-d, --debug [true|false]\t\tEnable per-search debug prints (default: false)\n";
            std::cout << "-b, --batch-size NUM\t\tBatch size (default: 1024)\n";
            std::cout << "-p, --print NUM\t\t\tPrint NUM records and exit\n";
            std::cout << "-s, --search\t\t\tEnable search of specified number of records\n";
            std::cout << "-q, --difficulty\t\t\tSet difficulty for search in bytes\n";
            std::cout << "-h, --help\t\t\tDisplay this help message\n";
            std::cout << "Example:\n";
            std::cout << "./vaultx -t 24 -i 1 -m 1024 -k 26 -g memo.t -f memo.x -d true\n";
            exit(0);
        }
    }
}

int main(int argc, char* argv[]) {
    parse_arguments(argc, argv);
    
    if (config.print_mode) {
        print_records(config.output_file, config.print_count);
        return 0;
    }
    
    if (config.search_mode) {
        search_records(config.output_file, config.search_count, config.difficulty);
        return 0;
    }
    
    if (config.verify_mode) {
        verify_sorted_file(config.output_file);
        return 0;
    }
    
    // Calculate number of records to generate with overflow protection
    if (config.exponent > 32) {
        std::cerr << "Error: Exponent too large, maximum supported is 32" << std::endl;
        return 1;
    }
    uint64_t num_records = 1ULL << config.exponent;
    uint64_t memory_bytes = config.memory_mb * 1024ULL * 1024ULL;
    uint64_t records_in_memory = memory_bytes / sizeof(Record);
    
    // Safety: Cap at 2 billion records to avoid vector allocation issues
    const uint64_t MAX_RECORDS_PER_BATCH = 2000000000ULL;
    if (records_in_memory > MAX_RECORDS_PER_BATCH) {
        records_in_memory = MAX_RECORDS_PER_BATCH;
    }
    
    if (records_in_memory > num_records) {
        records_in_memory = num_records;
    }
    
    // Ensure we have at least 1 record per batch to avoid infinite loop
    if (records_in_memory == 0) {
        records_in_memory = 1;
    }
    
    if (config.debug_mode) {
        std::cout << "Selected Approach : " << config.approach << std::endl;
        std::cout << "Number of Threads : " << config.num_threads << std::endl;
        std::cout << "Exponent K : " << config.exponent << std::endl;
        std::cout << "File Size (GB) : " << std::fixed << std::setprecision(2) 
                  << (num_records * sizeof(Record)) / (1024.0 * 1024.0 * 1024.0) << std::endl;
        std::cout << "File Size (bytes) : " << (num_records * sizeof(Record)) << std::endl;
        std::cout << "Memory Size (MB) : " << config.memory_mb << std::endl;
        std::cout << "Memory Size (bytes) : " << memory_bytes << std::endl;
        std::cout << "Number of Hashes (RAM) : " << records_in_memory << std::endl;
        std::cout << "Number of Hashes (Disk) : " << num_records << std::endl;
        std::cout << "Size of HASH : " << HASH_SIZE << std::endl;
        std::cout << "Size of NONCE : " << NONCE_SIZE << std::endl;
        std::cout << "Size of MemoRecord : " << sizeof(Record) << std::endl;
        std::cout << "Rounds : " << ((num_records + records_in_memory - 1) / records_in_memory) << std::endl;
        std::cout << "Number of Buckets : " << records_in_memory << std::endl;
        std::cout << "Number of Records in Bucket : " << (num_records / records_in_memory) << std::endl;
        std::cout << "BATCH_SIZE : " << config.batch_size << std::endl;
        std::cout << "Temporary File : " << config.tempfile << std::endl;
        std::cout << "Final Output File : " << config.output_file << std::endl;
    }
    
    start_time = std::chrono::high_resolution_clock::now();
    
    // Create results directory if it doesn't exist
    system("mkdir -p results");
    
    // Clean up any leftover batch files from previous runs
    system("rm -f results/batch_*.dat");
    
    // Reset global counter for progress tracking
    records_generated.store(0, std::memory_order_relaxed);
    
    // Generate records in batches
    std::vector<Record> records;
    records.reserve(records_in_memory); // Pre-allocate to avoid reallocation
    uint64_t records_generated_total = 0;
    
    // First, generate all records and write to temporary file
    std::ofstream temp_file(config.tempfile, std::ios::binary);
    
    while (records_generated_total < num_records) {
        uint64_t batch_start = records_generated_total;
        uint64_t batch_size = std::min(records_in_memory, num_records - records_generated_total);
        records.resize(batch_size); // Safe now with reserve
        
        // Reset counter for this batch
        records_generated.store(0, std::memory_order_relaxed);
        
        // Generate hashes
        hash_generation_thread_pool(records, config.num_threads);
        
        // Sort the batch before writing using parallel sorting
        parallel_sort(records, config.num_threads);
        
        // Write to temporary file using I/O threading (fix: use batch start index)
        std::string batch_filename = "results/batch_" + std::to_string(batch_start) + ".dat";
        parallel_file_write(records, batch_filename, config.num_iothreads);
        
        records_generated_total += batch_size;
        
        // Progress reporting for debug mode
        if (config.debug_mode) {
            double progress = (double)records_generated_total / num_records * 100.0;
            auto current_time = std::chrono::high_resolution_clock::now();
            auto elapsed_seconds = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - start_time).count() / 1000.0;
            double throughput = (records_generated_total / 1000000.0) / elapsed_seconds;
            double io_rate = (bytes_written / 1024.0 / 1024.0) / elapsed_seconds;
            
            // Report progress at 25%, 50%, 75%, and 100% (fix: use proper thresholds)
            static bool reported_25 = false, reported_50 = false, reported_75 = false, reported_100 = false;
            
            if (progress >= 25.0 && progress < 50.0 && !reported_25) {
                print_progress("HashGen", 25.0, throughput, io_rate);
                reported_25 = true;
            } else if (progress >= 50.0 && progress < 75.0 && !reported_50) {
                print_progress("HashGen", 50.0, throughput, io_rate);
                reported_50 = true;
            } else if (progress >= 75.0 && progress < 100.0 && !reported_75) {
                print_progress("HashGen", 75.0, throughput, io_rate);
                reported_75 = true;
            } else if (progress >= 100.0 && !reported_100) {
                print_progress("HashGen", 100.0, throughput, io_rate);
                reported_100 = true;
            }
        }
    }
    temp_file.close();
    
    // K-way merge of sorted batch files
    std::vector<std::string> batch_files;
    for (uint64_t i = 0; i < records_generated_total; i += records_in_memory) {
        batch_files.push_back("results/batch_" + std::to_string(i) + ".dat");
    }
    
    // Open all batch files
    std::vector<std::ifstream> batch_inputs;
    for (const auto& batch_file : batch_files) {
        batch_inputs.emplace_back(batch_file, std::ios::binary);
        if (!batch_inputs.back().is_open()) {
            std::cerr << "Error: Failed to open batch file " << batch_file << std::endl;
            return 1;
        }
    }
    
    // K-way merge with buffered writes
    std::ofstream output(config.output_file, std::ios::binary);
    if (!output.is_open()) {
        std::cerr << "Error: Failed to open output file " << config.output_file << std::endl;
        return 1;
    }
    
    std::vector<Record> current_records(batch_files.size());
    std::vector<bool> has_record(batch_files.size(), true);
    
    // Buffer multiple records per batch for better I/O performance
    const size_t READ_BUFFER_SIZE = 8192; // 8KB buffer per batch
    std::vector<char> read_buffers(batch_files.size() * READ_BUFFER_SIZE);
    std::vector<size_t> read_buffer_pos(batch_files.size(), 0);
    std::vector<size_t> read_buffer_size(batch_files.size(), 0);
    
    // Read first batch of records from each file
    for (size_t i = 0; i < batch_files.size(); i++) {
        char* buffer = read_buffers.data() + i * READ_BUFFER_SIZE;
        read_buffer_size[i] = batch_inputs[i].read(buffer, READ_BUFFER_SIZE).gcount();
        if (read_buffer_size[i] >= sizeof(Record)) {
            memcpy(&current_records[i], buffer, sizeof(Record));
            read_buffer_pos[i] = sizeof(Record);
        } else {
            has_record[i] = false;
        }
    }
    
    // Merge records with write buffering
    uint64_t records_written = 0;
    std::vector<char> write_buffer(1024 * 1024); // 1MB buffer for better I/O performance
    size_t buffer_pos = 0;
    
    while (true) {
        size_t min_chunk = SIZE_MAX;
        
        // Sequential search for minimum record (K-way merge with small K doesn't benefit from parallelization)
        for (size_t i = 0; i < batch_files.size(); i++) {
            if (has_record[i]) {
                if (min_chunk == SIZE_MAX || compare_records(current_records[i], current_records[min_chunk])) {
                    min_chunk = i;
                }
            }
        }
        
        if (min_chunk == SIZE_MAX) {
            break;
        }
        
        // Write smallest record to buffer
        memcpy(write_buffer.data() + buffer_pos, &current_records[min_chunk], sizeof(Record));
        buffer_pos += sizeof(Record);
        records_written++;
        
        // Flush buffer when full
        if (buffer_pos >= write_buffer.size()) {
            output.write(write_buffer.data(), buffer_pos);
            buffer_pos = 0;
        }
        
        // Progress reporting for shuffle phase
        if (config.debug_mode) {
            double progress = (double)records_written / num_records * 100.0;
            auto current_time = std::chrono::high_resolution_clock::now();
            auto elapsed_seconds = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - start_time).count() / 1000.0;
            double io_rate = (records_written * sizeof(Record) / 1024.0 / 1024.0) / elapsed_seconds;
            
            // Report progress at 25%, 50%, 75%, and 100% milestones
            static bool shuffle_reported_25 = false, shuffle_reported_50 = false, shuffle_reported_75 = false, shuffle_reported_100 = false;
            
            if (progress >= 25.0 && !shuffle_reported_25) {
                print_progress("Shuffle", 25.0, 0.0, io_rate);
                shuffle_reported_25 = true;
            } else if (progress >= 50.0 && !shuffle_reported_50) {
                print_progress("Shuffle", 50.0, 0.0, io_rate);
                shuffle_reported_50 = true;
            } else if (progress >= 75.0 && !shuffle_reported_75) {
                print_progress("Shuffle", 75.0, 0.0, io_rate);
                shuffle_reported_75 = true;
            } else if (progress >= 100.0 && !shuffle_reported_100) {
                print_progress("Shuffle", 100.0, 0.0, io_rate);
                shuffle_reported_100 = true;
            }
        }
        
        // Read next record from the same batch (use buffered read)
        size_t buf_idx = read_buffer_pos[min_chunk];
        size_t buf_size = read_buffer_size[min_chunk];
        
        if (buf_idx + sizeof(Record) <= buf_size) {
            // Use buffered data
            char* buffer = read_buffers.data() + min_chunk * READ_BUFFER_SIZE;
            memcpy(&current_records[min_chunk], buffer + buf_idx, sizeof(Record));
            read_buffer_pos[min_chunk] += sizeof(Record);
        } else if (buf_idx < buf_size && buf_idx + sizeof(Record) > buf_size) {
            // Partial record - need to handle buffer boundary
            char* buffer = read_buffers.data() + min_chunk * READ_BUFFER_SIZE;
            memcpy(&current_records[min_chunk], buffer + buf_idx, buf_size - buf_idx);
            
            // Refill buffer
            buffer = read_buffers.data() + min_chunk * READ_BUFFER_SIZE;
            read_buffer_size[min_chunk] = batch_inputs[min_chunk].read(buffer, READ_BUFFER_SIZE).gcount();
            
            if (read_buffer_size[min_chunk] >= sizeof(Record) - (buf_size - buf_idx)) {
                memcpy(reinterpret_cast<char*>(&current_records[min_chunk]) + (buf_size - buf_idx), 
                       buffer, sizeof(Record) - (buf_size - buf_idx));
                read_buffer_pos[min_chunk] = sizeof(Record) - (buf_size - buf_idx);
            } else {
                has_record[min_chunk] = false;
            }
        } else {
            // Refill buffer
            char* buffer = read_buffers.data() + min_chunk * READ_BUFFER_SIZE;
            read_buffer_size[min_chunk] = batch_inputs[min_chunk].read(buffer, READ_BUFFER_SIZE).gcount();
            
            if (read_buffer_size[min_chunk] >= sizeof(Record)) {
                memcpy(&current_records[min_chunk], buffer, sizeof(Record));
                read_buffer_pos[min_chunk] = sizeof(Record);
            } else {
                has_record[min_chunk] = false;
            }
        }
    }
    
    // Flush remaining buffer
    if (buffer_pos > 0) {
        output.write(write_buffer.data(), buffer_pos);
    }
    
    // Close all files
    for (auto& batch_input : batch_inputs) {
        batch_input.close();
    }
    output.close();
    
    // Clean up batch files
    for (const auto& batch_file : batch_files) {
        std::remove(batch_file.c_str());
    }
    
    // Clean up temporary file
    if (std::remove(config.tempfile.c_str()) != 0) {
        std::cerr << "Warning: Could not remove temporary file " << config.tempfile << std::endl;
    } else if (config.debug_mode) {
        std::cout << "File '" << config.tempfile << "' removed successfully." << std::endl;
    }
    
    auto end_time = std::chrono::high_resolution_clock::now();
    auto total_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time).count() / 1000.0;
    
    if (config.debug_mode) {
        std::cout << "Total Throughput: " << std::fixed << std::setprecision(2) 
                  << (num_records / 1000000.0) / total_time << " MH/s " 
                  << (bytes_written / 1024.0 / 1024.0) / total_time << " MB/s" << std::endl;
        std::cout << "Total Time: " << std::fixed << std::setprecision(6) << total_time << " seconds" << std::endl;
    } else {
        // Ensure output goes to stdout
        std::cout << "vaultx t" << config.num_threads << " i" << config.num_iothreads 
                  << " m" << config.memory_mb << " k" << config.exponent << " "
                  << std::fixed << std::setprecision(2) << (num_records / 1000000.0) / total_time << " "
                  << std::fixed << std::setprecision(2) << (bytes_written / 1024.0 / 1024.0) / total_time << " "
                  << std::fixed << std::setprecision(6) << total_time;
        std::cout << std::endl;  // Separate endl for better compatibility
        std::cout.flush();  // Ensure output is flushed immediately
    }
    
    return 0;
}
