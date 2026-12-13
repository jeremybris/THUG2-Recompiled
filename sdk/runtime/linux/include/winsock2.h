// local patch, Linux: Winsock as xdk/xnet.cpp uses it, over BSD sockets. Error codes keep their Windows numbers, which
// the Xbox titles are given.
#pragma once
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <windows.h>

using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
constexpr int SOCKET_ERROR = -1;

enum : int {
    WSAEINTR = 10004, WSAEBADF = 10009, WSAEACCES = 10013, WSAEFAULT = 10014, WSAEINVAL = 10022, WSAEMFILE = 10024,
    WSAEWOULDBLOCK = 10035, WSAEINPROGRESS = 10036, WSAEALREADY = 10037, WSAENOTSOCK = 10038, WSAEDESTADDRREQ = 10039,
    WSAEMSGSIZE = 10040, WSAEPROTOTYPE = 10041, WSAENOPROTOOPT = 10042, WSAEPROTONOSUPPORT = 10043,
    WSAESOCKTNOSUPPORT = 10044, WSAEOPNOTSUPP = 10045, WSAEAFNOSUPPORT = 10047, WSAEADDRINUSE = 10048,
    WSAEADDRNOTAVAIL = 10049, WSAENETDOWN = 10050, WSAENETUNREACH = 10051, WSAENETRESET = 10052,
    WSAECONNABORTED = 10053, WSAECONNRESET = 10054, WSAENOBUFS = 10055, WSAEISCONN = 10056, WSAENOTCONN = 10057,
    WSAESHUTDOWN = 10058, WSAETIMEDOUT = 10060, WSAECONNREFUSED = 10061, WSAEHOSTUNREACH = 10065,
    WSANOTINITIALISED = 10093, WSAHOST_NOT_FOUND = 11001, WSA_IO_PENDING = 997, WSA_IO_INCOMPLETE = 996,
};

inline int WSAGetLastError() {
    switch (errno) {
        case 0: return 0;
        case EINTR: return WSAEINTR;
        case EBADF: return WSAEBADF;
        case EACCES: return WSAEACCES;
        case EFAULT: return WSAEFAULT;
        case EINVAL: return WSAEINVAL;
        case EMFILE: return WSAEMFILE;
#if EWOULDBLOCK != EAGAIN
        case EWOULDBLOCK:
#endif
        case EAGAIN: return WSAEWOULDBLOCK;
        case EINPROGRESS: return WSAEWOULDBLOCK;  // a connect under way reads as on Windows
        case EALREADY: return WSAEALREADY;
        case ENOTSOCK: return WSAENOTSOCK;
        case EDESTADDRREQ: return WSAEDESTADDRREQ;
        case EMSGSIZE: return WSAEMSGSIZE;
        case EPROTOTYPE: return WSAEPROTOTYPE;
        case ENOPROTOOPT: return WSAENOPROTOOPT;
        case EPROTONOSUPPORT: return WSAEPROTONOSUPPORT;
        case EOPNOTSUPP: return WSAEOPNOTSUPP;
        case EAFNOSUPPORT: return WSAEAFNOSUPPORT;
        case EADDRINUSE: return WSAEADDRINUSE;
        case EADDRNOTAVAIL: return WSAEADDRNOTAVAIL;
        case ENETDOWN: return WSAENETDOWN;
        case ENETUNREACH: return WSAENETUNREACH;
        case ENETRESET: return WSAENETRESET;
        case ECONNABORTED: return WSAECONNABORTED;
        case EPIPE:
        case ECONNRESET: return WSAECONNRESET;
        case ENOBUFS: return WSAENOBUFS;
        case EISCONN: return WSAEISCONN;
        case ENOTCONN: return WSAENOTCONN;
        case ESHUTDOWN: return WSAESHUTDOWN;
        case ETIMEDOUT: return WSAETIMEDOUT;
        case ECONNREFUSED: return WSAECONNREFUSED;
        case EHOSTUNREACH: return WSAEHOSTUNREACH;
        default: return WSAEINVAL;
    }
}

struct WSADATA {
    unsigned short wVersion, wHighVersion;
};
#ifndef MAKEWORD
#define MAKEWORD(a, b) ((unsigned short)(((a) & 0xFF) | (((b) & 0xFF) << 8)))
#endif
inline int WSAStartup(unsigned short, WSADATA*) { return 0; }
inline int closesocket(SOCKET s) { return close(s); }

constexpr int WSA_OPERATION_ABORTED = 995;
using u_long = unsigned long;
// ioctlsocket's two commands by their Windows numbers, as the titles pass them
#undef FIONBIO
#undef FIONREAD
#define FIONBIO 0x8004667Eu
#define FIONREAD 0x4004667Fu
inline int ioctlsocket(SOCKET s, long cmd, u_long* value) {
    if (uint32_t(cmd) == FIONBIO) {
        int flags = fcntl(s, F_GETFL, 0);
        return fcntl(s, F_SETFL, *value ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
    }
    if (uint32_t(cmd) == FIONREAD) {
        int n = 0;
        int r = ioctl(s, 0x541B, &n);  // Linux' FIONREAD
        *value = u_long(n);
        return r;
    }
    errno = EINVAL;
    return -1;
}
// lengths are int in Winsock
inline int getsockname(SOCKET s, sockaddr* a, int* len) {
    socklen_t n = socklen_t(*len);
    int r = getsockname(s, a, &n);
    *len = int(n);
    return r;
}
inline SOCKET accept(SOCKET s, sockaddr* a, int* len) {
    socklen_t n = socklen_t(*len);
    SOCKET r = accept(s, a, &n);
    *len = int(n);
    return r;
}
inline ssize_t recvfrom(SOCKET s, char* buf, int size, int flags, sockaddr* a, int* len) {
    socklen_t n = socklen_t(*len);
    ssize_t r = recvfrom(s, static_cast<void*>(buf), size_t(size), flags, a, &n);
    *len = int(n);
    return r;
}
// socket options by their Windows numbers; false for one Linux has no match for
inline bool WinSockOpt(int& level, int& name) {
    if (level == 0xFFFF) {
        level = SOL_SOCKET;
        switch (name) {
            case 0x0004: name = SO_REUSEADDR; return true;
            case 0x0008: name = SO_KEEPALIVE; return true;
            case 0x0020: name = SO_BROADCAST; return true;
            case 0x0080: name = SO_LINGER; return true;
            case 0x1001: name = SO_SNDBUF; return true;
            case 0x1002: name = SO_RCVBUF; return true;
            case 0x1007: name = SO_ERROR; return true;
            default: return false;
        }
    }
    return level == IPPROTO_TCP && name == 1;  // TCP_NODELAY
}
inline int getsockopt(SOCKET s, int level, int name, char* value, int* len) {
    socklen_t n = socklen_t(*len);
    int r = getsockopt(s, level, name, static_cast<void*>(value), &n);
    *len = int(n);
    return r;
}
