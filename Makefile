CXX = c++
CXXFLAGS = -std=c++17 -O3 -DNDEBUG -Wall -Wextra -Iinclude
# Portable fallback: make PORTABLE=1 engine
ifeq ($(PORTABLE),1)
  CXXFLAGS = -std=c++17 -O2 -DNDEBUG -Wall -Wextra -Iinclude
else
  CXXFLAGS += -march=native
endif
LDFLAGS = -pthread

ENGINE_SRCS = src/board.cpp src/movegen.cpp src/eval.cpp src/nnue.cpp src/tt.cpp src/search.cpp src/book.cpp src/uci.cpp src/main.cpp
STUB_SRCS = src/board.cpp src/movegen.cpp src/main_stub.cpp

.PHONY: all engine stub test web clean

all: engine

engine: $(ENGINE_SRCS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o netmate $(ENGINE_SRCS)

stub: $(STUB_SRCS)
	$(CXX) $(CXXFLAGS) -o perft_stub $(STUB_SRCS)

TEST_WORKERS ?= 8
test: engine stub
	./perft_stub
	python3 tests/test_ownbook.py
	python3 tests/bench_tactics.py --movetime 500 --workers $(TEST_WORKERS) --hash 128

web: engine
	cd "$(CURDIR)" && .venv/bin/python web/app.py

clean:
	rm -f netmate ce perft_stub *.o src/*.o
