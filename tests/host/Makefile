# Native build of the DSP core + behavioural tests.  Run from the repo root
# with `make test`, or here with `make`.
ROOT := $(abspath ../..)
CXX  ?= g++
MI   := $(ROOT)/third_party/mi
CXXFLAGS := -std=c++17 -O2 -DTEST -Wall -Wno-unused-variable -Wno-unused-local-typedefs -I$(ROOT)/src -I$(ROOT)/DaisySP/Source -I$(ROOT)/DaisySP/Source/Utility -I$(MI)
DAISYSP_SRC := $(MI)/rings/dsp/resonator.cpp $(MI)/rings/dsp/string.cpp $(MI)/rings/resources.cpp \
               $(MI)/beads/dsp/delay_clock.cpp $(MI)/beads/beads_resources.cpp \
               $(MI)/stmlib/dsp/units.cpp $(MI)/stmlib/utils/random.cpp
BUILD := build

all: $(BUILD)/test_dsp
	./$(BUILD)/test_dsp

$(BUILD)/test_dsp: test_dsp.cpp $(DAISYSP_SRC) $(wildcard $(ROOT)/src/dsp/*.h) $(wildcard $(ROOT)/src/*.h)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) test_dsp.cpp $(DAISYSP_SRC) -o $@

clean:
	rm -rf $(BUILD)
.PHONY: all clean
