# ATOMWATCH - host build. Needs only g++ and make.
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter
INC      := -Isrc -I../include
UPSTREAM := ../src/signatures.cpp ../src/remote_id.cpp
OWN      := src/canvas.cpp src/model.cpp src/replay.cpp src/ui.cpp src/device.cpp src/ble.cpp src/wifi.cpp src/main.cpp
OBJ      := $(patsubst %.cpp,build/%.o,$(notdir $(OWN) $(UPSTREAM)))
vpath %.cpp src ../src

atomwatch: $(OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^ -lm -pthread

build/%.o: %.cpp | build
	$(CXX) $(CXXFLAGS) $(INC) -MMD -c $< -o $@

build:
	mkdir -p build

test: atomwatch
	sh tests/run.sh

clean:
	rm -rf build atomwatch tests/out

-include $(wildcard build/*.d)
.PHONY: test clean
