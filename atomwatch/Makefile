# ATOMWATCH - host build. Needs only g++ and make.
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter
INC      := -Isrc -I../include
UPSTREAM := ../src/signatures.cpp ../src/remote_id.cpp
OWN      := src/canvas.cpp src/model.cpp src/replay.cpp src/ui.cpp src/device.cpp src/ble.cpp src/wifi.cpp src/lists.cpp src/sound.cpp src/ring.cpp src/app.cpp src/main.cpp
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

# Put ATOMWATCH in the CardputerZero launcher's menu. Run on the device: sudo make install
APPL := /usr/share/APPLaunch
install: atomwatch
	install -d $(APPL)/bin $(APPL)/applications $(APPL)/share/images
	install -m 0755 atomwatch $(APPL)/bin/atomwatch
	install -m 0644 launcher/atomwatch_100.png $(APPL)/share/images/atomwatch_100.png
	install -m 0644 launcher/atomwatch.desktop $(APPL)/applications/atomwatch.desktop
	setcap cap_net_raw,cap_net_admin+eip $(APPL)/bin/atomwatch
	@echo "Installed. ATOMWATCH appears in the launcher within a few seconds."

uninstall:
	rm -f $(APPL)/bin/atomwatch $(APPL)/share/images/atomwatch_100.png $(APPL)/applications/atomwatch.desktop

clean:
	rm -rf build atomwatch tests/out

-include $(wildcard build/*.d)
.PHONY: test clean install uninstall
