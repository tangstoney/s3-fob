# Host-side tests for fob_core (GCC / Clang on Linux, macOS, MSYS2)
CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -Wpedantic -Werror -O2
INC     := -I../components/fob_core/include
SRCS    := test_fob_core.c \
           ../components/fob_core/src/fob_core.c \
           ../components/fob_core/src/fob_key.c \
           ../components/fob_core/src/fob_proto.c
BIN     := out/fob_test

.PHONY: all run clean

all: $(BIN)

$(BIN): $(SRCS) $(wildcard ../components/fob_core/include/*.h)
	mkdir -p out
	$(CC) $(CFLAGS) $(INC) -o $(BIN) $(SRCS)

run: $(BIN)
	./$(BIN)

clean:
	rm -rf out
