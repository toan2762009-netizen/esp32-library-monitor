CXX      := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -Werror -Wpedantic -O2
INCLUDES := -I../firmware/library_monitor_station
TARGET   := test_math
SRC      := test_math.cpp
DEPS     := ../firmware/library_monitor_station/config.h \
            ../firmware/library_monitor_station/signal_processing.h \
            ../firmware/library_monitor_station/scoring.h

.PHONY: all build test clean

all: build

build: $(TARGET)

$(TARGET): $(SRC) $(DEPS)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -o $(TARGET) $(SRC) -lm

test: build
	./$(TARGET)

clean:
	rm -f $(TARGET)
