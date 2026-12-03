#ifndef DISK_HPP
#define DISK_HPP

#include "types.hpp"
#include <cstddef>
#include <string>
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
    double getFreeSpaceDispersionPercent() const;
    int getFreeHoleCount() const;
    SpaceStats getSpaceStats() const;
    double getTheoreticalAverageAccesses() const;
    AllocationType getMechanism() const;

    std::size_t getActiveFileCount() const;
    const std::vector<FileRecord>& getActiveFiles() const;

    void printSummary() const;
    void printDiskMap() const;
    std::string describeFileBlocks(int file_id) const;
    static char fileSymbol(int file_id);

private:
    CreateResult allocateContiguous(long long size_bytes);
    CreateResult allocateLinked(long long size_bytes);
    CreateResult allocateIndexed(long long size_bytes);

    long long accessCostSum(const FileRecord& file) const;
    int findContiguousHole(int blocks_needed) const;
    std::vector<int> findFreeBlocks(int count) const;

    SimulationConfig config_;
    long long block_size_bytes_;
    int total_blocks_;
    int free_blocks_;
    int next_file_id_;

    // Acumulado del costo de localizar cada bloque de cada archivo creado
    long long access_cost_sum_;
    long long access_blocks_counted_;

    std::vector<Block> blocks_;
    std::vector<FileRecord> files_;
};

#endif // DISK_HPP