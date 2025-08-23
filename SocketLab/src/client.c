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
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config.h"
#include "json/simple_json.h"

__attribute__((unused)) static const char *json_object_name = "llama_client";

void handle_sigint(int signum) {
    (void)signum;
    printf("\nClient interrupted by user.\n");
    exit(0);
}

int connect_to_server() {
    // TODO: create socket file descriptor
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return -1;
    }

    // TODO: set server address with "SERVER_ADDR:SERVER_PORT"
    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(struct sockaddr_in));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(SERVER_PORT);
    if (inet_pton(AF_INET, SERVER_ADDR, &serv_addr.sin_addr) <= 0) {
        perror("inet_pton");
        close(sockfd);
        return -1;
    }

    // TODO: connect to the server
    if (connect(sockfd, (struct sockaddr*)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect");
        close(sockfd);
        return -1;
    }
    printf("Connected to %s:%d\n", SERVER_ADDR, SERVER_PORT);
    return sockfd;
}

char *get_input() {
    // read user input from stdin
    char *input = NULL;
    size_t len = 0;
    ssize_t nread = 0;
    do {
        printf("> ");
        fflush(stdout);
        nread = getline(&input, &len, stdin);
    } while (nread <= 1); // ignore empty input

    // ignore "\n" at the end of the input
    input[nread - 1] = '\0';
    return input;
}

int main() {
    // register SIGINT handler
    signal(SIGINT, handle_sigint);

    // connect to the server
    int sockfd = connect_to_server();
    if (sockfd < 0) {
        return -1;
    }

    // TODO: initialize json object
    create_json_object(json_object_name);

    // TODO: infinite loop to send user input to the server and receive response
    while (1) {
        // TODO: read user input from stdin (not empty)
        char* input = get_input();
        if (!input) {
            printf("\nInput closed, exiting.\n");
            break;
        }

        // TODO: format the input and send it to the server
        char json_str[1024];
        snprintf(json_str, sizeof(json_str), "{\"token\": \"%s\", \"eog\": true}", input);
        free(input);
        ssize_t sent = send(sockfd, json_str, strlen(json_str), 0);
        if (sent < 0) {
            perror("send");
            break;
        }

        // TODO: receive response from the server
        char recv_buf[MAX_BUFFER_SIZE + 1];
        while (1) {
            ssize_t recv_len = recv(sockfd, recv_buf, MAX_BUFFER_SIZE, 0);
            if (recv_len < 0) {
                perror("recv");
                break;
            } else if (recv_len == 0) {
                printf("Server closed then connection.\n");
                break;
            }
            recv_buf[recv_len] = '\0';

            // NOTE: you need to parse the response of a specific format
            parse_json(json_object_name, recv_buf);
            const char* token = get_json_value_str(json_object_name, "token");
            int eog = get_json_value_bool(json_object_name, "eog");
            if (token) {
                printf("%s", token);
            } else {
                printf("[Warning] JSON response missing token field.\n");
            }
            if (eog) {
                printf("\n");
                break;
            }
        }
    }

    destroy_json_object(json_object_name);

    // close socket file descriptor and return
    close(sockfd);
    return 0;
}
