#include "runner.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
typedef struct {
    int fd;
    char data[65536];
    size_t used;
} input;
/* Return 1 for a complete frame, zero on timeout, negative on errors. Bytes
 * following LF stay buffered so pipelined commands keep their boundaries. */
static int frame(input *in, int timeout, run_config *cfg, int *command) {
    char *lf = memchr(in->data, '\n', in->used);
    if (!lf) {
        if (in->used == sizeof in->data)
            return -1;
        struct pollfd p = {.fd = in->fd, .events = POLLIN};
        int rc = poll(&p, 1, timeout);
        if (rc < 0)
            return errno == EINTR ? 0 : -2;
        if (!rc)
            return 0;
        ssize_t n = recv(in->fd, in->data + in->used, sizeof in->data - in->used, 0);
        if (n < 0 && errno == EINTR)
            return 0;
        if (n <= 0)
            return !n && in->used ? -1 : -2;
        lf = memchr(in->data + in->used, '\n', (size_t)n);
        in->used += (size_t)n;
        if (!lf)
            return in->used == sizeof in->data ? -1 : 0;
    }
    size_t length = (size_t)(lf - in->data);
    *command = proto_parse(in->data, length, cfg);
    in->used -= length + 1;
    memmove(in->data, lf + 1, in->used);
    return 1;
}
static int control(void *arg, int timeout) {
    run_config ignored;
    int command;
    int rc = frame(arg, timeout, &ignored, &command);
    if (rc != 1)
        return rc;
    return command == COMMAND_STOP ? 1 : -1;
}
static void serve_client(int fd) {
    int write_fd = dup(fd);
    if (write_fd < 0)
        return;
    FILE *out = fdopen(write_fd, "w");
    if (!out) {
        close(write_fd);
        return;
    }
    input in = {.fd = fd};
    plat_info_t info;
    int rc = plat_info(&info);
    if (rc)
        proto_error(out, "platform", strerror(rc));
    else if (!proto_hello(out, &info)) {
        run_config cfg;
        int command;
        do {
            rc = frame(&in, -1, &cfg, &command);
        } while (rc == 0);
        if (rc == -1 || (rc == 1 && (command == BAD_FRAME || command == COMMAND_STOP)))
            proto_error(out, "protocol", "expected a valid start frame");
        else if (rc == 1 && command == BAD_CONFIG)
            proto_error(out, "config", "invalid or missing start parameters");
        else if (rc == 1)
            run_measurement(out, &cfg, control, &in);
    }
    fclose(out);
}
int main(int argc, char **argv) {
    const char *bind_host = NULL, *port = "7878";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc)
            port = argv[++i];
        else if (!strcmp(argv[i], "--bind") && i + 1 < argc)
            bind_host = argv[++i];
        else {
            fprintf(stderr, "Usage: %s [--bind ADDRESS] [--port PORT]\n", argv[0]);
            return !strcmp(argv[i], "--help") ? 0 : 2;
        }
    }
    signal(SIGPIPE, SIG_IGN);
    struct addrinfo hints = {.ai_family = AF_INET,
                             .ai_socktype = SOCK_STREAM,
                             .ai_flags = AI_PASSIVE | AI_NUMERICSERV},
                    *list;
    int rc = getaddrinfo(bind_host, port, &hints, &list);
    if (rc) {
        fprintf(stderr, "%s\n", gai_strerror(rc));
        return 1;
    }
    int fd = socket(list->ai_family, list->ai_socktype, list->ai_protocol);
    int on = 1;
    if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) ||
        bind(fd, list->ai_addr, list->ai_addrlen) || listen(fd, 8)) {
        perror("listen");
        return 1;
    }
    freeaddrinfo(list);
    fprintf(stderr, "qtl-agent listening on %s:%s\n", bind_host ? bind_host : "0.0.0.0", port);
    for (;;) {
        int client = accept(fd, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            return 1;
        }
        serve_client(client);
        close(client);
    }
}
