#include "../include/disk.hpp"
#include "../include/types.hpp"
#include <iostream>
#include <limits>
#include <string>
#include "../include/simulator.hpp"

namespace {

long long readPositiveLong(const std::string& prompt) {
    long long value = 0;
    while (true) {
        std::cout << prompt;
        if (std::cin >> value && value > 0) {
            return value;
        }
        std::cout << "  [Error] Ingrese un numero entero mayor a 0.\n";
        std::cin.clear();
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    }
}

AllocationType readMechanism() {
    int option = 0;
    while (true) {
        std::cout << "\nSeleccione el mecanismo de asignacion:\n"
                  << "  1. Contigua\n"
                  << "  2. Enlazada\n"
                  << "  3. Indexada\n"
                  << "Opcion (1-3): ";
        if (std::cin >> option && option >= 1 && option <= 3) {
            return static_cast<AllocationType>(option);
        }
        std::cout << "  [Error] Opcion invalida. Elija 1, 2 o 3.\n";
        std::cin.clear();
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    }
}

SimulationConfig readConfig() {
    SimulationConfig cfg;

    std::cout << "=== Simulador de Asignacion de Archivos (SO) ===\n\n";

    cfg.disk_size_mb = readPositiveLong("Tamano del disco (en MB): ");
    long long disk_size_kb = cfg.disk_size_mb * 1024LL;

    while (true) {
        cfg.block_size_kb = readPositiveLong("Tamano de cada bloque (en KB): ");
        if (cfg.block_size_kb > disk_size_kb) {
            std::cout << "  [Error] El bloque no puede ser mayor al tamano del disco ("
                      << disk_size_kb << " KB).\n";
        } else if (cfg.block_size_kb * 1024LL <= POINTER_SIZE_BYTES) {
            std::cout << "  [Error] El bloque debe ser mayor al tamano de un puntero ("
                      << POINTER_SIZE_BYTES << " bytes).\n";
        } else {
            break;
        }
    }

    cfg.mechanism = readMechanism();

    std::cout << "\nDefina el rango de tamano de los archivos (en KB):\n";
    while (true) {
        cfg.min_file_kb = readPositiveLong("  Tamano minimo de archivo (KB): ");
        cfg.max_file_kb = readPositiveLong("  Tamano maximo de archivo (KB): ");
        if (cfg.min_file_kb > cfg.max_file_kb) {
            std::cout << "  [Error] El tamano minimo no puede ser mayor al maximo.\n";
        } else if (cfg.min_file_kb > disk_size_kb) {
            std::cout << "  [Error] El tamano minimo supera el tamano total del disco.\n";
        } else {
            break;
        }
    }

    return cfg;
}

} // namespace

int main() {
    SimulationConfig config = readConfig();
    Disk disk(config);
    disk.printSummary();

    Simulator simulator(disk, config);
    simulator.run();
    return 0;
}