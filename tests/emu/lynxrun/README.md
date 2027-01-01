<!--
SPDX-License-Identifier: MPL-2.0

This Source Code Form is subject to the terms of the Mozilla Public License,
v. 2.0. If a copy of the MPL was not distributed with this file, You can
obtain one at https://mozilla.org/MPL/2.0/.

Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
-->

# lynxrun: a command line Lynx

Runs a `.lnx` file without a window, sound card or BIOS, for the tests in
`tests/hardware`. `lynxrun.cpp` is a small main program around the core of
[GearLynx](https://github.com/drhelius/Gearlynx).

`make tests` builds it when needed. By hand:

```bash
make -C tests/emu/lynxrun        # needs git, a C++ compiler and bin/ca65, bin/ld65
```

The Makefile downloads GearLynx at a pinned commit into `gearlynx-src-<commit>/`.
That code is GPL-3.0: like the program made from it, it is ignored by git, never committed
and not part of any SDK release. To use another version change `VERSION` and
`COMMIT` together, then check the examples (`tests/golden/lynxrun.txt`).

It starts carts with the SDK's test boot ROM (`tools/bootrom/`, documented in
`doc/intro.html` section 7.2), so no Atari file is needed. The Makefile assembles it
from its source and fails if the result differs from the committed
`lynxtestboot.img`.

The options are listed at the top of `lynxrun.cpp`. A program that doesn't end in
time makes lynxrun print the address where it was.
