#include "../include/simulator.hpp"
#include <iomanip>
#include <iostream>
#include <thread>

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
                      << " | Frag.Ext: " << disk_.getExternalFragmentationPercent() << "%\n"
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
                          << "Archivo #" << res.file_id
                          << " | Bloques liberados: " << res.freed_blocks
                          << " | Libres: " << disk_.getFreeBlocks()
                          << " | Frag.Ext: " << std::fixed << std::setprecision(1)
                          << disk_.getExternalFragmentationPercent() << "%\n"
                          << std::flush;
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
                          << "Archivo #" << res.file_id
                          << " | Pos. logica: byte " << res.logical_byte
                          << " (bloque logico " << res.logical_block << ")"
                          << " -> Bloque fisico: " << res.physical_block
                          << " | Accesos: " << res.accesses << "\n"
                          << std::flush;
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

    std::cout << "\n========================================\n"
              << "       ESTADISTICAS FINALES\n"
              << "========================================\n"
              << std::fixed << std::setprecision(2)
              << "Duracion total            : " << elapsedSeconds() << " s\n"
              << "Motivo de termino         : "
              << (stop_reason_ == FailReason::EXTERNAL_FRAGMENTATION
                      ? "Fragmentacion externa (sin hueco contiguo suficiente)"
                      : "Espacio insuficiente en disco")
              << "\n"
              << "Archivo que fallo         : "
              << (static_cast<double>(failed_file_size_bytes_) / 1024.0) << " KB\n"
              << "----------------------------------------\n"
              << "Utilizacion del disco     : " << disk_.getUtilizationPercent() << "% ("
              << disk_.getOccupiedBlocks() << " / " << disk_.getTotalBlocks() << " bloques)\n"
              << "Bloques libres finales    : " << disk_.getFreeBlocks() << "\n"
              << "Archivos creados          : " << files_created_ << "\n"
              << "Archivos eliminados       : " << files_deleted_ << "\n"
              << "Archivos activos al final : " << disk_.getActiveFileCount() << "\n"
              << "----------------------------------------\n"
              << "Fragmentacion externa     : " << disk_.getExternalFragmentationPercent() << "% (final)\n"
              << "Frag. externa promedio    : " << avg_frag << "%\n"
              << "Frag. externa maxima      : " << max_ext_frag_ << "%\n";
    if (disk_.getMechanism() == AllocationType::CONTIGUOUS) {
        std::cout << "Mayor hueco contiguo libre: " << disk_.getLargestFreeContiguousRun() << " bloques\n";
    }
    std::cout << "----------------------------------------\n"
              << "Accesos simulados         : " << total_access_ops_ << "\n"
              << "Promedio accesos / bloque : " << avg_accesses << "\n"
              << "========================================\n";
}