#include "../include/disk.hpp"
#include <algorithm>
#include <iostream>

namespace {

long long ceilDiv(long long numerator, long long denominator) {
    return (numerator + denominator - 1) / denominator;
}

} // namespace

Disk::Disk(const SimulationConfig& config)
    : config_(config),
      block_size_bytes_(config.block_size_kb * 1024LL),
      total_blocks_(static_cast<int>((config.disk_size_mb * 1024LL) / config.block_size_kb)),
      free_blocks_(total_blocks_),
      next_file_id_(1),
      blocks_(static_cast<std::size_t>(total_blocks_)) {}

CreateResult Disk::createFile(long long size_bytes) {
    if (size_bytes <= 0) {
        return CreateResult{};
    }
    switch (config_.mechanism) {
        case AllocationType::CONTIGUOUS:
            return allocateContiguous(size_bytes);
        case AllocationType::LINKED:
            return allocateLinked(size_bytes);
        case AllocationType::INDEXED:
            return allocateIndexed(size_bytes);
    }
    return CreateResult{};
}

CreateResult Disk::allocateContiguous(long long size_bytes) {
    CreateResult res;
    res.size_bytes = size_bytes;

    int blocks_needed = static_cast<int>(ceilDiv(size_bytes, block_size_bytes_));
    if (blocks_needed > free_blocks_) {
        res.fail_reason = FailReason::NO_SPACE;
        return res;
    }

    int start = findContiguousHole(blocks_needed);
    if (start == INVALID_BLOCK) {
        res.fail_reason = FailReason::EXTERNAL_FRAGMENTATION;
        return res;
    }

    int fid = next_file_id_++;
    FileRecord file;
    file.id = fid;
    file.size_bytes = size_bytes;
    file.start_block = start;
    file.contiguous_length = blocks_needed;
    file.data_blocks.reserve(static_cast<std::size_t>(blocks_needed));

    for (int i = 0; i < blocks_needed; ++i) {
        int b = start + i;
        Block& blk = blocks_[static_cast<std::size_t>(b)];
        blk.occupied = true;
        blk.file_id = fid;
        blk.is_index_block = false;
        blk.next_block = INVALID_BLOCK;
        blk.index_entries.clear();
        file.data_blocks.push_back(b);
    }

    free_blocks_ -= blocks_needed;
    files_.push_back(std::move(file));

    res.success = true;
    res.file_id = fid;
    res.data_blocks = blocks_needed;
    res.index_blocks = 0;
    res.start_block = start;
    return res;
}

CreateResult Disk::allocateLinked(long long size_bytes) {
    CreateResult res;
    res.size_bytes = size_bytes;

    long long usable_bytes = block_size_bytes_ - POINTER_SIZE_BYTES;
    int blocks_needed = static_cast<int>(ceilDiv(size_bytes, usable_bytes));

    if (blocks_needed > free_blocks_) {
        res.fail_reason = FailReason::NO_SPACE;
        return res;
    }

    std::vector<int> chosen = findFreeBlocks(blocks_needed);
    int fid = next_file_id_++;

    FileRecord file;
    file.id = fid;
    file.size_bytes = size_bytes;
    file.start_block = chosen.front();
    file.data_blocks = chosen;

    for (std::size_t i = 0; i < chosen.size(); ++i) {
        int curr = chosen[i];
        int next = (i + 1 < chosen.size()) ? chosen[i + 1] : INVALID_BLOCK;

        Block& blk = blocks_[static_cast<std::size_t>(curr)];
        blk.occupied = true;
        blk.file_id = fid;
        blk.is_index_block = false;
        blk.next_block = next;
        blk.index_entries.clear();
    }

    free_blocks_ -= blocks_needed;
    files_.push_back(std::move(file));

    res.success = true;
    res.file_id = fid;
    res.data_blocks = blocks_needed;
    res.index_blocks = 0;
    res.start_block = chosen.front();
    return res;
}

