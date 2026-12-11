CC = clang
CXX = clang++
CFLAGS = -O3 -mcpu=native -pthread
CXXFLAGS = -O3 -std=c++17 -fobjc-arc

all: lychrel_engine lychrel_metal

lychrel_engine: lychrel_engine.c
	$(CC) $(CFLAGS) $< -o $@ -lm

lychrel_metal: lychrel_metal_host.mm
	$(CXX) $(CXXFLAGS) -framework Metal -framework Foundation $< -o $@

clean:
	rm -f lychrel_engine lychrel_metal
