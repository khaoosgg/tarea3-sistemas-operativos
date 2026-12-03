# Tarea 3 – Sistemas Operativos: Simulador de asignación de archivos

Simulador concurrente en **C++17** que modela la gestión de almacenamiento secundario con los tres
mecanismos clásicos de asignación: **contigua**, **enlazada** e **indexada**. Los archivos no se crean
físicamente: el disco se divide lógicamente en bloques y se lleva un registro de cada bloque (libre u
ocupado, a qué archivo pertenece, punteros y bloques índice).

- **Integrantes:** _(completar: nombre 1)_, _(completar: nombre 2)_
- **Video de demostración:** _(completar: enlace)_

---

## 1. Requisitos

- Entorno UNIX (probado en Ubuntu 24.04, g++ 13.3).
- `g++` con soporte C++17, `make` y la biblioteca de hilos POSIX (`pthread`).

## 2. Compilación

```bash
make clean && make
```

El `Makefile` usa exactamente las banderas exigidas (`-Wall -Wextra -std=c++17 -lpthread`) y compila
**sin warnings**. Para compilar sin `make`, cualquiera de estos comandos funciona:

```bash
g++ -Wall -Wextra -std=c++17 -lpthread src/*.cpp -o simulador
g++ -Wall -Wextra -std=c++17 -Iinclude src/*.cpp -o simulador -lpthread
```

`make clean` elimina el ejecutable, los objetos (`.o`) y los archivos de dependencias (`.d`).

## 3. Ejecución

```bash
./simulador
```

El programa solicita los parámetros por la entrada estándar:

| # | Parámetro | Unidad | Validación |
|---|-----------|--------|------------|
| 1 | Tamaño del disco | MB | Entero entre 1 y 65536 (64 GB). |
| 2 | Tamaño de bloque | KB | Entero, no mayor al disco y tal que el disco no supere 1 048 576 bloques. Si el disco no es múltiplo del bloque se avisa cuántos KB quedan sin usar. |
| 3 | Mecanismo | – | `1` Contigua, `2` Enlazada, `3` Indexada. |
| 4 | Tamaño mínimo de archivo | KB | Entero entre 1 y el tamaño del disco. |
| 5 | Tamaño máximo de archivo | KB | Entero entre el mínimo y el tamaño del disco. |

La lectura es **por línea completa**: se rechazan textos (`abc`), negativos (`-5`), decimales (`3.5`),
basura numérica (`4abc`), varios valores en una línea (`3 4`) y números que desbordan `long long`. Ante
un error se vuelve a pedir el mismo dato. Si la entrada termina (Ctrl+D / EOF) el programa sale con un
mensaje en lugar de quedar en un bucle.

**Parámetros recomendados para una demostración corta (≈ 60 s por mecanismo):** disco 3 MB, bloque
4 KB, archivos de 80 a 180 KB. También se pueden entregar por tubería:

```bash
printf '3\n4\n2\n80\n180\n' | ./simulador     # enlazada
```

## 4. Funcionamiento

### Eventos periódicos

| Evento | Período | Inicio |
|--------|---------|--------|
| Crear archivo de tamaño aleatorio uniforme en `[min, max]` KB | cada 2 s | t = 2 s |
| Eliminar un archivo aleatorio (libera sus bloques) | cada 5 s | t = 30 s |
| Acceder a un byte lógico aleatorio de un archivo aleatorio | cada 5 s | t = 30 s |

La simulación termina cuando un archivo **no se puede asignar**:
- **Espacio insuficiente**: no hay bloques libres suficientes (incluyendo punteros/índices).
- **Fragmentación externa** (solo contigua): hay bloques libres suficientes, pero ningún hueco contiguo
  del tamaño necesario.

### Salida en pantalla

```
[t= 30s] [CREAR]    Archivo #15 | Tam: 159.51 KB | Bloques datos: 40 | Inicio: 477 | Uso: 63.2% | Frag.Ext: 11.3% | Huecos libres: 2
           [O] Bloques: 477-516
[t= 30s] [ACCESO]   Archivo #10 [J] | Pos. logica: byte 80924 (bloque logico 19) -> Bloque fisico: 303 (offset 3176, dir. fisica byte 1244264) | Accesos: 20
           Recorrido de la cadena: 284 -> 285 -> 286 -> 287 -> 288 -> ... (12 bloques mas) -> 301 -> 302 -> 303
```

- **CREAR** muestra los bloques asignados al archivo según el mecanismo (rango contiguo, cadena enlazada
  o bloque(s) índice + bloques de datos).
- **ACCESO** traduce la posición lógica (byte) a bloque lógico, bloque físico, offset dentro del bloque
  y dirección física absoluta (`bloque * B + offset`), indicando los bloques leídos para llegar al dato.
