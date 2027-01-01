# SPDX-License-Identifier: MPL-2.0
#
# This Source Code Form is subject to the terms of the Mozilla Public License,
# v. 2.0. If a copy of the MPL was not distributed with this file, You can
# obtain one at https://mozilla.org/MPL/2.0/.
#
# Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
#
# Rebuilds the test boot ROM with the lynxcc assembler and linker. On demand
# only ("make boot-rom" in the root): the image is committed, and the tests
# check that it matches the source (tests/emu/lynxrun/Makefile).

ROOT = ../..
IMG  = lynxtestboot.img

all: $(IMG)

$(IMG): lynxtestboot.s lynxtestboot.cfg
	$(ROOT)/bin/ca65 -I $(ROOT)/asminc -o lynxtestboot.o lynxtestboot.s
	$(ROOT)/bin/ld65 -C lynxtestboot.cfg -o $@ lynxtestboot.o
	$(RM) lynxtestboot.o

.PHONY: all
