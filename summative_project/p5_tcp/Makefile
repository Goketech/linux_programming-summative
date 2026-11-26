# Project 5 - Concurrent TCP event registration
CC     ?= gcc
CFLAGS  = -Wall -Wextra -O2 -pthread
PORT   ?= 8080

.PHONY: all tsan test demo evidence clean reset

all: server client

server: server.c common.h
	$(CC) $(CFLAGS) -o server server.c

client: client.c common.h
	$(CC) $(CFLAGS) -o client client.c

# ThreadSanitizer build of the server (data-race detector)
server_tsan: server.c common.h
	$(CC) -Wall -Wextra -O1 -g -fsanitize=thread -pthread -o server_tsan server.c
tsan: server_tsan

# Full scenario demo + race tests; logs go to ../evidence/p5/
test demo evidence: all server_tsan
	bash tests/demo.sh

run-server: server
	./server $(PORT)

reset:
	rm -f registrations.txt

clean:
	rm -f server client server_tsan registrations.txt
