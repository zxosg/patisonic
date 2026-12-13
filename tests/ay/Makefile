# Host tests for the AY parser and machine. Z80 core comes from third_party/z80cpp (ported, C++98).
SRC=../../src
Z80=../../third_party/z80cpp
CXXFLAGS=-std=gnu++98 -Wall -Wextra -pedantic -Wno-long-long -O2 -I$(SRC) -I$(Z80)
SRCS=$(SRC)/ay_file.cpp $(SRC)/ay_machine.cpp
CORPUS?=

all: build/test_ay build/ay_trace build/test_player

build/test_ay: test_ay.cpp $(SRCS) | build
	g++ $(CXXFLAGS) test_ay.cpp $(SRCS) -o $@
build/test_ay_san: test_ay.cpp $(SRCS) | build
	g++ $(CXXFLAGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined test_ay.cpp $(SRCS) -o $@
build/test_player: test_player.cpp $(SRCS) $(SRC)/ay_player.cpp $(SRC)/ay38912.cpp $(SRC)/audio_output.cpp $(SRC)/vtx_engine.cpp $(SRC)/mod.cpp | build
	g++ $(CXXFLAGS) test_player.cpp $(SRCS) $(SRC)/ay_player.cpp $(SRC)/ay38912.cpp $(SRC)/audio_output.cpp $(SRC)/vtx_engine.cpp $(SRC)/mod.cpp -o $@
build/ay_trace: ay_trace.cpp $(SRCS) | build
	g++ $(CXXFLAGS) ay_trace.cpp $(SRCS) -o $@
build:
	mkdir -p build

# make test [CORPUS=dir]; make sanitize [CORPUS=dir]
test: build/test_ay build/test_player
	build/test_ay $(CORPUS)
	build/test_player $(CORPUS)
sanitize: build/test_ay_san
	build/test_ay_san $(CORPUS)
# make oracle GME_DIR=... CORPUS=dir [FRAMES=500]
oracle: build/ay_trace
	GME_DIR=$(GME_DIR) ./build-gme-oracle.sh build/gme_trace
	./run-corpus.sh $(CORPUS) build/ay_trace build/gme_trace $(or $(FRAMES),500)
clean:
	rm -rf build
.PHONY: all test sanitize oracle clean
