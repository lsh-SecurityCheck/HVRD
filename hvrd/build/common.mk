# Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511
# Hitachi Confidential

KERNVER=$(shell uname -r)
KERNVERPRI=`uname -r | cut -f 1 -d -`
ARCH:=$(shell /bin/uname -m)

HVR_VERSION :=1.1.150.0
HVR_VVRR :=01-02
HVR_RELEASE :=`echo ${KERNVER} | sed -e "s/.${ARCH}//g" | sed  -e "s/-/_/g"`
