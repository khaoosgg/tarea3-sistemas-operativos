#ifndef TYPES_HPP
#define TYPES_HPP

#include <cstdint>
#include <vector>

constexpr int INVALID_BLOCK = -1;
constexpr int NO_FILE = -1;
constexpr long long POINTER_SIZE_BYTES = 4; 

enum class AllocationType {
    CONTIGUOUS = 1,
    LINKED = 2,
    INDEXED = 3
};

enum class FailReason {
    NONE,
    NO_SPACE,
    EXTERNAL_FRAGMENTATION
};

struct SimulationConfig {
    long long disk_size_mb = 0;
    long long block_size_kb = 0;
    AllocationType mechanism = AllocationType::CONTIGUOUS;
    long long min_file_kb = 0;
    long long max_file_kb = 0;
};

struct Block {
    bool occupied = false;
    int file_id = NO_FILE;
    bool is_index_block = false;
    int next_block = INVALID_BLOCK; 
    std::vector<int> index_entries; 
};

struct FileRecord {
    int id = NO_FILE;
    long long size_bytes = 0;
    int start_block = INVALID_BLOCK; 
    int contiguous_length = 0;      
    std::vector<int> data_blocks;    
    std::vector<int> index_blocks;   
};

struct CreateResult {
    bool success = false;
    int file_id = NO_FILE;
    long long size_bytes = 0;
    int data_blocks = 0;
    int index_blocks = 0;
    int start_block = INVALID_BLOCK;
    FailReason fail_reason = FailReason::NONE;
};

struct DeleteResult {
    bool success = false;
    int file_id = NO_FILE;
    int freed_blocks = 0;
};

struct SpaceStats {
    long long allocated_bytes = 0;     
    long long data_bytes = 0;          
    long long overhead_bytes = 0;      
    long long internal_frag_bytes = 0; 
};

struct AccessResult {
    bool success = false;
    int file_id = NO_FILE;
    long long logical_byte = 0;
    int logical_block = 0;
    int physical_block = INVALID_BLOCK;
    long long offset_in_block = 0;  
    long long physical_byte = 0;    
    int accesses = 0;
    std::vector<int> path;          
};

#endif 