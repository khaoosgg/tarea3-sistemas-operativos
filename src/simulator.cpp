#include "../include/simulator.hpp"
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

namespace {

// Formatea la secuencia de bloques leidos; si es muy larga muestra inicio ... final.
std::string formatPath(const std::vector<int>& path) {
    std::ostringstream out;
    const std::size_t n = path.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (n > 12 && i == 5) {
            out << " -> ... (" << (n - 8) << " bloques mas)";
            i = n - 4;
            continue;
        }
        if (i > 0) {
            out << " -> ";
        }
        out << path[i];
    }
    return out.str();
}

} // namespace

Simulator::Simulator(Disk& disk, const SimulationConfig& config)
    : disk_(disk),
      config_(config),
      running_(false),
      stop_reason_(FailReason::NONE),
      failed_file_size_bytes_(0),
      files_created_(0),
      files_deleted_(0),
      total_access_ops_(0),
      sum_access_cost_(0),
      sum_ext_frag_(0.0),
      max_ext_frag_(0.0),
      frag_samples_(0),
      rng_(std::random_device{}()) {}

void Simulator::run() {
    {
        std::lock_guard<std::mutex> lock(mtx_);
        running_ = true;
        start_time_ = std::chrono::steady_clock::now();
    }

    std::cout << "\n--- Iniciando simulacion ---\n"
              << "Creacion de archivos: cada 2s\n"
              << "Eliminacion y acceso aleatorio: desde los 30s, cada 5s\n\n"
              << std::flush;

    std::thread creator(&Simulator::creatorLoop, this);
    std::thread deleter(&Simulator::deleterLoop, this);
    std::thread accessor(&Simulator::accessorLoop, this);

    creator.join();
    deleter.join();
    accessor.join();

    printFinalStatistics();
}

bool Simulator::waitInterruptible(std::unique_lock<std::mutex>& lock, int seconds) {
    cv_.wait_for(lock, std::chrono::seconds(seconds), [this]() {
        return !running_;
    });
    return running_;
}

long long Simulator::elapsedSeconds() const {
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::seconds>(now - start_time_).count();
}

void Simulator::recordFragmentationSample() {
    double current_frag = disk_.getExternalFragmentationPercent();
    sum_ext_frag_ += current_frag;
    if (current_frag > max_ext_frag_) {
        max_ext_frag_ = current_frag;
    }
    ++frag_samples_;
}

void Simulator::creatorLoop() {
    std::uniform_int_distribution<long long> size_dist(
        config_.min_file_kb * 1024LL,
        config_.max_file_kb * 1024LL
    );

    std::unique_lock<std::mutex> lock(mtx_);
    while (running_) {
        if (!waitInterruptible(lock, 2)) {
            break;
        }

        long long size_bytes = size_dist(rng_);
        CreateResult res = disk_.createFile(size_bytes);
        long long t = elapsedSeconds();

        if (res.success) {
            ++files_created_;
            recordFragmentationSample();

            std::cout << "[t=" << std::setw(3) << t << "s] [CREAR]    "
                      << "Archivo #" << res.file_id
                      << " | Tam: " << std::fixed << std::setprecision(2)
                      << (static_cast<double>(res.size_bytes) / 1024.0) << " KB"
                      << " | Bloques datos: " << res.data_blocks;
            if (res.index_blocks > 0) {
                std::cout << " (+ " << res.index_blocks << " indice)";
            }
            std::cout << " | Inicio: " << res.start_block
                      << " | Uso: " << std::setprecision(1) << disk_.getUtilizationPercent() << "%"
                      << " | Frag.Ext: " << disk_.getExternalFragmentationPercent() << "%"
                      << " | Huecos libres: " << disk_.getFreeHoleCount() << "\n"
                      << "           " << disk_.describeFileBlocks(res.file_id) << "\n"
                      << std::flush;
        } else {
            running_ = false;
            stop_reason_ = res.fail_reason;
            failed_file_size_bytes_ = size_bytes;
            recordFragmentationSample();

            std::cout << "\n[t=" << std::setw(3) << t << "s] [DETENIDO] "
                      << "No se pudo asignar archivo de " << std::fixed << std::setprecision(2)
                      << (static_cast<double>(size_bytes) / 1024.0) << " KB. ";
            if (res.fail_reason == FailReason::EXTERNAL_FRAGMENTATION) {
                std::cout << "Motivo: Fragmentacion externa (bloques libres: "
                          << disk_.getFreeBlocks()
                          << ", mayor hueco contiguo: "
                          << disk_.getLargestFreeContiguousRun() << ").\n";
            } else {
                std::cout << "Motivo: Espacio insuficiente en disco (bloques libres: "
                          << disk_.getFreeBlocks() << ").\n";
            }
            std::cout << std::flush;

            cv_.notify_all();
            break;
        }
    }
}

