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
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config.h"
#include "llama/simple_llama_chat.h"
#include "json/simple_json.h"

__attribute__((unused)) static _Atomic int client_num = 0;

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
    // allow the socket to be reused immediately after the server is closed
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

/********************** we need to create threads here **********************/

void *handle_client(void *arg) {
    // TODO: handle the client connection
    int conn = *(int*)arg;
    free(arg);

    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);
    getpeername(conn, (struct sockaddr *)&addr, &addr_len);
    printf("Client connected from: %s:%d\n",
           inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));

    int id = atomic_fetch_add(&client_num, 1);
    char client_name[64];
    snprintf(client_name, sizeof(client_name), "client_%d", id);
    add_chat_user(client_name);

    // TODO: infinite loop to receive messages from the client
    //       if any, process the message and send a response
    create_json_object(client_name);
    char buf[1024];
    while (1) {
        ssize_t n = recv(conn, buf, sizeof(buf) - 1, 0);
        if (n <= 0) {
            printf("Client %s:%d closed the connection.\n",
                   inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));
            break;
        }
        buf[n] = '\0';

        if (parse_json(client_name, buf) != 0) {
            fprintf(stderr, "Invalid JSON received\n");
            destroy_json_object(client_name);
            continue;
        }

        const char *token = get_json_value_str(client_name, "token");
        int eog = get_json_value_bool(client_name, "eog");
        assert(eog == 1);

        quest_for_response(conn, client_name, token);
        printf("\n");
    }

    // TODO: if the client disconnects, close the connection and free resources
    close(conn);
    destroy_json_object(client_name);
    remove_chat_user(client_name);
    printf("Connection to %s:%d has been closed.\n",
           inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));
    return NULL;
}

/********************** we need to create threads here **********************/

int main(int argc, char *argv[]) {
    // initialize llama.cpp
    if (initialize_llama_chat(argc, argv) != 0) {
        fprintf(stderr, "Failed to initialize llama server.\n");
        return 1;
    }

    // TODO: create a socket file descriptor for the server socket
    int server_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket < 0) {
        perror("socket");
        return 1;
    }

    // NOTE: this shouldn't be discarded to reuse the address and port
    set_socket_reusable(server_socket);

    // bind the socket to an address and port and start listening
    bind_socket_addr_port(server_socket, SERVER_ADDR, SERVER_PORT);
    listen_socket(server_socket);
    printf("The server has been started, listening on: %s:%d\n", SERVER_ADDR,
           SERVER_PORT);

    while (1) {
        // TODO: accept a new incoming connection
        // THINK: why we need to allocate memory on the heap for
        //        the client socket
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);
        int *client_socket = (int*)malloc(sizeof(int));
        if (!client_socket) {
            perror("malloc");
            continue;
        }
        *client_socket = accept(server_socket, (struct sockaddr *)&client_addr, &addr_len);
        if (*client_socket < 0) {
            perror("accept");
            free(client_socket);
            continue;
        }
        printf("Client connected from: %s:%d\n", 
               inet_ntoa(client_addr.sin_addr), ntohs(client_addr.sin_port));

        // TODO: create a new thread (`handle_client`) to handle the client
        //       you may need to invoke `pthread_detach` to avoid memory leaks
        pthread_t client_thread;
        if (pthread_create(&client_thread, NULL, handle_client, client_socket) != 0) {
            perror("pthread_create");
            close(*client_socket);
            free(client_socket);
            continue;
        }
        pthread_detach(client_thread);
    }

    // close the server socket
    close(server_socket);

    // free llama.cpp resources
    free_llama_chat();
    return 0;
}
