# Cross-compiles with m68k-amigaos-gcc (bebbo's amiga-gcc or the image amigadev/crosstools).
#   make         both programs in build/
#   make check   tests of the portable core on this computer
#   make dist    dist/StormTest.lha
CROSS   ?= m68k-amigaos-
CC68    := $(CROSS)gcc
HOSTCC  ?= cc
DEPS    := build/deps
SDK     = $(DEPS)/amissl$(1)/AmiSSL/Developer/include
CFLAGS  := -noixemul -m68020 -msoft-float -O2 -Wall -Wextra -Wno-pointer-sign
SQLFLAGS := -DSQLITE_OS_OTHER=1 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_WAL -DSQLITE_OMIT_LOAD_EXTENSION \
            -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_OMIT_DEPRECATED -DSQLITE_TEMP_STORE=3
HEADERS := $(wildcard src/*/*.h)
COMMON  := net retro sysinfo charset imap dbtest vfs_amiga tls5 tls6 sqlite3
OBJ     = $(patsubst %,build/%.o,$(1) $(COMMON))

all: build/StormTest build/stormtest-cli

build/StormTest: $(call OBJ,app)
	$(CC68) $(CFLAGS) $^ -o $@
build/stormtest-cli: $(call OBJ,cli)
	$(CC68) $(CFLAGS) $^ -o $@

$(DEPS)/ready: tools/fetch.sh
	tools/fetch.sh
build/sqlite3.o: $(DEPS)/ready
	$(CC68) $(CFLAGS) -w $(SQLFLAGS) -c $(DEPS)/sqlite/sqlite3.c -o $@
build/tls%.o: src/amiga/tls.c $(HEADERS) $(DEPS)/ready
	$(CC68) $(CFLAGS) -DTLS_API=$* -isystem $(call SDK,$*) -c $< -o $@
build/%.o: src/amiga/%.c $(HEADERS) $(DEPS)/ready
	$(CC68) $(CFLAGS) -c $< -o $@
build/%.o: src/core/%.c $(HEADERS) $(DEPS)/ready
	$(CC68) $(CFLAGS) -c $< -o $@
build/%.o: src/db/%.c $(HEADERS) $(DEPS)/ready
	$(CC68) $(CFLAGS) -I$(DEPS)/sqlite -c $< -o $@

check:
	@mkdir -p build
	$(HOSTCC) -std=c99 -Wall -Wextra -g -fsanitize=address,undefined tests/test_core.c src/core/*.c -o build/test_core
	build/test_core

dist: all
	tools/dist.sh

clean:
	rm -rf build dist
.PHONY: all check dist clean
