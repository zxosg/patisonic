# Host (Linux) baseline for AyBench, docs/AY_IMPLEMENTATION.md section 9.1. Same sources as the EPOC32 build.
#   make            build build/aybench
#   make run        run with bench.cfg (copy of cfg.sample), writes build/ayz80.log
SRC=../../src
Z80=../../third_party/z80cpp
CXXFLAGS=-std=gnu++98 -Wall -Wextra -pedantic -Wno-long-long -O2 -I$(SRC) -I$(Z80) -I../ay
SRCS=aybench.cpp $(SRC)/ay_file.cpp $(SRC)/ay_machine.cpp $(SRC)/ay_player.cpp $(SRC)/ay38912.cpp $(SRC)/audio_output.cpp $(SRC)/vtx_engine.cpp $(Z80)/z80.cpp

all: build/aybench
build/aybench: $(SRCS) | build
	g++ $(CXXFLAGS) $(SRCS) -o $@
build:
	mkdir -p build
run: build/aybench
	cd build && ./aybench $(CFG)
clean:
	rm -rf build
.PHONY: all run clean
