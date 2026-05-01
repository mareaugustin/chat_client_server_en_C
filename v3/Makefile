# Makefile - Version 3
CC     = gcc
CFLAGS = -Wall -Wextra -g

all: server client

server: server.c common.h
	$(CC) $(CFLAGS) -o server server.c

client: client.c
	$(CC) $(CFLAGS) -o client client.c -lpthread

clean:
	rm -f server client
