LLVM_CONFIG = llvm-config
CLANG = clang
CXX = clang++
OPT = opt
LLVM_LINK = llvm-link
STRIP = strip

CXXFLAGS = `$(LLVM_CONFIG) --cxxflags` -fPIC -shared -O3 -g
LDFLAGS = `$(LLVM_CONFIG) --ldflags --system-libs --libs all` -g

PASS_NAME = motion-lock
PASS_SO = $(PASS_NAME).so

all: example.obfuscated

# Pass needs lodepng linked in for compile-time motion blob generation
$(PASS_SO): $(PASS_NAME).cpp lodepng.cpp lodepng.h
	$(CXX) $(CXXFLAGS) -o $@ $(PASS_NAME).cpp lodepng.cpp $(LDFLAGS)

# PNG helper bitcode (compiled separately, not obfuscated)
lodepng.bc: lodepng.cpp lodepng.h
	$(CXX) -O2 -emit-llvm -c -o $@ lodepng.cpp

motion_runtime.bc: motion_runtime.cpp lodepng.h
	$(CXX) -O2 -emit-llvm -c -o $@ motion_runtime.cpp

# Compile example.c to IR
example.ll: example.c
	$(CLANG) -O0 -emit-llvm -S -o $@ $<

# Run obfuscation pass
obfuscated.bc: example.ll $(PASS_SO)
	$(OPT) -load-pass-plugin=./$(PASS_SO) -passes=motion-lock -o $@ $<

# Link all IR together
linked.bc: obfuscated.bc lodepng.bc motion_runtime.bc
	$(LLVM_LINK) $^ -o $@

# Whole-program optimization on linked IR
example.obfuscated.bc: linked.bc
	$(OPT) -O2 -o $@ $<

example.obfuscated.ll: example.obfuscated.bc
	llvm-dis $< -o $@

# Final binary
example.obfuscated: example.obfuscated.bc
	$(CXX) -O2 $< -o $@

test: example.obfuscated
	./tests/license_checker.sh ./example.obfuscated

dist/motion-checker: example.obfuscated
	mkdir -p dist
	cp $< $@
	$(STRIP) $@

challenge: test dist/motion-checker
	./tests/license_checker.sh ./dist/motion-checker

clean:
	rm -f $(PASS_SO) *.o *.bc
	rm -f example.obfuscated.ll example.obfuscated
	rm -f example.ll
	rm -rf dist

.PHONY: all test challenge clean
