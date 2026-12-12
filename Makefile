CXX      := g++
CXXFLAGS := -std=c++23
TARGET   := main
SRCS     := main.cpp Demos.cpp
HEADERS  := $(wildcard *.h containers/*.h utilities/*.h)
BUILD    := build

.PHONY: all run clean cmake vtk docs

# Build simple con g++ (sin VTK)
all: $(TARGET)

$(TARGET): $(SRCS) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SRCS) -o $(TARGET)

run: all
	./$(TARGET)

# Build con CMake: activa el visor VTK si encuentra VTK 9
cmake:
	cmake -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=Release
	cmake --build $(BUILD) -j

# Ejecuta el build de CMake (las demos VTK generan los PNG)
vtk: cmake
	./$(BUILD)/$(TARGET)

# Documentacion con Doxygen en docs/html
docs:
	doxygen Doxyfile

clean:
	rm -f $(TARGET)
	rm -rf $(BUILD) docs/html
