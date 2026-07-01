# Copyright (C) 2025, Hitachi, Ltd. P-9W16-1511
# Hitachi Confidential

CC := gcc
CFLAGS := -Wall -Wpedantic -Wextra -lpthread
CFLAGS += -I../include
# P1020778 begin
CFLAGS += -I../if/hamon/include
# P1020778 end

target := hvrdaemon

.PHONY: all clean

%.o : %.c
	$(CC) $(CFLAGS) -c $(<) -o $(@)

all: $(target)


hvrdaemon: hvrdaemon.o


clean:
	$(RM) -f $(target)
	$(RM) -f *.o
