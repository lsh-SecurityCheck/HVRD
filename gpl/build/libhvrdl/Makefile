# Makefile
# Copyright (C) 2024, 2025, Hitachi, Ltd.
# This program is free software; you can redistribute it and/or
# modify it under the terms of the GNU General Public License
# as published by the Free Software Foundation; either version 2
# of the License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.


kernel-ver ?= $(shell uname -r)
kernel-src ?= /lib/modules/$(kernel-ver)/build

obj-m := libhvrdl.o
libhvrdl-objs += libhvrdl_module.o

all:
	$(MAKE) -C $(kernel-src) M=$(CURDIR)
	$(MAKE) -C ../package

clean:
	$(MAKE) -C $(kernel-src) M=$(CURDIR) clean
	$(MAKE) -C ../package clean