void Simulator::deleterLoop() {
    std::unique_lock<std::mutex> lock(mtx_);
    if (!waitInterruptible(lock, 30)) {
        return;
    }

    while (running_) {
        const auto& active = disk_.getActiveFiles();
        long long t = elapsedSeconds();

        if (!active.empty()) {
            std::uniform_int_distribution<std::size_t> idx_dist(0, active.size() - 1);
            int target_id = active[idx_dist(rng_)].id;
            DeleteResult res = disk_.deleteFile(target_id);

            if (res.success) {
                ++files_deleted_;
                recordFragmentationSample();

                std::cout << "[t=" << std::setw(3) << t << "s] [ELIMINAR] "
                          << "Archivo #" << res.file_id << " [" << Disk::fileSymbol(res.file_id) << "]"
                          << " | Bloques liberados: " << res.freed_blocks
                          << " | Libres: " << disk_.getFreeBlocks()
                          << " | Frag.Ext: " << std::fixed << std::setprecision(1)
                          << disk_.getExternalFragmentationPercent() << "%"
                          << " | Huecos libres: " << disk_.getFreeHoleCount() << "\n";
                disk_.printDiskMap();
                std::cout << std::flush;
            }
        } else {
            std::cout << "[t=" << std::setw(3) << t << "s] [ELIMINAR] "
                      << "Sin archivos activos para eliminar.\n"
                      << std::flush;
        }

        if (!waitInterruptible(lock, 5)) {
            break;
        }
    }
}

void Simulator::accessorLoop() {
    std::unique_lock<std::mutex> lock(mtx_);
    if (!waitInterruptible(lock, 30)) {
        return;
    }

    while (running_) {
        const auto& active = disk_.getActiveFiles();
        long long t = elapsedSeconds();

        if (!active.empty()) {
            std::uniform_int_distribution<std::size_t> idx_dist(0, active.size() - 1);
            const FileRecord& chosen = active[idx_dist(rng_)];

            std::uniform_int_distribution<long long> byte_dist(0, chosen.size_bytes - 1);
            long long logical_byte = byte_dist(rng_);

            AccessResult res = disk_.accessFile(chosen.id, logical_byte);
            if (res.success) {
                ++total_access_ops_;
                sum_access_cost_ += res.accesses;

                std::cout << "[t=" << std::setw(3) << t << "s] [ACCESO]   "
                          << "Archivo #" << res.file_id << " [" << Disk::fileSymbol(res.file_id) << "]"
                          << " | Pos. logica: byte " << res.logical_byte
                          << " (bloque logico " << res.logical_block << ")"
                          << " -> Bloque fisico: " << res.physical_block
                          << " (offset " << res.offset_in_block
                          << ", dir. fisica byte " << res.physical_byte << ")"
                          << " | Accesos: " << res.accesses << "\n"
                          << "           ";
                switch (disk_.getMechanism()) {
                    case AllocationType::CONTIGUOUS:
                        std::cout << "Calculo directo: inicio " << chosen.start_block
                                  << " + bloque logico " << res.logical_block
                                  << " = " << res.physical_block;
                        break;
                    case AllocationType::LINKED:
                        std::cout << "Recorrido de la cadena: " << formatPath(res.path);
                        break;
                    case AllocationType::INDEXED:
                        std::cout << "Bloques leidos (indice(s) -> dato): " << formatPath(res.path);
                        break;
                }
                std::cout << "\n" << std::flush;
            }
        } else {
            std::cout << "[t=" << std::setw(3) << t << "s] [ACCESO]   "
                      << "Sin archivos activos para acceder.\n"
                      << std::flush;
        }

        if (!waitInterruptible(lock, 5)) {
            break;
        }
    }
}

