NAME := $(shell basename $(PWD))
export MODULE := M5

SRCS   := mymalloc.c start.c $(wildcard tests/*.c)
CFLAGS := -I.
LDFLAGS += -pthread

all: $(NAME) check

check:
	gcc -DFREESTANDING -I. \
	    -ffreestanding -static -nostdlib -nostartfiles -no-pie \
	    -o malloc-check *.c && \
	        rm -f malloc-check

include ../oslab.mk
