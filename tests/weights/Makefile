.POSIX:

CC = cc
WARNFLAGS = -std=c99 -g -O2 -Wpedantic -Wall -Wextra -Wdeclaration-after-statement \
	-Wshadow -Wunused-macros -Werror=strict-prototypes -Werror=implicit \
	-Werror=return-type -Werror=incompatible-pointer-types -Wfloat-conversion
SANFLAGS = -fsanitize=address,undefined -fno-omit-frame-pointer
CPPFLAGS = -I../../src/layouts

all: test

test_weights: ../../src/layouts/weights.c ../../src/layouts/weights.h test_weights.c
	$(CC) $(WARNFLAGS) $(CPPFLAGS) $(CFLAGS) ../../src/layouts/weights.c test_weights.c $(LDFLAGS) -o $@

test_weights_san: ../../src/layouts/weights.c ../../src/layouts/weights.h test_weights.c
	$(CC) $(WARNFLAGS) $(SANFLAGS) $(CPPFLAGS) $(CFLAGS) ../../src/layouts/weights.c test_weights.c $(LDFLAGS) -o $@

test: test_weights
	./test_weights

test-sanitizers: test_weights_san
	./test_weights_san

clean:
	rm -f test_weights test_weights_san

.PHONY: all test test-sanitizers clean