void Simulator::printFinalStatistics() const {
    double avg_accesses = (total_access_ops_ > 0)
        ? static_cast<double>(sum_access_cost_) / static_cast<double>(total_access_ops_)
        : 0.0;
    double avg_frag = (frag_samples_ > 0)
        ? sum_ext_frag_ / static_cast<double>(frag_samples_)
        : 0.0;

    const SpaceStats space = disk_.getSpaceStats();
    const double disk_bytes = static_cast<double>(disk_.getTotalBlocks()) *
                              static_cast<double>(disk_.getBlockSizeBytes());
    auto kb = [](long long bytes) { return static_cast<double>(bytes) / 1024.0; };
    auto pct = [disk_bytes](long long bytes) {
        return disk_bytes > 0.0 ? static_cast<double>(bytes) * 100.0 / disk_bytes : 0.0;
    };

    std::cout << "\nEstado final del disco:\n";
    disk_.printDiskMap();

    std::cout << "\n========================================================\n"
              << "                 ESTADISTICAS FINALES\n"
              << "========================================================\n"
              << std::fixed << std::setprecision(2)
              << "Duracion total               : " << elapsedSeconds() << " s\n"
              << "Motivo de termino            : "
              << (stop_reason_ == FailReason::EXTERNAL_FRAGMENTATION
                      ? "Fragmentacion externa (sin hueco contiguo suficiente)"
                      : "Espacio insuficiente en disco")
              << "\n"
              << "Archivo que fallo            : " << kb(failed_file_size_bytes_) << " KB\n"
              << "--------------------------------------------------------\n"
              << "Archivos creados             : " << files_created_ << "\n"
              << "Archivos eliminados          : " << files_deleted_ << "\n"
              << "Archivos activos al final    : " << disk_.getActiveFileCount() << "\n"
              << "--------------------------------------------------------\n"
              << "UTILIZACION DEL DISCO\n"
              << "Bloques ocupados             : " << disk_.getOccupiedBlocks() << " / "
              << disk_.getTotalBlocks() << " (" << disk_.getUtilizationPercent() << "%)\n"
              << "Bloques libres finales       : " << disk_.getFreeBlocks() << "\n"
              << "Datos utiles de archivos     : " << kb(space.data_bytes) << " KB ("
              << pct(space.data_bytes) << "% del disco)\n"
              << "Overhead (punteros/indices)  : " << kb(space.overhead_bytes) << " KB ("
              << pct(space.overhead_bytes) << "% del disco)\n"
              << "Fragmentacion interna        : " << kb(space.internal_frag_bytes) << " KB ("
              << pct(space.internal_frag_bytes) << "% del disco)\n"
              << "--------------------------------------------------------\n"
              << "FRAGMENTACION EXTERNA (1 - mayor hueco / bloques libres)\n"
              << "Final                        : " << disk_.getExternalFragmentationPercent() << "%\n"
              << "Promedio (" << std::setw(3) << frag_samples_ << " muestras)      : " << avg_frag << "%\n"
              << "Maxima                       : " << max_ext_frag_ << "%\n"
              << "Huecos libres                : " << disk_.getFreeHoleCount() << "\n"
              << "Mayor hueco contiguo libre   : " << disk_.getLargestFreeContiguousRun() << " bloques\n"
              << "Dispersion del espacio libre : " << disk_.getFreeSpaceDispersionPercent() << "%\n";
    if (disk_.getMechanism() != AllocationType::CONTIGUOUS) {
        std::cout << "  (En enlazada/indexada cualquier bloque libre sirve: la dispersion no\n"
                  << "   impide asignar, por eso la fragmentacion externa efectiva es 0%.)\n";
    }
    std::cout << "--------------------------------------------------------\n"
              << "ACCESOS PARA LOCALIZAR BLOQUES\n"
              << "Accesos aleatorios simulados : " << total_access_ops_ << "\n"
              << "Promedio de esas muestras    : ";
    if (total_access_ops_ > 0) {
        std::cout << avg_accesses << "\n";
    } else {
        std::cout << "N/A (la simulacion termino antes de los 30 s)\n";
    }
    std::cout << "Promedio exacto (todos los bloques de todos los archivos creados): "
              << disk_.getTheoreticalAverageAccesses() << "\n"
              << "========================================================\n";
}
