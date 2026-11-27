CXX ?= g++
CXXFLAGS ?= -O2 -g
FLAGS = -std=c++17 -fPIC -fvisibility=hidden -Wall -Wextra -Werror -shared

all: build/vphysics_srv.so build/gmsv_wallbugfix_linux64.dll

# Linked with $(CC) and no tier0, so its only dependency is libc (see shim.cpp).
build/vphysics_srv.so: src/shim.cpp
	@mkdir -p build
	$(CC) $(CXXFLAGS) $(FLAGS) -x c++ -fno-exceptions -fno-rtti -Wl,-soname,vphysics_srv.so -o $@ src/shim.cpp

build/gmsv_wallbugfix_linux64.dll: src/wallbugfix.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(FLAGS) -o $@ src/wallbugfix.cpp -ldl

test: all
	python3 -I tests/test_shim.py

clean:
	rm -rf build

.PHONY: all test clean