CreateResult Disk::allocateIndexed(long long size_bytes) {
    CreateResult res;
    res.size_bytes = size_bytes;

    int data_blocks_needed = static_cast<int>(ceilDiv(size_bytes, block_size_bytes_));
    long long max_ptrs_per_block = block_size_bytes_ / POINTER_SIZE_BYTES;

    int index_blocks_needed = 1;
    long long ptrs_per_index = max_ptrs_per_block;

    if (data_blocks_needed > max_ptrs_per_block) {
        // Esquema de indices enlazados: reserva 1 puntero por bloque indice para el siguiente indice
        ptrs_per_index = max_ptrs_per_block - 1;
        index_blocks_needed = static_cast<int>(ceilDiv(data_blocks_needed, ptrs_per_index));
    }

    int total_needed = data_blocks_needed + index_blocks_needed;
    if (total_needed > free_blocks_) {
        res.fail_reason = FailReason::NO_SPACE;
        return res;
    }

    std::vector<int> chosen = findFreeBlocks(total_needed);
    int fid = next_file_id_++;

    FileRecord file;
    file.id = fid;
    file.size_bytes = size_bytes;
    file.index_blocks.assign(chosen.begin(), chosen.begin() + index_blocks_needed);
    file.data_blocks.assign(chosen.begin() + index_blocks_needed, chosen.end());
    file.start_block = file.index_blocks.front();

    // Marcar bloques de datos
    for (int b : file.data_blocks) {
        Block& blk = blocks_[static_cast<std::size_t>(b)];
        blk.occupied = true;
        blk.file_id = fid;
        blk.is_index_block = false;
        blk.next_block = INVALID_BLOCK;
        blk.index_entries.clear();
    }

    // Marcar y llenar bloques indice
    std::size_t data_cursor = 0;
    for (std::size_t i = 0; i < file.index_blocks.size(); ++i) {
        int idx_block = file.index_blocks[i];
        int next_idx = (i + 1 < file.index_blocks.size()) ? file.index_blocks[i + 1] : INVALID_BLOCK;

        Block& blk = blocks_[static_cast<std::size_t>(idx_block)];
        blk.occupied = true;
        blk.file_id = fid;
        blk.is_index_block = true;
        blk.next_block = next_idx;
        blk.index_entries.clear();

        long long count = 0;
        while (count < ptrs_per_index && data_cursor < file.data_blocks.size()) {
            blk.index_entries.push_back(file.data_blocks[data_cursor]);
            ++data_cursor;
            ++count;
        }
    }

    free_blocks_ -= total_needed;
    files_.push_back(std::move(file));

    res.success = true;
    res.file_id = fid;
    res.data_blocks = data_blocks_needed;
    res.index_blocks = index_blocks_needed;
    res.start_block = res.file_id != NO_FILE ? files_.back().start_block : INVALID_BLOCK;
    return res;
}

DeleteResult Disk::deleteFile(int file_id) {
    DeleteResult res;
    res.file_id = file_id;

    auto it = std::find_if(files_.begin(), files_.end(), [file_id](const FileRecord& f) {
        return f.id == file_id;
    });

    if (it == files_.end()) {
        return res;
    }

    int freed = 0;
    auto clearBlock = [this, &freed](int b) {
        Block& blk = blocks_[static_cast<std::size_t>(b)];
        blk.occupied = false;
        blk.file_id = NO_FILE;
        blk.is_index_block = false;
        blk.next_block = INVALID_BLOCK;
        blk.index_entries.clear();
        ++freed;
    };

    for (int b : it->data_blocks) {
        clearBlock(b);
    }
    for (int b : it->index_blocks) {
        clearBlock(b);
    }

    free_blocks_ += freed;
    files_.erase(it);

    res.success = true;
    res.freed_blocks = freed;
    return res;
}

