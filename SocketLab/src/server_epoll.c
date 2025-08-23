/*
 * Copyright (c) 2025 Institute of Parallel And Distributed Systems (IPADS),
 * Shanghai Jiao Tong University (SJTU) Licensed under the Mulan PSL v2. You can
 * use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *     http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY
 * KIND, EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
 * NON-INFRINGEMENT, MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE. See the
 * Mulan PSL v2 for more details.
 */

#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <unistd.h>

#include "config.h"
#include "llama/simple_llama_chat.h"
#include "json/simple_json.h"

#define MAX_EVENTS 10

void send_token(int conn, const char *token) {
    // TODO: convert the token with a specific format
    char msg[1024];
    snprintf(msg, sizeof(msg), "{\"token\": \"%s\", \"eog\": false}", token);

    // TODO: send `message` to the client with file descriptor `conn`
    send(conn, msg, strlen(msg), 0);
}

void send_eog_token(int conn) {
    // TODO: convert the token with a specific format
    char msg[] = "{\"token\": \"\", \"eog\": true}";

    // TODO: send `message` to the client with file descriptor `conn`
    send(conn, msg, strlen(msg), 0);
}

static void set_socket_reusable(int socket) {
    int opt = 1;
    if (setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        perror("setsockopt");
        close(socket);
        exit(EXIT_FAILURE);
    }
}

static void bind_socket_addr_port(int socket, const char *addr, int port) {
    // TODO: bind the server socket to the specified IP address and port
    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(struct sockaddr_in));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(port);
    if (inet_pton(AF_INET, addr, &serv_addr.sin_addr) <= 0) {
        perror("inet_pton");
        close(socket);
        exit(EXIT_FAILURE);
    }

    if (bind(socket, (struct sockaddr*)&serv_addr, sizeof(serv_addr)) == -1) {
        perror("bind");
        close(socket);
        exit(EXIT_FAILURE);
    }
}

static void listen_socket(int socket) {
    // TODO: listen for incoming connections
    if (listen(socket, SOMAXCONN) == -1) {
        perror("listen");
        close(socket);
        exit(EXIT_FAILURE);
    }
}

static void set_nonblocking(int fd) {
    // set the socket to non-blocking mode
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        perror("fcntl(F_GETFL)");
        exit(EXIT_FAILURE);
    }
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        perror("fcntl(F_SETFL)");
        exit(EXIT_FAILURE);
    }
}

static void add_to_epoll(int epoll_fd, int fd) {
    // TODO: add the file descriptor `fd` to the epoll instance `epoll_fd`
    //       for watching input events
    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.fd = fd;
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &ev) < 0) {
        perror("epoll_ctl: add");
        exit(EXIT_FAILURE);
    }
}

/********************** we need to create threads here **********************/

struct quest_args {
    int conn;
    char message[MAX_BUFFER_SIZE];
};

void *handle_response(void *arg) {
    // here we need to call quest and send the response back
    struct quest_args *args = (struct quest_args *)arg;

    // TODO: parse the message and generate a response
    char client_name[64];
    snprintf(client_name, sizeof(client_name), "client_%d", args->conn);

    parse_json(client_name, args->message);
    const char *token = get_json_value_str(client_name, "token");
    int eog = get_json_value_bool(client_name, "eog");
    assert(eog == 1);

    quest_for_response(args->conn, client_name, token);

    // free resources
    free(args);
    return NULL;
}

/********************** we need to create threads here **********************/

int main(int argc, char *argv[]) {
    // initialize llama.cpp
    if (initialize_llama_chat(argc, argv) != 0) {
        fprintf(stderr, "Failed to initialize llama server.\n");
        return 1;
    }

    // TODO: create the server socket
    int server_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket < 0) {
        perror("socket");
        return 1;
    }

    // NOTE: this shouldn't be discarded to reuse the address and port
    set_socket_reusable(server_socket);

    // bind the server socket to the specified port and start listening
    bind_socket_addr_port(server_socket, SERVER_ADDR, SERVER_PORT);
    listen_socket(server_socket);
    printf("Server listening on %s:%d\n", SERVER_ADDR, SERVER_PORT);

    // NOTE: set server socket to non-blocking mode in order to use epoll
    set_nonblocking(server_socket);

    // TODO: create epoll instance
    int epoll_fd = epoll_create1(0);
    if (epoll_fd < 0) {
        perror("epoll_create1");
        close(server_socket);
        return 1;
    }

    add_to_epoll(epoll_fd, server_socket);

    // TODO: implement epoll instance using the logic from the README.md
    struct epoll_event events[MAX_EVENTS];
    while (1) {
        // TODO: wait for epoll events
        int n = epoll_wait(epoll_fd, events, MAX_EVENTS, -1);
        if (n < 0) {
            if (errno == EINTR) continue;
            perror("epoll_wait");
            break;
        }
        // TODO: handle epoll events
        for (int i = 0; i < n; i++) {
            int fd = events[i].data.fd;
            
            if (fd == server_socket) {
                while (1) {
                    struct sockaddr_in client_addr;
                    socklen_t addr_len = sizeof(client_addr);
                    int client_fd = accept(server_socket, (struct sockaddr*)&client_addr, &addr_len);
                    if (client_fd < 0) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            break;
                        } else {
                            perror("accept");
                            break;
                        }
                    }

                    set_nonblocking(client_fd);
                    add_to_epoll(epoll_fd, client_fd);

                    char client_ip[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
                    printf("New connection from %s:%d\n", client_ip, ntohs(client_addr.sin_port));

                    char client_name[64];
                    snprintf(client_name, sizeof(client_name), "client_%d", client_fd);
                    add_chat_user(client_name);

                    create_json_object(client_name);
                }
            } else {
                while (1) {
                    char buf[MAX_BUFFER_SIZE];
                    ssize_t count = recv(fd, buf, sizeof(buf) - 1, 0);
                    if (count < 0) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            break;
                        } else {
                            perror("recv");
                            close(fd);
                            break;
                        }
                    } else if (count == 0) {
                        printf("Client disconnected, fd=%d\n", fd);
                        
                        char client_name[64];
                        snprintf(client_name, sizeof(client_name), "client_%d", fd);
                        
                        destroy_json_object(client_name);
                        remove_chat_user(client_name);

                        epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, NULL);
                        close(fd);
                        break;
                    } else {
                        buf[count] = '\0';
                        struct quest_args* args = (struct quest_args*)malloc(sizeof(struct quest_args));
                        args->conn = fd;
                        strncpy(args->message, buf, MAX_BUFFER_SIZE);
                        pthread_t tid;
                        pthread_create(&tid, NULL, handle_response, args);
                        pthread_detach(tid);
                    }
                }
            }
        }
    }

    // close the server socket
    close(server_socket);
    close(epoll_fd);

    // free llama.cpp resources
    free_llama_chat();
    return 0;
}
