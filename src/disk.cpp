#include "../include/disk.hpp"
#include <algorithm>
#include <iostream>
#include <iomanip>
#include <sstream>

namespace {

long long ceilDiv(long long numerator, long long denominator) {
    return (numerator + denominator - 1) / denominator;
}

// Convierte una lista de bloques en rangos compactos: {3,4,5,9,10} -> "3-5,9-10".
std::string formatRanges(const std::vector<int>& blocks) {
    constexpr std::size_t MAX_RANGES = 12;
    std::ostringstream out;
    std::size_t ranges = 0;
    std::size_t i = 0;
    while (i < blocks.size()) {
        std::size_t j = i;
        while (j + 1 < blocks.size() && blocks[j + 1] == blocks[j] + 1) {
            ++j;
        }
        if (ranges == MAX_RANGES) {
            out << ",...";
            break;
        }
        if (ranges > 0) {
            out << ",";
        }
        out << blocks[i];
        if (j > i) {
            out << "-" << blocks[j];
        }
        ++ranges;
        i = j + 1;
    }
    return out.str();
}

} // namespace

Disk::Disk(const SimulationConfig& config)
    : config_(config),
      block_size_bytes_(config.block_size_kb * 1024LL),
      total_blocks_(static_cast<int>((config.disk_size_mb * 1024LL) / config.block_size_kb)),
      free_blocks_(total_blocks_),
      next_file_id_(1),
      access_cost_sum_(0),
      access_blocks_counted_(0),
      blocks_(static_cast<std::size_t>(total_blocks_)) {}

CreateResult Disk::createFile(long long size_bytes) {
    if (size_bytes <= 0) {
        return CreateResult{};
    }
    CreateResult res;
    switch (config_.mechanism) {
        case AllocationType::CONTIGUOUS:
            res = allocateContiguous(size_bytes);
            break;
        case AllocationType::LINKED:
            res = allocateLinked(size_bytes);
            break;
        case AllocationType::INDEXED:
            res = allocateIndexed(size_bytes);
            break;
    }

    // Registrar el costo de localizar cada uno de los bloques del archivo recien creado
    if (res.success) {
        const FileRecord& file = files_.back();
        access_cost_sum_ += accessCostSum(file);
        access_blocks_counted_ += static_cast<long long>(file.data_blocks.size());
    }
    return res;
}

