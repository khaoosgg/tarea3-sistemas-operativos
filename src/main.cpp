#include "../include/disk.hpp"
#include "../include/simulator.hpp"
#include "../include/types.hpp"
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

constexpr long long MAX_DISK_MB = 65536;
constexpr long long MAX_TOTAL_BLOCKS = 1048576;

std::string readLine() {
    std::string line;
    if (!std::getline(std::cin, line)) {
        std::cout << "\n[Error] Entrada finalizada (EOF) antes de completar la configuracion. Saliendo.\n";
        std::exit(EXIT_FAILURE);
    }
    return line;
}

std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    std::size_t begin = s.find_first_not_of(ws);
    if (begin == std::string::npos) {
        return "";
    }
    std::size_t end = s.find_last_not_of(ws);
    return s.substr(begin, end - begin + 1);
}

bool parseInteger(const std::string& raw, long long& out) {
    std::string text = trim(raw);
    if (text.empty()) {
        return false;
    }
    try {
        std::size_t consumed = 0;
        long long value = std::stoll(text, &consumed, 10);
        if (consumed != text.size()) {
            return false;
        }
        out = value;
        return true;
    } catch (const std::invalid_argument&) {
        return false;
    } catch (const std::out_of_range&) {
        return false;
    }
}

long long readIntegerInRange(const std::string& prompt, long long min_value, long long max_value) {
    while (true) {
        std::cout << prompt << std::flush;
        long long value = 0;
        if (!parseInteger(readLine(), value)) {
            std::cout << "  [Error] Ingrese un numero entero (sin decimales ni letras).\n";
            continue;
        }
        if (value < min_value || value > max_value) {
            std::cout << "  [Error] El valor debe estar entre " << min_value
                      << " y " << max_value << ".\n";
            continue;
        }
        return value;
    }
}

SimulationConfig readConfig() {
    SimulationConfig cfg;

    std::cout << "=== Simulador de Asignacion de Archivos (SO) ===\n\n";

    cfg.disk_size_mb = readIntegerInRange("Tamano del disco (en MB, 1-" + std::to_string(MAX_DISK_MB) + "): ",
                                          1, MAX_DISK_MB);
    const long long disk_size_kb = cfg.disk_size_mb * 1024LL;

    const long long min_block_kb = (disk_size_kb + MAX_TOTAL_BLOCKS - 1) / MAX_TOTAL_BLOCKS;
    cfg.block_size_kb = readIntegerInRange("Tamano de cada bloque (en KB, " + std::to_string(min_block_kb) +
                                               "-" + std::to_string(disk_size_kb) + "): ",
                                           min_block_kb, disk_size_kb);
    const long long leftover_kb = disk_size_kb % cfg.block_size_kb;
    if (leftover_kb != 0) {
        std::cout << "  [Aviso] El disco no es multiplo del bloque: " << leftover_kb
                  << " KB finales quedan sin usar.\n";
    }

    std::cout << "\nSeleccione el mecanismo de asignacion:\n"
              << "  1. Contigua\n"
              << "  2. Enlazada\n"
              << "  3. Indexada\n";
    cfg.mechanism = static_cast<AllocationType>(readIntegerInRange("Opcion (1-3): ", 1, 3));

    std::cout << "\nDefina el rango de tamano de los archivos (en KB, 1-" << disk_size_kb << "):\n";
    cfg.min_file_kb = readIntegerInRange("  Tamano minimo de archivo (KB): ", 1, disk_size_kb);
    cfg.max_file_kb = readIntegerInRange("  Tamano maximo de archivo (KB, " + std::to_string(cfg.min_file_kb) +
                                             "-" + std::to_string(disk_size_kb) + "): ",
                                         cfg.min_file_kb, disk_size_kb);

    return cfg;
}

}

int main() {
    SimulationConfig config = readConfig();
    Disk disk(config);
    disk.printSummary();

    Simulator simulator(disk, config);
    simulator.run();
    return 0;
}
