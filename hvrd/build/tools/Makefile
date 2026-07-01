# Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511
# Hitachi Confidential

kernel-ver ?= $(shell uname -r)

CC := gcc
CFLAGS := -Wall -Wpedantic -Wextra
CFLAGS += -I../include

# カーネルヘッダのincludeが必要なソースファイルをgccでコンパイルする時に使用するフラグ
CFLAGS_KERN := -O2 -iwithprefix include -D__KERNEL__ -nostdinc
CFLAGS_KERN += -I../include
CFLAGS_KERN += \
	-I/usr/src/kernels/$(kernel-ver)/arch/x86/include \
	-I/usr/src/kernels/$(kernel-ver)/arch/x86/include/generated \
	-I/usr/src/kernels/$(kernel-ver)/include \
	-I/usr/src/kernels/$(kernel-ver)/arch/x86/include/uapi \
	-I/usr/src/kernels/$(kernel-ver)/arch/x86/include/generated/uapi \
	-I/usr/src/kernels/$(kernel-ver)/include/uapi \
	-I/usr/src/kernels/$(kernel-ver)/include/generated/uapi \
	-include /usr/src/kernels/$(kernel-ver)/include/linux/kconfig.h


target := hvrtrcrpt hvrtrcanaly hvrhamonctl hvrrplanaly hvrdmptrcanaly

.PHONY: all clean

%.o : %.c
	$(CC) $(CFLAGS) -c $(<) -o $(@)

all: $(target)

hvrtrcrpt: hvrtrcrpt.o

hvrtrcanaly: hvrtrcanaly.o hvrtrcanaly_record.o hvrtrcanaly_struct.o

hvrhamonctl: hvrhamonctl.o

hvrrplanaly : hvrrplanaly.o

hvrdmptrcanaly: hvrdmptrcanaly.o hvrtrcanaly_record.o hvrtrcanaly_struct.o

hvrtrcanaly_struct.o:
	gcc -c $(CFLAGS_KERN) hvrtrcanaly_struct.c \
		-D"KBUILD_STR(s)=#s" -D"KBUILD_BASENAME=KBUILD_STR(hvrtrcanaly_struct)" \
		hvrtrcanaly_struct.c

hvrtrcanaly_record.c:
	python ../../../tools/hvrtrcanaly_record_generater.py ./hvrtrcanaly_record.c.template ../../../tools/trace_format.csv ../include/hvr_trace_data.h > ./hvrtrcanaly_record.c

hvrhamonctl.o: hvrhamonctl.c
	$(CC) $(CFLAGS) -I../if/hamon/include -ldl -c $(<) -o $(@)

hvrrplanaly.o:
	$(CC) ../../../tools/hvrrplanaly.c -c $(<) -o $(@)

clean:
	$(RM) -f $(target)
	$(RM) -f *.o
	$(RM) -f hvrtrcanaly_record.c
