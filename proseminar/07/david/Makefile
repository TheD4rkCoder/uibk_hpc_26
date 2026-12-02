CXX ?= g++
CXXFLAGS ?= -O3 -march=native -std=gnu++17 -Wall -Wextra -Wpedantic
LDLIBS ?= -lm

N ?= 5000
STEPS ?= 100
LEAF ?= 32
EXTRA ?=
BIN ?= nbody

DEFS = -DN_PARTICLES=$(N) -DN_TIMESTEPS=$(STEPS) \
       -DTREE_SPLIT_THRESHOLD=$(LEAF) $(EXTRA)

SRC = src/nbody.cpp src/octree.cpp src/ownership.cpp src/main.cpp
HDR = src/nbody.h

all: $(BIN)

$(BIN): $(SRC) $(HDR)
	@mkdir -p $(dir $(BIN))
	$(CXX) $(CXXFLAGS) $(DEFS) -o $@ $(SRC) $(LDLIBS)

validate: $(SRC) $(HDR)
	$(CXX) $(CXXFLAGS) $(DEFS) -DVALIDATE -o validate $(SRC) $(LDLIBS)

clean:
	rm -f nbody validate
	rm -f bin/*

.PHONY: all validate clean