// Suma de los accesos necesarios para llegar a CADA bloque logico del archivo:
//  - Contigua: 1 acceso por bloque (direccion = inicio + k).
//  - Enlazada: el bloque k exige recorrer k+1 bloques -> 1 + 2 + ... + n = n(n+1)/2.
//  - Indexada: bloque indice i (0-based) + dato -> (i + 2) accesos por cada entrada de ese indice.
long long Disk::accessCostSum(const FileRecord& file) const {
    const long long n = static_cast<long long>(file.data_blocks.size());
    switch (config_.mechanism) {
        case AllocationType::CONTIGUOUS:
            return n;
        case AllocationType::LINKED:
            return n * (n + 1) / 2;
        case AllocationType::INDEXED: {
            long long sum = 0;
            for (std::size_t i = 0; i < file.index_blocks.size(); ++i) {
                const Block& idx = blocks_[static_cast<std::size_t>(file.index_blocks[i])];
                sum += static_cast<long long>(idx.index_entries.size()) * static_cast<long long>(i + 2);
            }
            return sum;
        }
    }
    return 0;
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
            res.offset_in_block = logical_byte % block_size_bytes_;
            res.accesses = 1;  // Calculo directo: inicio + bloque logico
            res.path.push_back(res.physical_block);
            res.success = true;
            break;
        }
        case AllocationType::LINKED: {
            long long usable_bytes = block_size_bytes_ - POINTER_SIZE_BYTES;
            int logical_block = static_cast<int>(logical_byte / usable_bytes);
            res.logical_block = logical_block;

            // Hay que leer cada bloque de la cadena para obtener el puntero al siguiente
            int curr = file.start_block;
            int accesses = 1;
            res.path.push_back(curr);
            for (int step = 0; step < logical_block && curr != INVALID_BLOCK; ++step) {
                curr = blocks_[static_cast<std::size_t>(curr)].next_block;
                if (curr != INVALID_BLOCK) {
                    res.path.push_back(curr);
                }
                ++accesses;
            }
            if (curr != INVALID_BLOCK) {
                res.physical_block = curr;
                res.offset_in_block = logical_byte % usable_bytes;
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
                res.path.push_back(curr_idx);
                const Block& idx_blk = blocks_[static_cast<std::size_t>(curr_idx)];
                int entries_count = static_cast<int>(idx_blk.index_entries.size());

                if (remaining < entries_count) {
                    res.physical_block = idx_blk.index_entries[static_cast<std::size_t>(remaining)];
                    ++accesses; // Lectura del bloque de datos
                    res.path.push_back(res.physical_block);
                    res.offset_in_block = logical_byte % block_size_bytes_;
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

    if (res.success) {
        res.physical_byte = static_cast<long long>(res.physical_block) * block_size_bytes_ + res.offset_in_block;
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

// Dispersion del espacio libre: (1 - mayor hueco / bloques libres) * 100.
// 0% = todo el espacio libre esta en un solo hueco; cercano a 100% = muy fragmentado.
// Se calcula para los 3 mecanismos para mantener un registro del estado del disco.
double Disk::getFreeSpaceDispersionPercent() const {
    if (free_blocks_ == 0) {
        return 0.0;
    }
    int largest_hole = getLargestFreeContiguousRun();
    return (1.0 - (static_cast<double>(largest_hole) / static_cast<double>(free_blocks_))) * 100.0;
}

// Fragmentacion externa EFECTIVA: espacio libre que no se puede usar por no ser contiguo.
// Solo la asignacion contigua la sufre; en enlazada e indexada cualquier bloque libre sirve,
// por lo que la fragmentacion externa efectiva es 0% aunque el espacio libre este disperso.
double Disk::getExternalFragmentationPercent() const {
    if (config_.mechanism != AllocationType::CONTIGUOUS) {
        return 0.0;
    }
    return getFreeSpaceDispersionPercent();
}

int Disk::getFreeHoleCount() const {
    int holes = 0;
    bool in_hole = false;
    for (int i = 0; i < total_blocks_; ++i) {
        bool free_block = !blocks_[static_cast<std::size_t>(i)].occupied;
        if (free_block && !in_hole) {
            ++holes;
        }
        in_hole = free_block;
    }
    return holes;
}

SpaceStats Disk::getSpaceStats() const {
    SpaceStats st;
    for (const FileRecord& f : files_) {
        long long data_blocks = static_cast<long long>(f.data_blocks.size());
        long long index_blocks = static_cast<long long>(f.index_blocks.size());
        long long overhead = 0;
        if (config_.mechanism == AllocationType::LINKED) {
            overhead = data_blocks * POINTER_SIZE_BYTES;  // 4 bytes de puntero por bloque
        } else if (config_.mechanism == AllocationType::INDEXED) {
            overhead = index_blocks * block_size_bytes_;  // bloques indice completos
        }
        long long allocated = (data_blocks + index_blocks) * block_size_bytes_;
        st.allocated_bytes += allocated;
        st.data_bytes += f.size_bytes;
        st.overhead_bytes += overhead;
        st.internal_frag_bytes += allocated - overhead - f.size_bytes;
    }
    return st;
}

// Promedio exacto de accesos para localizar un bloque, considerando TODOS los bloques
// de TODOS los archivos creados durante la simulacion (no depende del azar de las muestras).
double Disk::getTheoreticalAverageAccesses() const {
    if (access_blocks_counted_ == 0) {
        return 0.0;
    }
    return static_cast<double>(access_cost_sum_) / static_cast<double>(access_blocks_counted_);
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
char Disk::fileSymbol(int file_id) {
    static const char SYMBOLS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    constexpr int COUNT = static_cast<int>(sizeof(SYMBOLS) - 1);
    if (file_id < 1) {
        return '?';
    }
    return SYMBOLS[(file_id - 1) % COUNT];
}

// Describe los bloques que ocupa un archivo segun el mecanismo.
std::string Disk::describeFileBlocks(int file_id) const {
    auto it = std::find_if(files_.begin(), files_.end(), [file_id](const FileRecord& f) {
        return f.id == file_id;
    });
    if (it == files_.end()) {
        return "";
    }
    std::ostringstream out;
    out << "[" << fileSymbol(file_id) << "] ";
    switch (config_.mechanism) {
        case AllocationType::CONTIGUOUS:
            out << "Bloques: " << formatRanges(it->data_blocks);
            break;
        case AllocationType::LINKED:
            out << "Cadena (orden de enlace): " << formatRanges(it->data_blocks)
                << " | ultimo bloque -> NULL";
            break;
        case AllocationType::INDEXED:
            out << "Indice: " << formatRanges(it->index_blocks)
                << " | Datos: " << formatRanges(it->data_blocks);
            break;
    }
    return out.str();
}

// Mapa del disco: 64 celdas por fila. '.' = libre, '#' = bloque indice,
// letra/digito = bloque de datos del archivo (A=#1, B=#2, ...; se repite cada 62).
// Si hay mas de 1024 bloques, cada celda agrupa varios: '.' libre, 'o' parcial, 'X' lleno.
void Disk::printDiskMap() const {
    constexpr int COLS = 64;
    constexpr int MAX_CELLS = 1024;
    const int group = static_cast<int>(ceilDiv(total_blocks_, MAX_CELLS));
    const int cells = static_cast<int>(ceilDiv(total_blocks_, group));

    std::cout << "  Mapa del disco (" << total_blocks_ << " bloques";
    if (group > 1) {
        std::cout << ", 1 celda = " << group << " bloques: . libre | o parcial | X lleno";
    } else {
        std::cout << ": . libre | # indice | letra = archivo";
    }
    std::cout << ")\n";

    for (int c = 0; c < cells; ++c) {
        if (c % COLS == 0) {
            std::cout << "  [" << std::setw(7) << (c * group) << "] ";
        }
        char ch = '.';
        if (group == 1) {
            const Block& b = blocks_[static_cast<std::size_t>(c)];
            if (b.occupied) {
                ch = b.is_index_block ? '#' : fileSymbol(b.file_id);
            }
        } else {
            int first = c * group;
            int last = std::min(total_blocks_, first + group);
            int used = 0;
            for (int i = first; i < last; ++i) {
                if (blocks_[static_cast<std::size_t>(i)].occupied) {
                    ++used;
                }
            }
            ch = (used == 0) ? '.' : (used == last - first ? 'X' : 'o');
        }
        std::cout << ch;
        if (c % COLS == COLS - 1 || c == cells - 1) {
            std::cout << "\n";
        }
    }
}
