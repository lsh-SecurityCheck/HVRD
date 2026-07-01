

.PHONY: all clean hvrdl_ko libhvrdl_ko commands tools man loc nls daemon package
all: hvrdl_ko commands tools man nls daemon package

hvrdl_ko: libhvrdl_ko
	$(MAKE) -C hvrdl

libhvrdl_ko:
	$(MAKE) -C ../../gpl/build/libhvrdl

commands:
	$(MAKE) -C command

tools:
	$(MAKE) -C tools

man:
	$(MAKE) -C man

nls:
	$(MAKE) -C nls

daemon:
	$(MAKE) -C daemon

package: hvrdl_ko libhvrdl_ko commands tools man loc nls daemon
	$(MAKE) -C package

clean:
	$(MAKE) -C package clean
	$(MAKE) -C daemon clean
	$(MAKE) -C nls clean
	$(MAKE) -C man clean
	$(MAKE) -C tools clean
	$(MAKE) -C command clean
	$(MAKE) -C hvrdl clean
	$(MAKE) -C ../../gpl/build/libhvrdl clean
