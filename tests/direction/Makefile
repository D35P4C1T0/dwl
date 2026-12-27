.POSIX:
.SUFFIXES:

CC = cc
CPPFLAGS = -I../../src/layouts
WARNFLAGS = -std=c99 -g -O1 -Wpedantic -Wall -Wextra -Werror \
	-Wdeclaration-after-statement -Wshadow -Wunused-macros \
	-Werror=strict-prototypes -Werror=implicit -Werror=return-type \
	-Werror=incompatible-pointer-types -Wfloat-conversion \
	-Wconversion -Wsign-conversion
UBSANFLAGS = -fsanitize=undefined -fno-sanitize-recover=all
ASANFLAGS = -fsanitize=address,undefined -fno-sanitize-recover=all

SRCS = ../../src/layouts/direction.c test_direction.c
DEPS = ../../src/layouts/direction.h Makefile
BIN = test_direction

.PHONY: all test asan clean

all: $(BIN)

$(BIN): $(SRCS) $(DEPS)
	$(CC) $(CPPFLAGS) $(WARNFLAGS) $(UBSANFLAGS) $(CFLAGS) $(SRCS) $(LDFLAGS) -o $@

test: $(BIN)
	./$(BIN)

asan: $(SRCS) $(DEPS)
	$(CC) $(CPPFLAGS) $(WARNFLAGS) $(ASANFLAGS) $(CFLAGS) $(SRCS) $(LDFLAGS) -o $(BIN)_asan
	./$(BIN)_asan
	rm -f $(BIN)_asan

clean:
	rm -f $(BIN) $(BIN)_asan *.o
