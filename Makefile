# Developers only: players use the ready-made zip in release/.
CXX   = x86_64-w64-mingw32-g++-posix
CORE  = archive convert install json log physics skeleton texture vrm wmb
FLAGS = -std=c++20 -O2 -Wall -Wextra -Wno-misleading-indentation
H     = $(wildcard src/*.h)
all: build/dinput8.dll build/convert_test
build/win/%.o: src/%.cpp $(H)
	@mkdir -p build/win
	$(CXX) $(FLAGS) -c -o $@ $<
build/nat/%.o: src/%.cpp $(H)
	@mkdir -p build/nat
	g++ $(FLAGS) -g1 -fsanitize=address,undefined -c -o $@ $<
build/win/version.res: src/version.rc
	@mkdir -p build/win
	x86_64-w64-mingw32-windres -O coff $< $@
build/dinput8.dll: $(CORE:%=build/win/%.o) build/win/dllmain.o build/win/version.res src/dinput8.def
	$(CXX) -shared -static -s -o $@ $^ -lole32 -lwindowscodecs -luuid -lcomctl32 -lgdi32 -luser32
# Native build of the converter with memory checking, used by tests/.
build/convert_test: $(CORE:%=build/nat/%.o) tests/convert_test.cpp
	g++ $(FLAGS) -g1 -fsanitize=address,undefined -Isrc -o $@ $^
