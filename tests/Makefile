# Host unit tests for components/sky_radar (pure C++ parts: parsers, traffic model, alerts).
#   make -C tests          build and run
#   make -C tests clean

CXX ?= g++
ARDUINOJSON_VERSION := 7.4.3
SRC_DIR := ../components/sky_radar
CORE := classify adsb ogn metar notam routes traffic alerts gesture layout airport_info airspace
SRCS := test_main.cpp $(addprefix $(SRC_DIR)/,$(addsuffix .cpp,$(CORE)))
CXXFLAGS ?= -std=gnu++17 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-maybe-uninitialized -Wno-stringop-truncation -fsanitize=address,undefined
CPPFLAGS += -I$(SRC_DIR) -I.

all: run

ArduinoJson.h:
	curl -sSfL -o $@ https://github.com/bblanchon/ArduinoJson/releases/download/v$(ARDUINOJSON_VERSION)/ArduinoJson-v$(ARDUINOJSON_VERSION).h

build/tests: ArduinoJson.h $(SRCS) $(wildcard $(SRC_DIR)/*.h)
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o $@ $(SRCS)

run: build/tests
	./build/tests

clean:
	rm -rf build

.PHONY: all run clean
