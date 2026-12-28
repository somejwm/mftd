# Convenience targets for GNU Make. See README.md for native CMake commands.
.PHONY: all test package
all:
	cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
	cmake --build build --config Release
test: all
	ctest --test-dir build -C Release --output-on-failure
package: test
	cd build && cpack -C Release
