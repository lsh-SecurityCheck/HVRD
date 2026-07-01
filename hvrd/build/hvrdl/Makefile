# Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511
# Hitachi Confidential

kernel-ver ?= $(shell uname -r)
kernel-src ?= /lib/modules/$(kernel-ver)/build

KERNVERPRI:=$(shell /bin/uname -r | cut -f 1 -d -)

libhvrdl_module_symvers := $(CURDIR)/../../../gpl/build/libhvrdl/Module.symvers
raslog_module_symvers := $(CURDIR)/../if/hraslog/Module_symvers/${KERNVERPRI}/Module.symvers

obj-m := hvrdl.o
hvrdl-objs += hvr_module.o
hvrdl-objs += hvr_udp_transport.o 
hvrdl-objs += hvr_tcp_transport.o
hvrdl-objs += hvr_nwk_operation.o
hvrdl-objs += hvr_replication_device.o
hvrdl-objs += hvr_replication_request.o
hvrdl-objs += hvr_error_handle.o
hvrdl-objs += hvr_iodone.o
hvrdl-objs += hvr_rpl_io.o
hvrdl-objs += hvr_rpl_mng.o
hvrdl-objs += hvr_rpl_timer.o
hvrdl-objs += hvr_worker.o
hvrdl-objs += hvr_control.o
hvrdl-objs += hvr_control_method.o
hvrdl-objs += hvr_hvrdl_subr.o
hvrdl-objs += hvr_ioctl_repli.o
hvrdl-objs += hvr_cluster.o
hvrdl-objs += hvr_ioctl_vol.o
hvrdl-objs += hvr_ioctl_devctl.o
hvrdl-objs += hvr_trace.o
hvrdl-objs += hvr_trace_method.o
hvrdl-objs += hvr_perf.o
hvrdl-objs += hvr_hsdlctl_method.o
hvrdl-objs += hvr_hab_main.o
hvrdl-objs += hvr_ioctl_param.o
hvrdl-objs += hvr_open_release.o
hvrdl-objs += hvr_raslog.o
hvrdl-objs += hvr_dsm.o
hvrdl-objs += hvr_service.o
hvrdl-objs += hvr_service_method.o
hvrdl-objs += hvr_ioctl_sync.o


hvrdl-objs += TEST-DEBUG.o

ccflags-y += -I$(src)/../../../gpl/build/libhvrdl/include
ccflags-y += -I$(src)/../include
ccflags-y += -I$(src)/../if/hraslog/include

all: $(libhvrdl_module_symvers)
	$(MAKE) -C $(kernel-src) M=$(CURDIR) KBUILD_EXTRA_SYMBOLS="$(libhvrdl_module_symvers) $(raslog_module_symvers)"

clean:
	$(MAKE) -C $(kernel-src) M=$(CURDIR) clean
