# SPDX-License-Identifier: MPL-2.0
# Builds the vendored upstream cc65 sim65 (src/, zlib licence) against this
# tree's compiler/common. Test-only: never installed or shipped.
# -idirafter keeps compiler/common/inttypes.h from shadowing the system one
# (upstream sim65 needs PRIu64).
COMMON = ../../../compiler/common
CFLAGS ?= -O2
SRCS = $(wildcard src/*.c)
LIBCOMMON = ../../../wrk/common/common.a

sim65: $(SRCS) $(wildcard src/*.h) $(LIBCOMMON)
	$(CC) $(CFLAGS) -idirafter $(COMMON) -o $@ $(SRCS) $(LIBCOMMON) -lm

$(LIBCOMMON):
	$(MAKE) -C ../../../compiler common

clean:
	rm -f sim65
.PHONY: clean
