/* Writes down every attempt a program makes to reach beyond this computer, for release checks.
 *
 *   cc -shared -fPIC -O2 -o netwatch.so netwatch.c -ldl
 *   NETWATCH_LOG=/path/log LD_PRELOAD=/path/netwatch.so program ...
 *
 * One line per attempt: "<pid> connect <address>", "<pid> send <address>", "<pid> lookup <name>", and
 * "<pid> listen <address>" for a port opened to other computers. Addresses of this computer itself
 * (127.x, ::1, local sockets) are not written down. The call then goes on as it would have.
 * Limits: it sees programs that use the C library the usual way, which Python, Qt and llama-server do;
 * a program built without it (some Go programs) passes unseen.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void note(const char *what, const char *detail) {
    const char *path = getenv("NETWATCH_LOG");
    if (!path || !*path) return;
    int fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return;
    char line[400];
    int length = snprintf(line, sizeof line, "%d %s %s\n", (int)getpid(), what, detail);
    if (length > 0 && write(fd, line, (size_t)(length < (int)sizeof line ? length : (int)sizeof line - 1)) < 0) { /* nothing to do about it */ }
    close(fd);
}

/* 1 when the address is this computer (or not an internet address at all); fills text otherwise. */
static int here(const struct sockaddr *address, char *text, size_t size, int listening) {
    if (!address) return 1;
    if (address->sa_family == AF_INET) {
        const struct sockaddr_in *in = (const struct sockaddr_in *)address;
        unsigned long host = ntohl(in->sin_addr.s_addr);
        if ((host >> 24) == 127 || (!listening && host == 0)) return 1;
        char name[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, &in->sin_addr, name, sizeof name);
        snprintf(text, size, "%s:%d", name, ntohs(in->sin_port));
        return 0;
    }
    if (address->sa_family == AF_INET6) {
        const struct sockaddr_in6 *in = (const struct sockaddr_in6 *)address;
        if (IN6_IS_ADDR_LOOPBACK(&in->sin6_addr) || (!listening && IN6_IS_ADDR_UNSPECIFIED(&in->sin6_addr))) return 1;
        if (IN6_IS_ADDR_V4MAPPED(&in->sin6_addr) && in->sin6_addr.s6_addr[12] == 127) return 1;
        char name[INET6_ADDRSTRLEN] = "";
        inet_ntop(AF_INET6, &in->sin6_addr, name, sizeof name);
        snprintf(text, size, "[%s]:%d", name, ntohs(in->sin6_port));
        return 0;
    }
    return 1;
}

int connect(int fd, const struct sockaddr *address, socklen_t length) {
    static int (*real)(int, const struct sockaddr *, socklen_t);
    if (!real) real = (int (*)(int, const struct sockaddr *, socklen_t))dlsym(RTLD_NEXT, "connect");
    char text[128];
    if (!here(address, text, sizeof text, 0)) note("connect", text);
    return real(fd, address, length);
}

ssize_t sendto(int fd, const void *data, size_t size, int flags, const struct sockaddr *address, socklen_t length) {
    static ssize_t (*real)(int, const void *, size_t, int, const struct sockaddr *, socklen_t);
    if (!real) real = (ssize_t (*)(int, const void *, size_t, int, const struct sockaddr *, socklen_t))dlsym(RTLD_NEXT, "sendto");
    char text[128];
    if (!here(address, text, sizeof text, 0)) note("send", text);
    return real(fd, data, size, flags, address, length);
}

int bind(int fd, const struct sockaddr *address, socklen_t length) {
    static int (*real)(int, const struct sockaddr *, socklen_t);
    if (!real) real = (int (*)(int, const struct sockaddr *, socklen_t))dlsym(RTLD_NEXT, "bind");
    char text[128];
    int port = address && address->sa_family == AF_INET ? ntohs(((const struct sockaddr_in *)address)->sin_port)
             : address && address->sa_family == AF_INET6 ? ntohs(((const struct sockaddr_in6 *)address)->sin6_port) : 0;
    /* Port 0 is how a program picks its own outgoing port; a named port open to every address is a server others can reach. */
    if (port && !here(address, text, sizeof text, 1)) note("listen", text);
    return real(fd, address, length);
}

int getaddrinfo(const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **result) {
    static int (*real)(const char *, const char *, const struct addrinfo *, struct addrinfo **);
    if (!real) real = (int (*)(const char *, const char *, const struct addrinfo *, struct addrinfo **))dlsym(RTLD_NEXT, "getaddrinfo");
    if (node && *node && strcmp(node, "localhost") && strncmp(node, "127.", 4) && strcmp(node, "::1") && strcmp(node, "0.0.0.0") && strcmp(node, "::")) {
        struct in_addr four;
        struct in6_addr six;
        /* A written-out address needs no lookup; connect() reports it if it is used. */
        if (inet_pton(AF_INET, node, &four) != 1 && inet_pton(AF_INET6, node, &six) != 1) note("lookup", node);
    }
    return real(node, service, hints, result);
}
