# Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511

BUILDROOT := $(CURDIR)

KERNVER=$(shell uname -r)
KERNVERPRI=`uname -r | cut -f 1 -d -`
ARCH:=$(shell /bin/uname -m)

LIBHVRDL_VERSION :=1.1.150.0
LIBHVRDL_VVRR :=01-02
LIBHVRDL_RELEASE :=`echo ${KERNVER} | sed -e "s/.${ARCH}//g" | sed  -e "s/-/_/g"`

NAME :=  libhvrdl

.PHONY: all clean prepare

all:
	echo "%_topdir	"${CURDIR} > ~/.rpmmacros
	echo "%_libhvrdl_version	"${LIBHVRDL_VERSION} >> ~/.rpmmacros
	echo "%_libhvrdl_vvrr	"${LIBHVRDL_VVRR} >> ~/.rpmmacros
	echo "%_libhvrdl_release	"${LIBHVRDL_RELEASE} >> ~/.rpmmacros
	echo "%_libhvrdl_kernver	`echo ${KERNVER}`" >> ~/.rpmmacros

	mkdir -p ${BUILDROOT}/${NAME}-${LIBHVRDL_VERSION}
	cp -p ../libhvrdl/libhvrdl.ko ${BUILDROOT}/${NAME}-${LIBHVRDL_VERSION}

	tar zcvf ${BUILDROOT}/SOURCES/libhvrdl-${LIBHVRDL_VERSION}-${LIBHVRDL_RELEASE}.tar.gz -C ${BUILDROOT} ${NAME}-${LIBHVRDL_VERSION}

	rpmbuild -bb ${BUILDROOT}/SPECS/libhvrdl.spec


clean:
	$(RM) $(target)
	$(RM) -rf ${BUILDROOT}/${NAME}-${LIBHVRDL_VERSION}/
	$(RM) -f ${BUILDROOT}/SOURCES/libhvrdl-${LIBHVRDL_VERSION}-${LIBHVRDL_RELEASE}.tar.gz
	$(RM) -rf ${BUILDROOT}/BUILD/${NAME}-${LIBHVRDL_VERSION}/
	$(RM) -rf ${BUILDROOT}/BUILDROOT
	$(RM) -rf ${BUILDROOT}/RPMS/*
