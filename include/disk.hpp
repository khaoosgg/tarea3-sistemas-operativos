#ifndef DISK_HPP
#define DISK_HPP

#include "types.hpp"
#include <cstddef>
#include <vector>

class Disk {
public:
    explicit Disk(const SimulationConfig& config);

    CreateResult createFile(long long size_bytes);
    DeleteResult deleteFile(int file_id);
    AccessResult accessFile(int file_id, long long logical_byte) const;

    int getTotalBlocks() const;
    int getFreeBlocks() const;
    int getOccupiedBlocks() const;
    long long getBlockSizeBytes() const;
    double getUtilizationPercent() const;
    int getLargestFreeContiguousRun() const;
    double getExternalFragmentationPercent() const;
    AllocationType getMechanism() const;

    std::size_t getActiveFileCount() const;
    const std::vector<FileRecord>& getActiveFiles() const;

    void printSummary() const;

private:
    CreateResult allocateContiguous(long long size_bytes);
    CreateResult allocateLinked(long long size_bytes);
    CreateResult allocateIndexed(long long size_bytes);

    int findContiguousHole(int blocks_needed) const;
    std::vector<int> findFreeBlocks(int count) const;

    SimulationConfig config_;
    long long block_size_bytes_;
    int total_blocks_;
    int free_blocks_;
    int next_file_id_;

    std::vector<Block> blocks_;
    std::vector<FileRecord> files_;
};

#endif // DISK_HPP