/*
 * Xbox Game runtime Library
 *  The host service's wire: one request and its answer over a Unix socket
 *
 * The host is whoever holds the player's Microsoft session outside Wine:
 * Obelisk's Game session, or xodus-service. Both speak xodus-service's
 * protocol (https://github.com/xodus-gaming/xodus): frames of an 8 byte
 * little-endian header, a magic, a type and a payload size, then the payload.
 *
 * Pure C on the C library, with no Wine header: the unix library wraps it
 * and a test on the host includes it.
 *
 * Copyright 2026 Zagrios
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifndef __WINE_XGAMERUNTIME_HOST_WIRE_H
#define __WINE_XGAMERUNTIME_HOST_WIRE_H

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define HOST_FRAME_MAGIC        0x58445358u
#define HOST_FRAME_HEADER_SIZE  8
#define HOST_FRAME_MAX_PAYLOAD  0xffffu

enum host_frame_type
{
    HOST_FRAME_PING               = 1,
    HOST_FRAME_PONG               = 2,
    HOST_FRAME_MSA_TOKEN_REQUEST  = 3,
    HOST_FRAME_MSA_TOKEN_RESPONSE = 4,
};

enum host_result
{
    HOST_OK,
    HOST_UNAVAILABLE,  /* no socket path, nothing listens there, or the connection broke */
    HOST_DENIED,       /* the peer is another account's process */
    HOST_TIMEOUT,
    HOST_INVALID,      /* a request too large for a frame, or an answer that is no frame */
    HOST_TOO_LARGE,    /* the answer does not fit the caller's buffer */
};

/* Where the host listens: the socket Obelisk names for its Game session, else
 * where xodus-service binds its own. Returns 0 when there is none, or when it
 * does not fit a socket address. */
static inline int host_socket_path( const char *named, const char *xdg_runtime_dir, char *path, size_t size )
{
    static const char name[] = "/xodus.sock";
    const char *dir;
    size_t len;

    if (named && named[0])
    {
        if (named[0] != '/' || (len = strlen( named )) >= size) return 0;
        memcpy( path, named, len + 1 );
        return 1;
    }
#ifdef __APPLE__
    (void)xdg_runtime_dir;
    dir = "/tmp";
#else
    if (!(dir = xdg_runtime_dir) || dir[0] != '/') return 0;
#endif
    if ((len = strlen( dir )) + sizeof(name) > size) return 0;
    memcpy( path, dir, len );
    memcpy( path + len, name, sizeof(name) );
    return 1;
}

static inline void host_frame_header( unsigned char header[HOST_FRAME_HEADER_SIZE], uint16_t type, uint16_t size )
{
    header[0] = HOST_FRAME_MAGIC & 0xff;
    header[1] = (HOST_FRAME_MAGIC >> 8) & 0xff;
    header[2] = (HOST_FRAME_MAGIC >> 16) & 0xff;
    header[3] = (HOST_FRAME_MAGIC >> 24) & 0xff;
    header[4] = type & 0xff;
    header[5] = type >> 8;
    header[6] = size & 0xff;
    header[7] = size >> 8;
}

/* Returns 0 for anything but a frame header. */
static inline int host_frame_parse( const unsigned char header[HOST_FRAME_HEADER_SIZE], uint16_t *type, uint16_t *size )
{
    uint32_t magic = header[0] | (header[1] << 8) | (header[2] << 16) | ((uint32_t)header[3] << 24);

    if (magic != HOST_FRAME_MAGIC) return 0;
    *type = header[4] | (header[5] << 8);
    *size = header[6] | (header[7] << 8);
    return 1;
}