AccessResult Disk::accessFile(int file_id, long long logical_byte) const {
    AccessResult res;
    res.file_id = file_id;
    res.logical_byte = logical_byte;

    auto it = std::find_if(files_.begin(), files_.end(), [file_id](const FileRecord& f) {
        return f.id == file_id;
    });

    if (it == files_.end() || logical_byte < 0 || logical_byte >= it->size_bytes) {
        return res;
    }

    const FileRecord& file = *it;

    switch (config_.mechanism) {
        case AllocationType::CONTIGUOUS: {
            int logical_block = static_cast<int>(logical_byte / block_size_bytes_);
            res.logical_block = logical_block;
            res.physical_block = file.start_block + logical_block;
            res.accesses = 1;
            res.success = true;
            break;
        }
        case AllocationType::LINKED: {
            long long usable_bytes = block_size_bytes_ - POINTER_SIZE_BYTES;
            int logical_block = static_cast<int>(logical_byte / usable_bytes);
            res.logical_block = logical_block;

            int curr = file.start_block;
            int accesses = 1;
            for (int step = 0; step < logical_block && curr != INVALID_BLOCK; ++step) {
                curr = blocks_[static_cast<std::size_t>(curr)].next_block;
                ++accesses;
            }
            if (curr != INVALID_BLOCK) {
                res.physical_block = curr;
                res.accesses = accesses;
                res.success = true;
            }
            break;
        }
        case AllocationType::INDEXED: {
            int logical_block = static_cast<int>(logical_byte / block_size_bytes_);
            res.logical_block = logical_block;

            int curr_idx = file.start_block;
            int remaining = logical_block;
            int accesses = 0;

            while (curr_idx != INVALID_BLOCK) {
                ++accesses; // Lectura del bloque indice
                const Block& idx_blk = blocks_[static_cast<std::size_t>(curr_idx)];
                int entries_count = static_cast<int>(idx_blk.index_entries.size());

                if (remaining < entries_count) {
                    res.physical_block = idx_blk.index_entries[static_cast<std::size_t>(remaining)];
                    ++accesses; // Lectura del bloque de datos
                    res.accesses = accesses;
                    res.success = true;
                    break;
                }

                remaining -= entries_count;
                curr_idx = idx_blk.next_block;
            }
            break;
        }
    }

    return res;
}

int Disk::findContiguousHole(int blocks_needed) const {
    int run = 0;
    int start = 0;

    for (int i = 0; i < total_blocks_; ++i) {
        if (!blocks_[static_cast<std::size_t>(i)].occupied) {
            if (run == 0) {
                start = i;
            }
            ++run;
            if (run == blocks_needed) {
                return start;
            }
        } else {
            run = 0;
        }
    }
    return INVALID_BLOCK;
}

std::vector<int> Disk::findFreeBlocks(int count) const {
    std::vector<int> result;
    result.reserve(static_cast<std::size_t>(count));

    for (int i = 0; i < total_blocks_ && static_cast<int>(result.size()) < count; ++i) {
        if (!blocks_[static_cast<std::size_t>(i)].occupied) {
            result.push_back(i);
        }
    }
    return result;
}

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

int Disk::getLargestFreeContiguousRun() const {
    int best = 0;
    int current = 0;
    for (int i = 0; i < total_blocks_; ++i) {
        if (!blocks_[static_cast<std::size_t>(i)].occupied) {
            ++current;
            if (current > best) {
                best = current;
            }
        } else {
            current = 0;
        }
    }
    return best;
}

double Disk::getExternalFragmentationPercent() const {
    if (config_.mechanism != AllocationType::CONTIGUOUS || free_blocks_ == 0) {
        return 0.0;
    }
    int largest_hole = getLargestFreeContiguousRun();
    return (1.0 - (static_cast<double>(largest_hole) / static_cast<double>(free_blocks_))) * 100.0;
}

AllocationType Disk::getMechanism() const {
    return config_.mechanism;
}

std::size_t Disk::getActiveFileCount() const {
    return files_.size();
}

const std::vector<FileRecord>& Disk::getActiveFiles() const {
    return files_;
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