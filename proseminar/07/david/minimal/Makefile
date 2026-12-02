CXX := mpicxx
CXXFLAGS ?= -O3 -std=gnu++17 -Wall -Wextra -Wpedantic
LDLIBS ?= -lm

N ?= 5000
STEPS ?= 100
BIN ?= nbody_onesided

$(BIN): main.cpp
	$(CXX) $(CXXFLAGS) -DN_PARTICLES=$(N) -DN_TIMESTEPS=$(STEPS) -o $@ $< $(LDLIBS)

clean:
	rm -f $(BIN)

.PHONY: clean
