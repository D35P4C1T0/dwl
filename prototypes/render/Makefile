.POSIX:

CC = cc
WARNFLAGS = -std=c99 -g -O2 -Wpedantic -Wall -Wextra -Wdeclaration-after-statement \
	-Wshadow -Wunused-macros -Werror=strict-prototypes -Werror=implicit \
	-Werror=return-type -Werror=incompatible-pointer-types -Wfloat-conversion
SANFLAGS = -fsanitize=address,undefined -fno-omit-frame-pointer
LDLIBS = -lm

all: test

test_anim: anim.c anim.h test_anim.c
	$(CC) $(WARNFLAGS) $(CFLAGS) anim.c test_anim.c $(LDFLAGS) $(LDLIBS) -o $@

test_anim_san: anim.c anim.h test_anim.c
	$(CC) $(WARNFLAGS) $(SANFLAGS) $(CFLAGS) anim.c test_anim.c $(LDFLAGS) $(LDLIBS) -o $@

test: test_anim
	./test_anim

test-sanitizers: test_anim_san
	./test_anim_san

clean:
	rm -f test_anim test_anim_san

.PHONY: all test test-sanitizers clean
