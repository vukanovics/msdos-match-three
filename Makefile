DOS_BUILD ?= build/slime-dos
DIST ?= build/slime-dist
HOST_CC ?= cc
DOSBOX ?= dosbox-x
BUILD_TYPE ?= Release

.PHONY: all dos test test-dos package

all: dos

dos:
	cmake -S . -B "$(DOS_BUILD)" -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-djgpp.cmake -DCMAKE_BUILD_TYPE=$(BUILD_TYPE)
	cmake --build "$(DOS_BUILD)" --target slime

test:
	@set -eu; dir=$$(mktemp -d); trap 'rm -rf "$$dir"' EXIT; \
	$(HOST_CC) -std=c17 -O2 -Wall -Wextra -Werror -Igames/slime \
		games/slime/tests/rules.c games/slime/board.c games/slime/persist.c -o "$$dir/test"; \
	cd "$$dir"; ./test

test-dos: dos
	cmake --build "$(DOS_BUILD)" --target slmdost
	python3 games/slime/tests/dosbox.py "$(DOS_BUILD)" "$(DOSBOX)"

package: dos
	mkdir -p "$(DIST)"
	cp "$(DOS_BUILD)/games/slime/slime.exe" "$(DIST)/SLIME.EXE"
	i686-pc-msdosdjgpp-strip "$(DIST)/SLIME.EXE"
	cp "$(DOS_BUILD)/games/slime/art/SLIME.DAT" "$(DIST)/SLIME.DAT"
	cp bin/cwsdpmi.exe "$(DIST)/CWSDPMI.EXE"
	cp games/slime/README.TXT "$(DIST)/README.TXT"
	cp games/slime/LICENSE.TXT "$(DIST)/LICENSE.TXT"
	cd "$(DIST)" && zip -q -9 SLIME.ZIP SLIME.EXE SLIME.DAT CWSDPMI.EXE README.TXT LICENSE.TXT

.PHONY: web
web: package
	python3 tools/build_web.py "$(DIST)" build/web
