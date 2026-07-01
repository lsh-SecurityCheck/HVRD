# Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511
# Hitachi Confidential

NLSDIR := $(CURDIR)/../nls

CC := gcc
CFLAGS := -Wall -Wpedantic -Wextra
CFLAGS += -I../include

# P1010118
# P1010119
# P1010126
# P1010131
target := hvrcluster hvrrepli hvrlsdev hvrdevctl hvrperf hvrvol hvrsetparam hvrlsparam

.PHONY: all clean msg_headers

%.o : %.c msg_headers
	$(CC) $(CFLAGS) -c $(<) -o $(@)

all: $(target)

# P1021203
# P1010118 begin
hvrcluster: hvrcluster.o hvrcluster_activate.o \
	hvrcluster_deactivate.o \
	hvrcluster_list.o \
	hvrcluster_status.o \
	hvrcluster_reconnect.o \
	hvr_param_info.o hvr_cmd_common.o \
	hvrvol_setalias.o hvr_nvme_common.o \
	 ../hvrdl/hvr_common_subr.o
hvrrepli: hvrrepli.o hvrrepli_add.o hvrrepli_config.o \
	hvrrepli_create.o hvrrepli_enable.o hvrrepli_online.o \
	hvrrepli_disable.o hvrrepli_remove.o hvrrepli_list.o \
	hvrrepli_offline.o hvrrepli_delete.o hvrrepli_unconfig.o\
	hvrrepli_sync.o hvrrepli_stale.o \
	hvr_param_info.o hvr_cmd_common.o
hvrdevctl: hvrdevctl.o hvrdevctl_blockade.o \
	hvrdevctl_unblockade.o hvrdevctl_list.o \
	hvr_param_info.o hvr_cmd_common.o
hvrperf: hvrperf.o hvr_param_info.o hvr_cmd_common.o
#P1010118 end
#P1010119 begin
hvrlsdev: hvrlsdev.o hvr_nvme_common.o  hvr_param_info.o hvr_cmd_common.o
#P1010350 begin
hvrvol: hvrvol.o hvrvol_setalias.o hvrvol_lsalias.o \
	 hvr_param_info.o hvr_cmd_common.o hvr_nvme_common.o \
	 ../hvrdl/hvr_common_subr.o
#P1010350 end
#P1010119 end
#P1010126 begin
hvrsetparam: hvrsetparam.o hvr_param_info.o hvr_cmd_common.o
#P1010126 end
#P1010131 begin
hvrlsparam: hvrlsparam.o hvr_param_info.o hvr_cmd_common.o
#P1010131 end

msg_headers:
	cat ${NLSDIR}/hvrdl.C.txt > hvrdl.C.tmp
	sh $(NLSDIR)/genheader.sh hvrdl.C.tmp > \
	$(CURDIR)/../include/hvr_cmd_msg.h

clean:
	$(RM) -f $(target)
	$(RM) -f *.o
	$(RM) -f hvrdl.C.tmp
	$(RM) -f $(CURDIR)/../include/hvr_cmd_msg.h
