#ifndef DISK_HPP
#define DISK_HPP

#include "types.hpp"
#include <vector>

class Disk {
public:
    explicit Disk(const SimulationConfig& config);

    int getTotalBlocks() const;
    int getFreeBlocks() const;
    int getOccupiedBlocks() const;
    long long getBlockSizeBytes() const;
    double getUtilizationPercent() const;
    AllocationType getMechanism() const;

    void printSummary() const;

private:
    SimulationConfig config_;
    long long block_size_bytes_;
    int total_blocks_;
    int free_blocks_;
    int next_file_id_;

    std::vector<Block> blocks_;
    std::vector<FileRecord> files_;
};

#endif // DISK_HPP