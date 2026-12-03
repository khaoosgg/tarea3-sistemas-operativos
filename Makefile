# Simulador de asignacion de archivos - Tarea 3 Sistemas Operativos
# Flags exigidas por la rubrica: -Wall -Wextra -std=c++17 -lpthread
CXX      = g++
CXXFLAGS = -Wall -Wextra -std=c++17 -Iinclude -MMD -MP
LDFLAGS  = -lpthread

TARGET = simulador
SRCS   = $(wildcard src/*.cpp)
OBJS   = $(SRCS:.cpp=.o)
DEPS   = $(OBJS:.o=.d)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(DEPS) $(TARGET)

# Recompila automaticamente si cambia cualquier header incluido
-include $(DEPS)

.PHONY: all clean
