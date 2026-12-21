WINCC   ?= x86_64-w64-mingw32-gcc
CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -std=c11
WINLDFLAGS = -static -static-libgcc -s

BUILD = build
LIB_SRC = src/mapper.c src/joy.c

all: $(BUILD)/PieHid64.dll $(BUILD)/jstest.exe $(BUILD)/rdtest.exe $(BUILD)/PieHid64.ini

$(BUILD):
	mkdir -p $@

$(BUILD)/PieHid64.dll: src/shim.c $(LIB_SRC) src/piehid64.def src/*.h | $(BUILD)
	$(WINCC) $(CFLAGS) -shared -o $@ src/shim.c $(LIB_SRC) src/piehid64.def -lhid -lsetupapi $(WINLDFLAGS)

$(BUILD)/jstest.exe: tools/jstest.c $(LIB_SRC) src/*.h | $(BUILD)
	$(WINCC) $(CFLAGS) -o $@ tools/jstest.c $(LIB_SRC) -lhid -lsetupapi $(WINLDFLAGS)

$(BUILD)/rdtest.exe: tools/rdtest.c src/mapper.c src/*.h | $(BUILD)
	$(WINCC) $(CFLAGS) -o $@ tools/rdtest.c src/mapper.c $(WINLDFLAGS)

$(BUILD)/PieHid64.ini: PieHid64.ini | $(BUILD)
	cp $< $@

$(BUILD)/test_mapper: tests/test_mapper.c src/mapper.c src/mapper.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tests/test_mapper.c src/mapper.c

test: $(BUILD)/test_mapper
	./$(BUILD)/test_mapper

clean:
	rm -rf $(BUILD)

.PHONY: all test clean
