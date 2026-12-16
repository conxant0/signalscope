CC = gcc
CFLAGS = -Wall -Wextra -std=c11
TARGET = signalscope-server
SRCS = $(wildcard *.c)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRCS) $(wildcard *.h)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRCS) -lm

clean:
	rm -f $(TARGET) *.o
