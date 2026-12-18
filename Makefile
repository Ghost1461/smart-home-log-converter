CC ?= gcc
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += $(shell pkg-config --cflags json-c libxml-2.0)
LDLIBS += $(shell pkg-config --libs json-c libxml-2.0)

log_converter: src/log_converter.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ $(LDLIBS)

test: log_converter
	python3 tests/test_converter.py ./log_converter

clean:
	rm -f log_converter

.PHONY: test clean
