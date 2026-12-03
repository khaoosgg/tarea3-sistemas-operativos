#include "disk.hpp"
#include <iomanip>
#include <iostream>

Disk::Disk(const SimulationConfig& config)
    : config_(config),
      block_size_bytes_(config.block_size_kb * 1024LL),
      total_blocks_(static_cast<int>((config.disk_size_mb * 1024LL) / config.block_size_kb)),
      free_blocks_(total_blocks_),
      next_file_id_(1),
      blocks_(static_cast<std::size_t>(total_blocks_)) {}

int Disk::getTotalBlocks() const {
    return total_blocks_;
}

int Disk::getFreeBlocks() const {
    return free_blocks_;
}

int Disk::getOccupiedBlocks() const {
    return total_blocks_ - free_blocks_;
}

long long Disk::getBlockSizeBytes() const {
    return block_size_bytes_;
}

double Disk::getUtilizationPercent() const {
    if (total_blocks_ == 0) return 0.0;
    return (static_cast<double>(getOccupiedBlocks()) / static_cast<double>(total_blocks_)) * 100.0;
}

AllocationType Disk::getMechanism() const {
    return config_.mechanism;
}

void Disk::printSummary() const {
    std::cout << "\n=== Configuracion del Disco ===\n";
    std::cout << "Tamano total del disco : " << config_.disk_size_mb << " MB ("
              << (config_.disk_size_mb * 1024LL) << " KB)\n";
    std::cout << "Tamano de bloque       : " << config_.block_size_kb << " KB ("
              << block_size_bytes_ << " bytes)\n";
    std::cout << "Total de bloques       : " << total_blocks_ << "\n";
    std::cout << "Bloques libres         : " << free_blocks_ << "\n";
    std::cout << "Rango de archivos      : [" << config_.min_file_kb
              << " KB, " << config_.max_file_kb << " KB]\n";
    std::cout << "Mecanismo              : ";
    switch (config_.mechanism) {
        case AllocationType::CONTIGUOUS: std::cout << "Contigua\n"; break;
        case AllocationType::LINKED:     std::cout << "Enlazada\n"; break;
        case AllocationType::INDEXED:    std::cout << "Indexada\n"; break;
    }
    std::cout << "===============================\n";
}