static inline uint64_t host_now_ms(void)
{
    struct timespec now;

    clock_gettime( CLOCK_MONOTONIC, &now );
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* Waits until the socket is ready or the deadline passes. */
static inline enum host_result host_wait( int fd, short events, uint64_t deadline )
{
    for (;;)
    {
        struct pollfd pfd = { fd, events, 0 };
        uint64_t now = host_now_ms();
        int ret;

        if (now >= deadline) return HOST_TIMEOUT;
        ret = poll( &pfd, 1, deadline - now > 1000 ? 1000 : (int)(deadline - now) );
        if (ret > 0) return HOST_OK;  /* an error or a hangup shows in the read or write that follows */
        if (ret < 0 && errno != EINTR) return HOST_UNAVAILABLE;
    }
}

static inline int host_same_account( int fd )
{
#if defined(__APPLE__) || defined(__FreeBSD__)
    uid_t uid;
    gid_t gid;

    return !getpeereid( fd, &uid, &gid ) && uid == geteuid();
#elif defined(SO_PEERCRED)
    struct { pid_t pid; uid_t uid; gid_t gid; } peer;
    socklen_t len = sizeof(peer);

    return !getsockopt( fd, SOL_SOCKET, SO_PEERCRED, &peer, &len ) && len == sizeof(peer) && peer.uid == geteuid();
#else
    (void)fd;
    return 0;
#endif
}

/* A connection to the socket at path, which no child process inherits, never
 * blocks and never raises SIGPIPE. Returns -1 and sets *result otherwise. */
static inline int host_connect( const char *path, uint64_t deadline, enum host_result *result )
{
    static const struct timespec pause = { 0, 10 * 1000 * 1000 };
    struct sockaddr_un addr;
    size_t len = strlen( path );
    int fd, flags;

    *result = HOST_UNAVAILABLE;
    if (!len || len >= sizeof(addr.sun_path)) return -1;
    memset( &addr, 0, sizeof(addr) );
    addr.sun_family = AF_UNIX;
    memcpy( addr.sun_path, path, len );

    if ((fd = socket( AF_UNIX, SOCK_STREAM, 0 )) == -1) return -1;
    if (fcntl( fd, F_SETFD, FD_CLOEXEC ) == -1 ||
        (flags = fcntl( fd, F_GETFL )) == -1 || fcntl( fd, F_SETFL, flags | O_NONBLOCK ) == -1)
        goto failed;
#ifdef SO_NOSIGPIPE
    {
        int on = 1;
        if (setsockopt( fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on) ) == -1) goto failed;
    }
#endif

    while (connect( fd, (struct sockaddr *)&addr, sizeof(addr) ) == -1)
    {
        if (errno == EINTR) continue;
        if (errno == EISCONN) break;
        if (errno == EINPROGRESS || errno == EALREADY)
        {
            int error = 0;
            socklen_t size = sizeof(error);

            if ((*result = host_wait( fd, POLLOUT, deadline )) != HOST_OK) goto failed;
            *result = HOST_UNAVAILABLE;
            if (getsockopt( fd, SOL_SOCKET, SO_ERROR, &error, &size ) == -1 || error) goto failed;
            break;
        }
        /* a listener whose queue is full: Linux says so at once */
        if (errno != EAGAIN) goto failed;
        if (host_now_ms() >= deadline)
        {
            *result = HOST_TIMEOUT;
            goto failed;
        }
        nanosleep( &pause, NULL );
    }

    if (!host_same_account( fd ))
    {
        *result = HOST_DENIED;
        goto failed;
    }
    *result = HOST_OK;
    return fd;

failed:
    close( fd );
    return -1;
}

static inline enum host_result host_send( int fd, const void *data, size_t size, uint64_t deadline )
{
    const char *ptr = data;
    enum host_result result;

    while (size)
    {
#ifdef MSG_NOSIGNAL
        ssize_t ret = send( fd, ptr, size, MSG_NOSIGNAL );
#else
        ssize_t ret = send( fd, ptr, size, 0 );
#endif
        if (ret > 0)
        {
            ptr += ret;
            size -= ret;
        }
        else if (ret == -1 && errno == EINTR) continue;
        else if (ret == -1 && (errno == EAGAIN || errno == EWOULDBLOCK))
        {
            if ((result = host_wait( fd, POLLOUT, deadline )) != HOST_OK) return result;
        }
        else return HOST_UNAVAILABLE;
    }
    return HOST_OK;
}

static inline enum host_result host_receive( int fd, void *data, size_t size, uint64_t deadline )
{
    char *ptr = data;
    enum host_result result;

    while (size)
    {
        ssize_t ret = recv( fd, ptr, size, 0 );

        if (ret > 0)
        {
            ptr += ret;
            size -= ret;
        }
        else if (!ret) return HOST_UNAVAILABLE;  /* the host hung up */
        else if (errno == EINTR) continue;
        else if (errno == EAGAIN || errno == EWOULDBLOCK)
        {
            if ((result = host_wait( fd, POLLIN, deadline )) != HOST_OK) return result;
        }
        else return HOST_UNAVAILABLE;
    }
    return HOST_OK;
}

/* Sends one frame to the host that listens at path and reads the frame it
 * answers, within timeout_ms in all. Each exchange has its own connection:
 * nothing is left open between two, and none outlives the call. */
static inline enum host_result host_exchange( const char *path, uint16_t type, const void *payload, uint32_t size,
                                              unsigned int timeout_ms, uint16_t *reply_type, void *reply,
                                              uint32_t capacity, uint32_t *reply_size )
{
    unsigned char header[HOST_FRAME_HEADER_SIZE];
    uint64_t deadline = host_now_ms() + timeout_ms;
    enum host_result result;
    uint16_t answered;
    int fd;

    *reply_type = 0;
    *reply_size = 0;
    if (size > HOST_FRAME_MAX_PAYLOAD) return HOST_INVALID;
    if ((fd = host_connect( path, deadline, &result )) == -1) return result;

    host_frame_header( header, type, size );
    if ((result = host_send( fd, header, sizeof(header), deadline )) != HOST_OK) goto done;
    if (size && (result = host_send( fd, payload, size, deadline )) != HOST_OK) goto done;

    if ((result = host_receive( fd, header, sizeof(header), deadline )) != HOST_OK) goto done;
    if (!host_frame_parse( header, reply_type, &answered ))
    {
        result = HOST_INVALID;
        goto done;
    }
    if (answered > capacity)
    {
        result = HOST_TOO_LARGE;
        goto done;
    }
    if (answered && (result = host_receive( fd, reply, answered, deadline )) != HOST_OK) goto done;
    *reply_size = answered;

done:
    close( fd );
    return result;
}

#endif
