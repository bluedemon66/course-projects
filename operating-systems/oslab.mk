# Shared local build rules adapted from the NJU OS2026 course framework.
# Run make from an individual lab directory.
.DEFAULT_GOAL := all

SRCS ?= $(shell find . -maxdepth 1 -name "*.c")
DEPS := $(shell find . -maxdepth 1 -name "*.h") $(SRCS) ../testkit/testkit.h ../testkit/testkit.c
CFLAGS += -O2 -std=gnu2x -ggdb -Wall -I../testkit

.PHONY: all clean

$(NAME): $(DEPS)
	$(CC) $(CFLAGS) $(SRCS) ../testkit/testkit.c -o $@ $(LDFLAGS)

lib$(NAME).so: $(DEPS)
	$(CC) -fPIC -shared $(CFLAGS) $(SRCS) -o $@ $(LDFLAGS)

clean:
	rm -f lib$(NAME).so $(NAME)
