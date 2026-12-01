#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>

#define MAX_CLIENTS 64

static volatile sig_atomic_t stop_server = 0;

void handle_stop(int sig) {
    (void)sig;
    stop_server = 1;
}

int main(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_stop;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "/tmp/task31_sock_%lu", (unsigned long)getuid());

    int server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    unlink(addr.sun_path);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    if (listen(server_fd, 16) == -1) {
        perror("listen");
        close(server_fd);
        unlink(addr.sun_path);
        return EXIT_FAILURE;
    }

    printf("Server listening on %s\n", addr.sun_path);
    fflush(stdout);

    struct pollfd fds[MAX_CLIENTS + 1];
    int client_ids[MAX_CLIENTS + 1];
    fds[0].fd = server_fd;
    fds[0].events = POLLIN;
    fds[0].revents = 0;
    client_ids[0] = 0;
    int nfds = 1;
    int next_client_id = 0;

    while (!stop_server) {
        int ready = poll(fds, (nfds_t)nfds, -1);
        if (ready == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("poll");
            break;
        }

        // 1. Обрабатываем данные или отключение от подключённых клиентов
        int i = 1;
        while (i < nfds) {
            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                struct timespec t_start, t_end;
                clock_gettime(CLOCK_MONOTONIC, &t_start);

                char buf[256];
                ssize_t n = read(fds[i].fd, buf, sizeof(buf));
                if (n > 0) {
                    for (ssize_t k = 0; k < n; k++) {
                        buf[k] = (char)toupper((unsigned char)buf[k]);
                    }
                    ssize_t out = 0;
                    while (out < n) {
                        ssize_t w = write(STDOUT_FILENO, buf + out, (size_t)(n - out));
                        if (w == -1) {
                            break;
                        }
                        out += w;
                    }
                    if (buf[n - 1] != '\n') {
                        write(STDOUT_FILENO, "\n", 1);
                    }

                    clock_gettime(CLOCK_MONOTONIC, &t_end);

                    if (client_ids[i] == 1) {
                        printf("[Client #1] Characters printed: %ld\n", (long)n);
                        fflush(stdout);
                    } else if (client_ids[i] == 2) {
                        long long ns = (long long)(t_end.tv_sec - t_start.tv_sec) * 1000000000LL +
                                       (long long)(t_end.tv_nsec - t_start.tv_nsec);
                        printf("[Client #2] Processing time: %.3f ms (%lld ns)\n",
                               (double)ns / 1000000.0, ns);
                        fflush(stdout);
                    }
                } else {
                    close(fds[i].fd);
                    fds[i] = fds[nfds - 1];
                    client_ids[i] = client_ids[nfds - 1];
                    nfds--;
                    continue;
                }
            }
            i++;
        }

        // 2. Принимаем новое подключение
        if (fds[0].revents & POLLIN) {
            int client_fd = accept(server_fd, NULL, NULL);
            if (client_fd != -1) {
                if (nfds < MAX_CLIENTS + 1) {
                    fds[nfds].fd = client_fd;
                    fds[nfds].events = POLLIN;
                    fds[nfds].revents = 0;
                    client_ids[nfds] = ++next_client_id;
                    nfds++;
                } else {
                    close(client_fd);
                }
            }
        }
    }

    for (int i = 0; i < nfds; i++) {
        close(fds[i].fd);
    }
    unlink(addr.sun_path);
    printf("Server stopped.\n");

    return EXIT_SUCCESS;
}
