# libhvrdl.spec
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


Name:           libhvrdl
Version:        %{_libhvrdl_version}
Release:        %{_libhvrdl_release}
Summary:        Hitachi Volume Replication Driver for Linux - Library %{_libhvrdl_vvrr}

Group:          System Environment/Drivers
License:        GPLv2
Packager:       Hitachi, Ltd.
Vendor:         Hitachi, Ltd.

Source0:        %{name}-%{version}-%{release}.tar.gz

BuildRoot:      %{_topdir}/%{name}-%{version}-%{release}-root

# BuildRequires:  
# Requires:       

%description
libhvrdl is a library for hvrdl.
Copyright (C) 2024, 2025, Hitachi, Ltd.
This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see
<https://www.gnu.org/licenses/>.


%undefine _debugsource_packages

%prep
%autosetup

%build

%install

#dirs
DRV_DIR=/lib/modules/%{_libhvrdl_kernver}/extra/hitachi/hvrdl

rm -rf ${RPM_BUILD_ROOT}
mkdir -p ${RPM_BUILD_ROOT}${DRV_DIR}

install -m 0744 libhvrdl.ko ${RPM_BUILD_ROOT}${DRV_DIR}/libhvrdl.ko

%pre
# check weak-modules valid
if [ ! -x "/usr/sbin/weak-modules" ]; then
	echo "---- /usr/sbin/weak-modules: No such file or Permission denied." >&2;
	exit 1;
fi


%post
if [ -e "/boot/System.map-`uname -r`" ]; then
	/usr/sbin/depmod -aeF "/boot/System.map-`uname -r`" "`uname -r`" > /dev/null || :
fi

modules=( /lib/modules/%{_libhvrdl_kernver}/extra/hitachi/hvrdl/libhvrdl.ko )
if [ $1 = 1 ]; then
	printf '%s\n' "${modules[@]}"	| /usr/sbin/weak-modules --add-modules --no-initramfs
else
	printf '%s\n' "${modules[@]}"	| /usr/sbin/weak-modules --remove-modules --no-initramfs
fi


%preun
if [ ! -x "/usr/sbin/weak-modules" ]; then
	echo "---- /usr/sbin/weak-modules: No such file or Permission denied." >&2;
	exit 1;
fi


%postun
if [ -e "/boot/System.map-`uname -r`" ]; then
	/usr/sbin/depmod -aF "/boot/System.map-`uname -r`" "`uname -r`" &> /dev/null || :
fi

if [ $1 = 0 ]; then
	modules=( /lib/modules/%{_libhvrdl_kernver}/extra/hitachi/hvrdl/libhvrdl.ko )
	printf '%s\n' "${modules[@]}"	| /usr/sbin/weak-modules --remove-modules --no-initramfs
fi


%files
%defattr(-,root,root,0700)

# kernel modules
/lib/modules/%{_libhvrdl_kernver}/extra/hitachi/hvrdl/libhvrdl.ko

# directories
%defattr(-,root,root,0755)
%dir /lib/modules/%{_libhvrdl_kernver}/extra/hitachi/hvrdl
