.POSIX:

CC = cc
WARNFLAGS = -std=c99 -g -O2 -Wpedantic -Wall -Wextra -Wdeclaration-after-statement \
	-Wshadow -Wunused-macros -Werror=strict-prototypes -Werror=implicit \
	-Werror=return-type -Werror=incompatible-pointer-types -Wfloat-conversion
SANFLAGS = -fsanitize=address,undefined -fno-omit-frame-pointer
CPPFLAGS = -I../../src/render

all: test

test_pacing: ../../src/render/pacing.c ../../src/render/pacing.h test_pacing.c
	$(CC) $(WARNFLAGS) $(CPPFLAGS) $(CFLAGS) ../../src/render/pacing.c test_pacing.c $(LDFLAGS) -o $@

test_pacing_san: ../../src/render/pacing.c ../../src/render/pacing.h test_pacing.c
	$(CC) $(WARNFLAGS) $(SANFLAGS) $(CPPFLAGS) $(CFLAGS) ../../src/render/pacing.c test_pacing.c $(LDFLAGS) -o $@

test: test_pacing
	./test_pacing

test-sanitizers: test_pacing_san
	./test_pacing_san

clean:
	rm -f test_pacing test_pacing_san

.PHONY: all test test-sanitizers clean
