.POSIX:
.SUFFIXES:

CC = cc
CPPFLAGS = -I../../src/layouts
WARNFLAGS = -std=c99 -g -O1 -Wpedantic -Wall -Wextra -Werror \
	-Wdeclaration-after-statement -Wshadow -Wunused-macros \
	-Werror=strict-prototypes -Werror=implicit -Werror=return-type \
	-Werror=incompatible-pointer-types -Wfloat-conversion
STRICTFLAGS = $(WARNFLAGS) -Wconversion -Wsign-conversion
UBSANFLAGS = -fsanitize=undefined -fno-sanitize-recover=all
ASANFLAGS = -fsanitize=address,undefined -fno-sanitize-recover=all
LDLIBS = -lm

SRCS = ../../src/layouts/columns.c test_columns.c
MASTER = ../../src/layouts/master.c
DEPS = ../../src/layouts/columns.h ../../src/layouts/master.h Makefile
BIN = test_columns

.PHONY: all test asan clean

all: $(BIN)

$(BIN): $(SRCS) $(MASTER) $(DEPS)
	$(CC) $(CPPFLAGS) $(WARNFLAGS) $(UBSANFLAGS) $(CFLAGS) -c $(MASTER) -o master.o
	$(CC) $(CPPFLAGS) $(STRICTFLAGS) $(UBSANFLAGS) $(CFLAGS) $(SRCS) master.o $(LDFLAGS) $(LDLIBS) -o $@

test: $(BIN)
	./$(BIN)

asan: $(SRCS) $(MASTER) $(DEPS)
	$(CC) $(CPPFLAGS) $(WARNFLAGS) $(ASANFLAGS) $(CFLAGS) -c $(MASTER) -o master_asan.o
	$(CC) $(CPPFLAGS) $(STRICTFLAGS) $(ASANFLAGS) $(CFLAGS) $(SRCS) master_asan.o $(LDFLAGS) $(LDLIBS) -o $(BIN)_asan
	./$(BIN)_asan
	rm -f $(BIN)_asan master_asan.o

clean:
	rm -f $(BIN) $(BIN)_asan *.o
