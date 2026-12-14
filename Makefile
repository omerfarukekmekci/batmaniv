all: checkmakefiles
	cd src && $(MAKE)

clean: checkmakefiles
	cd src && $(MAKE) clean

cleanall: checkmakefiles
	cd src && $(MAKE) MODE=release clean
	cd src && $(MAKE) MODE=debug clean
	rm -f src/Makefile

checkmakefiles:
	@if [ ! -f src/Makefile ]; then \
	echo; \
	echo "======================================================================="; \
	echo "src/Makefile does not exist. Build the project once in the IDE"; \
	echo "(Project > Build Project) so that it generates src/Makefile."; \
	echo "======================================================================="; \
	echo; \
	exit 1; \
	fi
