# RINGSIDE: make            builds build/disc/ringside.cue
# PSN00BSDK: where the SDK is; REGION: america or europe
PSN00BSDK ?= /opt/psn00bsdk
REGION ?= america
CC = mipsel-linux-gnu-gcc
INC = $(PSN00BSDK)/include/libpsn00b
LIB = $(PSN00BSDK)/lib/libpsn00b
B = build
CFLAGS = -march=r3000 -mtune=r3000 -mabi=32 -msoft-float -mno-abicalls -fno-pic -G0 -ffreestanding -nostdinc \
  -isystem $(INC) -isystem $(shell $(CC) -print-file-name=include) -I$(B)/gen -Isrc -O2 -std=gnu17 -Wall -Wextra \
  -Wno-unused-parameter -Wno-cast-function-type -ffunction-sections -fdata-sections $(EXTRA)
OBJS = $(addprefix $(B)/,main.o match.o ai.o gfx.o snd.o data.o blobs.o)
LIBS = $(foreach l,psxgpu psxgte psxspu psxetc psxapi c,$(LIB)/release/lib$(l)_exe_nogprel.a) $(shell $(CC) -print-libgcc-file-name)

all: $(B)/disc/ringside.cue

$(B)/gen/data.h: $(wildcard tools/*.py) models/wrestlers.py
	python3 tools/bake.py $(B)/gen
$(B)/gen/data.c $(B)/gen/blobs.S: $(B)/gen/data.h ;

$(B)/%.o: src/%.c $(wildcard src/*.h) $(B)/gen/data.h
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/data.o: $(B)/gen/data.c
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/blobs.o: $(B)/gen/blobs.S
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/ringside.elf: $(OBJS)
	$(CC) -nostdlib -static -G0 -Wl,-n -Wl,--gc-sections -Wl,--no-warn-mismatch -T $(LIB)/ldscripts/exe.ld -o $@ \
	  $(OBJS) -Wl,--start-group $(LIBS) -Wl,--end-group

$(B)/disc/ringside.cue: $(B)/ringside.elf tools/disc.py
	python3 tools/disc.py $< $(B)/disc $(PSN00BSDK)/bin/mkpsxiso $(REGION)

clean:
	rm -rf $(B)
.PHONY: all clean
