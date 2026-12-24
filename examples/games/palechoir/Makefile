# SPDX-License-Identifier: MIT
#
# Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
# Provided under the MIT License; copy it into your own projects freely.
# See the LICENSE file in the examples directory.

#
# Makefile for Pale Choir, a first-person shooter on the Umbra 3D engine.
#
#   make            build palechoir.lnx
#   make assets     regenerate gen/ and the generated headers from art/ and the
#                   level, song and speech sources in tools/ (needs Python 3
#                   and a host C compiler)
#   make art        render art/*.pgm again (needs a host C compiler)
#   make lynxtest   build the scriptable test bench the game is checked with
#                   (tools/autoplay.py plays the levels on it)
#
# The cart holds two programs, the front end and the game, and data files that
# they load; cart.s is the directory. The generated files are committed, so a
# plain "make" needs nothing but the toolchain.
# See README.md and ../../../design/LYNX_UMBRA_ENGINE_DESIGN.md.
#

ifdef CC65_HOME
  CC   = $(CC65_HOME)/bin/cc65
  AS   = $(CC65_HOME)/bin/ca65
  CL   = $(CC65_HOME)/bin/cl65
else
  CC   := $(if $(wildcard ../../../bin/cc65*),../../../bin/cc65,cc65)
  AS   := $(if $(wildcard ../../../bin/ca65*),../../../bin/ca65,ca65)
  CL   := $(if $(wildcard ../../../bin/cl65*),../../../bin/cl65,cl65)
endif

HOSTCC ?= cc
PYTHON ?= python3
CFLAGS  = -Ors --codesize 100 -T -g

TARGET = palechoir.lnx

ENGINE = engine/umbra.o engine/umbra_c.o
GAME   = game/game.o game/player.o game/things.o game/overlay.o game/text.o game/assets.o game/fast.o game/stream.o game/raster.o game/speech.o game/audio.o game/chain.o
FRONT  = game/front.o game/text.o game/audio.o game/nospeech.o game/chain.o
FILES  = $(wildcard gen/*.bin)

.PHONY: all assets art clean
all: $(TARGET)

%.o: %.c
	$(CC) $(CFLAGS) -o $(<:.c=.gen.s) $<
	$(AS) -g -o $@ $(<:.c=.gen.s)

%.o: %.s
	$(AS) -g -I $(<D) -o $@ $<

engine/umbra.o: engine/umbra.s engine/shade.inc
	$(AS) -g -D UM_POOLSEG -D UM_STREAM -o $@ $<

engine/umbra_c.o: engine/umbra.h
game/game.o game/player.o game/things.o game/overlay.o: game/game.h game/state.h game/audio.h engine/umbra.h
game/game.o game/things.o game/overlay.o: game/assets.h
game/assets.o: game/assets.inc
game/stream.o: game/bank.inc
game/speech.o: game/voice.inc
game/game.o game/player.o game/things.o: game/voice.h
game/text.o: game/font.inc
game/front.o: game/state.h game/audio.h game/songs.h

game.bin.ovl: game.bin
game.bin: $(GAME) $(ENGINE) exe.cfg
	$(CL) -C exe.cfg -o $@ -m game.map -Ln game.lbl $(GAME) $(ENGINE)

front.bin: $(FRONT) exe.cfg
	$(CL) -C exe.cfg -o $@ -m front.map -Ln front.lbl $(FRONT)

cart.o: cart.s front.bin game.bin game.bin.ovl $(FILES)
	$(AS) -o $@ $<

$(TARGET): cart.o cart.cfg
	$(CL) -C cart.cfg -o $@ cart.o

assets: speak
	./speak gen
	$(PYTHON) tools/mkshade.py
	$(PYTHON) tools/levels.py
	$(PYTHON) tools/mkassets.py

art: render
	./render art
render: tools/render.c
	$(HOSTCC) -O2 -o $@ $< -lm
speak: tools/speak.c
	$(HOSTCC) -O2 -o $@ $< -lm
lynxtest: tools/lynxtest.c
	$(HOSTCC) -O2 -o $@ $<

clean:
	$(RM) engine/*.o engine/*.gen.s game/*.o game/*.gen.s cart.o *.bin *.ovl *.map *.lbl \
	      render speak lynxtest $(TARGET)
