# SPDX-License-Identifier: MPL-2.0
# Builds lynxrun, a command line Lynx for the tests, from the GearLynx core.
# The emulator (GPL-3.0) is downloaded at a pinned version and never committed
# or shipped. See README.md.
VERSION  = 1.2.42
COMMIT   = 80199fadeef8be313b898afd8c477365e5e6a169
URL      = https://github.com/drhelius/Gearlynx
# Another COMMIT goes to another directory, and everything is compiled again
SRC      = gearlynx-src-$(COMMIT)
CXXFLAGS ?= -O2
DEPS     = $(SRC)/platforms/shared/dependencies
CORE     = audio bus eeprom el_cheapo_sd game_drive gearlynx_core input \
           lcd_screen m6502 m6502_functors m6502_opcodes media memory mikey \
           profiler sd_card_filesystem_native suzy trace_logger vgm_recorder
OBJS     = $(CORE:%=obj/%.o) obj/miniz.o obj/lynxrun.o
FLAGS    = -std=c++11 -w -DNDEBUG -DGLYNX_DISABLE_DISASSEMBLER=1 \
           -DEMULATOR_BUILD=\"lynxrun\" -I$(SRC)/src -I$(DEPS)/miniz -I$(DEPS)/stb
BIN65    = ../../../bin
BOOTROM  = ../../../tools/bootrom

all: lynxrun boot.rom

lynxrun: $(OBJS)
	$(CXX) $(CXXFLAGS) -pthread -o $@ $(OBJS)

obj/lynxrun.o: lynxrun.cpp $(SRC)/checked
	@mkdir -p obj
	$(CXX) $(FLAGS) $(CXXFLAGS) -pthread -c -o $@ $<

obj/miniz.o: $(SRC)/checked
	@mkdir -p obj
	$(CC) -w -O2 -I$(DEPS)/miniz -c -o $@ $(DEPS)/miniz/miniz.c

$(CORE:%=obj/%.o): obj/%.o: $(SRC)/checked
	@mkdir -p obj
	$(CXX) $(FLAGS) $(CXXFLAGS) -c -o $@ $(SRC)/src/$*.cpp

# Only downloads, so that tests/run.sh can tell a missing network from an error.
# git removes what it has written when a clone fails.
fetch:
	@test -d $(SRC) || { echo "lynxrun: downloading GearLynx $(VERSION)" && \
	    GIT_TERMINAL_PROMPT=0 git -c advice.detachedHead=false \
	        -c http.lowSpeedLimit=1000 -c http.lowSpeedTime=30 \
	        clone -q --depth 1 --branch $(VERSION) $(URL) $(SRC); }

$(SRC)/checked:
	@$(MAKE) -s fetch
	@test "$$(git -C $(SRC) rev-parse HEAD)" = $(COMMIT) || \
	    { echo "lynxrun: GearLynx $(VERSION) is not commit $(COMMIT)"; exit 1; }
	@touch $@

# The test boot ROM of the SDK, from its source. It must equal the committed image.
boot.rom: $(BOOTROM)/lynxtestboot.s $(BOOTROM)/lynxtestboot.cfg \
          $(BOOTROM)/lynxtestboot.img $(BIN65)/ca65 $(BIN65)/ld65
	$(BIN65)/ca65 -I ../../../asminc -o boot.o $(BOOTROM)/lynxtestboot.s
	$(BIN65)/ld65 -C $(BOOTROM)/lynxtestboot.cfg -o boot.new boot.o
	@cmp boot.new $(BOOTROM)/lynxtestboot.img || \
	    { echo "lynxtestboot.img does not match its source: run make boot-rom"; exit 1; }
	mv boot.new $@

clean:
	rm -rf obj lynxrun boot.o boot.new boot.rom

distclean: clean
	rm -rf $(SRC)

.PHONY: all fetch clean distclean
.SECONDARY: $(SRC)/checked
