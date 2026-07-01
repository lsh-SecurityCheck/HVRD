# Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511
# Hitachi Confidential

target := hvrdl.C.mo hvrdl.utf8.mo

.PHONY: all clean

all: $(target)

hvrdl.C.mo:
	sh gencatalog.sh hvrdl.C.txt > hvrdl.C.msg
	gencat hvrdl.C.mo hvrdl.C.msg

hvrdl.utf8.mo:
	sh gencatalog.sh hvrdl.utf8.txt > hvrdl.utf8.msg
	LANG=ja_JP.UTF-8; gencat hvrdl.utf8.mo hvrdl.utf8.msg

clean:
	$(RM) $(target)
	$(RM) *.msg
