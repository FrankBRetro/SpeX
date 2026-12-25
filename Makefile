# SPECS - a ZX Spectrum emulator for the Atari ST
#   make            SPECS.PRG          (SPASM: the folder with spasm and spcc; built there with make tools)
#   make test       compares the compiled code with a plain interpreter (needs 48.ROM in tests/)
SPASM ?= ../spasm
SRC := src/main.c src/full.c src/sound.c src/jit.c src/machine.c src/files.c src/tape.c src/video.c src/z80rt.s src/video.s src/hw.s
SPECS.PRG: $(SRC) $(wildcard src/*.h)
	@mkdir -p build
	"$(SPASM)/bin/spcc" -quiet "-L$(SPASM)/lib" -o build/specs.s $(SRC)
	"$(SPASM)/bin/spasm" -quiet -align -nosym -DSTACK=16384 -Ftos -tos-flags=23 -o $@ build/specs.s
	@ls -l $@
src/ztab.h: tools/mktab.py
	python3 tools/mktab.py $@
test:
	SPASM="$(SPASM)" sh tests/run.sh
check: SPECTEST.TOS
SPECTEST.TOS: tests/check.c src/jit.c src/machine.c src/files.c src/tape.c src/video.c src/z80rt.s src/video.s
	@mkdir -p build
	"$(SPASM)/bin/spcc" -quiet "-L$(SPASM)/lib" -o build/check.s tests/check.c src/jit.c src/machine.c src/files.c src/tape.c src/video.c src/z80rt.s src/video.s
	"$(SPASM)/bin/spasm" -quiet -align -nosym -DSTACK=16384 -Ftos -tos-flags=23 -o $@ build/check.s
clean:
	rm -rf build
.PHONY: check test clean
