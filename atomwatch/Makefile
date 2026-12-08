# ATOMWATCH - host build. Needs only g++ and make.
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter
INC      := -Isrc -I../include
UPSTREAM := ../src/signatures.cpp ../src/remote_id.cpp
OWN      := src/canvas.cpp src/model.cpp src/replay.cpp src/ui.cpp src/device.cpp src/ble.cpp src/wifi.cpp src/rawwifi.cpp src/lists.cpp src/sound.cpp src/ring.cpp src/app.cpp src/main.cpp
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
	@# Keep the system's network manager off a USB capture adapter (see the file for why).
	@if [ -d /etc/NetworkManager/conf.d ]; then \
	  install -m 0644 launcher/90-atomwatch.conf /etc/NetworkManager/conf.d/90-atomwatch.conf && \
	  (systemctl reload NetworkManager 2>/dev/null || true) && \
	  echo "Told NetworkManager to leave USB Wi-Fi adapters to ATOMWATCH."; fi
	@# Let the installing user's sessions keep the device awake without being asked for a password.
	@if [ -d /etc/polkit-1/rules.d ] && [ -n "$${SUDO_USER:-}" ]; then \
	  sed "s/@USER@/$${SUDO_USER}/" launcher/50-atomwatch.rules > /etc/polkit-1/rules.d/50-atomwatch.rules && \
	  chmod 0644 /etc/polkit-1/rules.d/50-atomwatch.rules && echo "Allowed $${SUDO_USER} to keep the device awake."; fi
	@echo "Installed. ATOMWATCH appears in the launcher within a few seconds."

uninstall:
	rm -f $(APPL)/bin/atomwatch $(APPL)/share/images/atomwatch_100.png $(APPL)/applications/atomwatch.desktop /etc/polkit-1/rules.d/50-atomwatch.rules /etc/NetworkManager/conf.d/90-atomwatch.conf

clean:
	rm -rf build atomwatch tests/out

-include $(wildcard build/*.d)
.PHONY: test clean install uninstall
