.POSIX:
.SUFFIXES:

CC = cc
WARNFLAGS = -std=c11 -g -O1 -Wpedantic -Wall -Wextra -Werror \
	-Wdeclaration-after-statement -Wshadow -Wunused-macros \
	-Werror=strict-prototypes -Werror=implicit -Werror=return-type \
	-Werror=incompatible-pointer-types -Wfloat-conversion \
	-Wconversion -Wsign-conversion
UBSANFLAGS = -fsanitize=undefined -fno-sanitize-recover=all
ASANFLAGS = -fsanitize=address,undefined -fno-sanitize-recover=all
LDLIBS = -lm

SRCS = tag_state.c test_tag_state.c
BIN = test_tag_state

.PHONY: all test asan clean

all: $(BIN)

$(BIN): $(SRCS) tag_state.h Makefile
	$(CC) $(WARNFLAGS) $(UBSANFLAGS) $(CFLAGS) $(SRCS) $(LDFLAGS) $(LDLIBS) -o $@

test: $(BIN)
	./$(BIN)

asan: $(SRCS) tag_state.h Makefile
	$(CC) $(WARNFLAGS) $(ASANFLAGS) $(CFLAGS) $(SRCS) $(LDFLAGS) $(LDLIBS) -o $(BIN)_asan
	./$(BIN)_asan
	rm -f $(BIN)_asan

clean:
	rm -f $(BIN) $(BIN)_asan *.o
