#ifndef TYPES_HPP
#define TYPES_HPP

#include <cstdint>
#include <vector>

constexpr int INVALID_BLOCK = -1;
constexpr int NO_FILE = -1;
constexpr long long POINTER_SIZE_BYTES = 4; // 4 bytes por puntero de bloque

enum class AllocationType {
    CONTIGUOUS = 1,
    LINKED = 2,
    INDEXED = 3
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
    int next_block = INVALID_BLOCK; // Usado en asignacion enlazada (o encadenamiento de indices)
};

struct FileRecord {
    int id = NO_FILE;
    long long size_bytes = 0;
    int start_block = INVALID_BLOCK;     // Contigua: inicio | Enlazada: primer bloque | Indexada: bloque indice raiz
    int contiguous_length = 0;           // Solo para asignacion contigua
    std::vector<int> data_blocks;        // Seguimiento de bloques de datos asignados
    std::vector<int> index_blocks;       // Seguimiento de bloques indice (solo en indexada)
};

struct AccessResult {
    bool success = false;
    int file_id = NO_FILE;
    long long logical_byte = 0;
    int logical_block = 0;
    int physical_block = INVALID_BLOCK;
    int accesses = 0;
};

#endif // TYPES_HPP