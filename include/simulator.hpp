#ifndef SIMULATOR_HPP
#define SIMULATOR_HPP

#include "disk.hpp"
#include "types.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <random>

class Simulator {
public:
    Simulator(Disk& disk, const SimulationConfig& config);

    void run();

private:
    void creatorLoop();
    void deleterLoop();
    void accessorLoop();

    bool waitInterruptible(std::unique_lock<std::mutex>& lock, int seconds);
    long long elapsedSeconds() const;
    void recordFragmentationSample();
    void printFinalStatistics() const;

    Disk& disk_;
    SimulationConfig config_;

    std::mutex mtx_;
    std::condition_variable cv_;
    bool running_;

    FailReason stop_reason_;
    long long failed_file_size_bytes_;

    int files_created_;
    int files_deleted_;
    int total_access_ops_;
    long long sum_access_cost_;

    double sum_ext_frag_;
    double max_ext_frag_;
    int frag_samples_;

    std::chrono::steady_clock::time_point start_time_;
    std::mt19937_64 rng_;
};

#endif // SIMULATOR_HPP