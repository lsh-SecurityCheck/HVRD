# Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511
# Hitachi Confidential

GZIP := gzip

manfiles := $(notdir $(wildcard ./*.txt))
targets := $(manfiles:.txt=.gz)

# man_override_dateに日付(例:「2025/1/12」)を記述することで
# 生成されるmanの日付を指定できる
override_date := $(shell cat man_override_date)
ifeq ($(override_date),)
	month_year=$(shell LANG=C date "+%B %Y")
else
	month_year=$(shell LANG=C date "+%B %Y" -d $(override_date))
endif


.PHONY: all clean

%.gz : %.txt
	sed -e "s/%%MONTH_YEAR%%/$(month_year)/" $(<) | $(GZIP) -c > $(@)

all: $(targets)

clean:
	$(RM) $(targets)
