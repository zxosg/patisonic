# Phase 2 host harness. Run from tests/z80:  make all   (or: make quick / make zex / make sst)
# Ported core = third_party/z80cpp (C++98, pedantic). Pristine = third_party/z80cpp/upstream (C++14).
ROOT     := ../..
PORTED   := $(ROOT)/third_party/z80cpp
PRISTINE := $(ROOT)/third_party/z80cpp/upstream
OUT      := build
CXX      ?= g++
WARN     := -Wall -Wextra -pedantic
CXXP     := $(CXX) -std=gnu++98 $(WARN) -O2 -I$(PORTED) -I.
CXXU     := $(CXX) -std=c++14 -Wall -Wextra -O2 -I$(PRISTINE) -I.

TOOLS := zex diff sst intr contention
PORTED_BINS   := $(addprefix $(OUT)/,$(addsuffix .ported,$(TOOLS)))
PRISTINE_BINS := $(addprefix $(OUT)/,$(addsuffix .pristine,$(TOOLS)))

all: bins
bins: $(PORTED_BINS) $(PRISTINE_BINS)

$(OUT):
	mkdir -p $(OUT)

$(OUT)/%.ported: %.cpp testbus.h $(PORTED)/z80.cpp | $(OUT)
	$(CXXP) $< $(PORTED)/z80.cpp -o $@
$(OUT)/%.pristine: %.cpp testbus.h $(PRISTINE)/z80.cpp | $(OUT)
	$(CXXU) $< $(PRISTINE)/z80.cpp -o $@

clean:
	rm -rf $(OUT)

SST_TXT ?= /tmp/sst-txt

# quick (~1 min): interrupts, contention hooks, 20k-program differential
quick: bins
	$(OUT)/intr.ported && $(OUT)/intr.pristine
	$(OUT)/contention.ported && $(OUT)/contention.pristine
	$(OUT)/diff.ported 20000 64 1 | tail -1 > $(OUT)/diff.p.txt
	$(OUT)/diff.pristine 20000 64 1 | tail -1 > $(OUT)/diff.u.txt
	cmp $(OUT)/diff.p.txt $(OUT)/diff.u.txt && cat $(OUT)/diff.p.txt

# ZEXDOC/ZEXALL, ~75 s of CPU each; outputs and TSTATES/TRACEHASH must be identical
zex: bins
	for t in zexdoc zexall; do for v in ported pristine; do $(OUT)/zex.$$v data/$$t.bin > $(OUT)/$$t.$$v.out & done; done; wait
	for t in zexdoc zexall; do cmp $(OUT)/$$t.ported.out $(OUT)/$$t.pristine.out; ! grep -q ERROR $(OUT)/$$t.ported.out; done

# SingleStepTests/z80 (see README.md for fetching and converting)
sst: bins
	$(OUT)/sst.ported $(SST_TXT) > $(OUT)/sst.ported.out; $(OUT)/sst.pristine $(SST_TXT) > $(OUT)/sst.pristine.out; \
	cmp $(OUT)/sst.ported.out $(OUT)/sst.pristine.out; tail -3 $(OUT)/sst.ported.out

.PHONY: all bins clean quick zex sst
