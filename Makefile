.PHONY: all
all:
	gcc -std=c11 -Wall -Wextra -o code main.c buddy.c