- **ELIMINAR** muestra el **mapa del disco** (64 bloques por fila): `.` libre, `#` bloque índice y una
  letra/dígito por archivo (`A` = #1, `B` = #2, …; se repite cada 62 archivos). Si el disco tiene más de
  1024 bloques, cada celda agrupa varios (`.` libre, `o` parcial, `X` lleno).

### Estadísticas finales

Al terminar se imprime el mapa final del disco y:
- Duración, motivo de término y tamaño del archivo que no se pudo asignar.
- Archivos creados, eliminados y activos.
- **Utilización del disco**: bloques ocupados/libres y desglose en bytes de datos útiles, overhead
  (punteros o bloques índice) y fragmentación interna (sobrante del último bloque de cada archivo).
- **Fragmentación externa**: valor final, promedio y máximo (muestreada en cada creación/eliminación),
  cantidad de huecos libres, mayor hueco y dispersión del espacio libre.
- **Accesos**: promedio de los accesos aleatorios simulados y **promedio exacto** sobre todos los
  bloques de todos los archivos creados (no depende del azar ni de que la simulación supere los 30 s).

## 5. Arquitectura

```
include/
  types.hpp      Constantes, enums y structs compartidos (Block, FileRecord, resultados).
  disk.hpp       Interfaz de la clase Disk.
  simulator.hpp  Interfaz de la clase Simulator.
src/
  main.cpp       Lectura y validación de parámetros; arma Disk y Simulator.
  disk.cpp       Modelo del disco y los tres algoritmos de asignación/acceso.
  simulator.cpp  Hilos, temporización, salida en pantalla y estadísticas.
```

**`Disk`** (no conoce hilos ni tiempos):
- `std::vector<Block> blocks_`: representación lógica del disco. Cada `Block` guarda si está ocupado,
  el archivo dueño, si es bloque índice, el puntero `next_block` y las entradas del índice.
- `std::vector<FileRecord> files_`: tabla de archivos activos (bloque inicial/cabeza/índice raíz y la
  lista de bloques de datos e índice de cada archivo).
- `createFile()` → `allocateContiguous()` / `allocateLinked()` / `allocateIndexed()`.
- `deleteFile()` libera todos los bloques de datos e índice del archivo.
- `accessFile()` traduce byte lógico → bloque físico y cuenta los accesos según el mecanismo.
- `getExternalFragmentationPercent()`, `getFreeHoleCount()`, `getLargestFreeContiguousRun()`,
  `getSpaceStats()`, `getTheoreticalAverageAccesses()`, `printDiskMap()`.

**`Simulator`**: lanza tres `std::thread` (creador, eliminador y accesador) y acumula las estadísticas.

## 6. Decisiones de diseño

**Tamaño de puntero:** `POINTER_SIZE_BYTES = 4` bytes (direcciones de bloque de 32 bits).

**Contigua – First-Fit.** Se busca el primer hueco contiguo con `⌈tamaño / B⌉` bloques. Acceso directo:
`bloque físico = inicio + ⌊byte / B⌋` → **1 acceso**.

**Enlazada.** Cada bloque reserva 4 bytes para el puntero al siguiente, por lo que guarda `B − 4` bytes
de datos y el archivo usa `⌈tamaño / (B − 4)⌉` bloques. Se toman los primeros bloques libres del disco
(no necesitan ser contiguos). Para llegar al bloque lógico `k` hay que leer la cadena desde la cabeza:
**`k + 1` accesos**.

**Indexada.** Datos: `⌈tamaño / B⌉` bloques completos. Un bloque índice guarda `⌊B / 4⌋` punteros.
Si el archivo necesita más, se usa un **esquema de índices enlazados**: cada bloque índice reserva un
puntero para el siguiente índice (`⌊B / 4⌋ − 1` punteros de datos por índice). Acceso: leer el índice
(o la cadena de índices) y luego el bloque de datos → **2 accesos** (o `i + 2` si el dato está en el
índice número `i`, contando desde 0).

**Convención de accesos.** Se cuentan las lecturas de bloques del disco necesarias para llegar al dato,
incluyendo el propio bloque de datos. La entrada de directorio (`FileRecord`) se supone en memoria.
El promedio exacto usa: contigua `n`, enlazada `n(n+1)/2`, indexada `Σ entradas_i · (i + 2)` (suma de
costos de los `n` bloques de cada archivo), dividido por el total de bloques.

**Fragmentación externa.**

```
Fragmentación externa = (1 − mayor hueco contiguo libre / bloques libres totales) × 100 %
```

Vale 0 % cuando todo el espacio libre está en un solo hueco y se acerca a 100 % cuando está muy
repartido. Solo la asignación **contigua** sufre fragmentación externa *efectiva*, porque necesita
bloques consecutivos. En **enlazada** e **indexada** cualquier bloque libre sirve, por lo que la
fragmentación externa efectiva es 0 % (Silberschatz, *Operating System Concepts*, cap. 14). Aun así, en
los tres mecanismos se registra la cantidad de huecos libres, el mayor hueco y la dispersión del espacio
libre, para dejar constancia del estado real del disco.

**Concurrencia.**
- Tres hilos `std::thread`: creador (cada 2 s), eliminador y accesador (cada 5 s desde los 30 s).
- Un único `std::mutex` protege el disco, las estadísticas, el generador aleatorio y `std::cout`, por lo
  que no hay condiciones de carrera ni salida intercalada (verificado con ThreadSanitizer).
- Las esperas usan `std::condition_variable::wait_for` con predicado: el mutex se libera mientras el
  hilo duerme y, cuando el creador no puede asignar un archivo, pone `running_ = false` y hace
  `notify_all()`. Así los otros dos hilos se detienen **de inmediato**, sin esperar el resto de su período.
- `main` hace `join()` de los tres hilos antes de imprimir las estadísticas finales.

**Memoria.** No se usa `new`/`delete` manual; todo se maneja con contenedores STL (Valgrind: 0 errores,
0 bytes perdidos).
