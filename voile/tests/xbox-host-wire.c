/*
 * Tests the wire of the Xbox runtime's host service (dlls/xgameruntime/host_wire.h)
 * against a host played by this program: the bytes of a request, the answers a
 * host may give and the ways it may fail.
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

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../dlls/xgameruntime/host_wire.h"

static int failures;

#define CHECK( condition ) \
    do { if (!(condition)) { failures++; fprintf( stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition ); } } while (0)

/* What the host played here does with the one connection it accepts. */
enum behaviour
{
    ANSWER,          /* reads the request, answers the frame it was told to */
    RAW,             /* reads the request, writes the bytes it was told to and hangs up */
    SILENT,          /* reads the request and answers nothing until the client is gone */
    HANG_UP,         /* hangs up without reading */
};

struct host
{
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    int listener;
    pthread_t thread;
    enum behaviour behaviour;
    uint16_t answer_type;
    const void *answer;
    size_t answer_size;
    /* what it received */
    unsigned char request[HOST_FRAME_HEADER_SIZE + 256];
    size_t request_size;
};

static void read_all( int fd, void *buffer, size_t size, size_t *got )
{
    char *ptr = buffer;

    *got = 0;
    while (*got < size)
    {
        ssize_t ret = read( fd, ptr + *got, size - *got );
        if (ret <= 0) break;
        *got += ret;
    }
}

static void *serve( void *arg )
{
    struct host *host = arg;
    unsigned char header[HOST_FRAME_HEADER_SIZE];
    uint16_t type, size;
    size_t got;
    char byte;
    int fd;

    if ((fd = accept( host->listener, NULL, NULL )) == -1) return NULL;
    if (host->behaviour != HANG_UP)
    {
        read_all( fd, host->request, HOST_FRAME_HEADER_SIZE, &host->request_size );
        if (host->request_size == HOST_FRAME_HEADER_SIZE && host_frame_parse( host->request, &type, &size ) &&
            size <= sizeof(host->request) - HOST_FRAME_HEADER_SIZE)
        {
            read_all( fd, host->request + HOST_FRAME_HEADER_SIZE, size, &got );
            host->request_size += got;
        }
    }
    switch (host->behaviour)
    {
        case ANSWER:
            host_frame_header( header, host->answer_type, host->answer_size );
            if (write( fd, header, sizeof(header) ) != sizeof(header)) break;
            if (host->answer_size && write( fd, host->answer, host->answer_size ) != (ssize_t)host->answer_size) break;
            break;
        case RAW:
            if (write( fd, host->answer, host->answer_size ) != (ssize_t)host->answer_size) break;
            break;
        case SILENT:
            while (read( fd, &byte, 1 ) > 0) /* until the client gives up */;
            break;
        case HANG_UP:
            break;
    }
    close( fd );
    return NULL;
}

static void host_start( struct host *host, const char *directory, enum behaviour behaviour,
                        uint16_t answer_type, const void *answer, size_t answer_size )
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX };

    memset( host, 0, sizeof(*host) );
    host->behaviour = behaviour;
    host->answer_type = answer_type;
    host->answer = answer;
    host->answer_size = answer_size;
    snprintf( host->path, sizeof(host->path), "%s/host.sock", directory );
    unlink( host->path );
    strcpy( addr.sun_path, host->path );
    host->listener = socket( AF_UNIX, SOCK_STREAM, 0 );
    if (host->listener == -1 || bind( host->listener, (struct sockaddr *)&addr, sizeof(addr) ) || listen( host->listener, 1 ))
    {
        perror( "the test's host" );
        exit( 2 );
    }
    pthread_create( &host->thread, NULL, serve, host );
}

static void host_stop( struct host *host )
{
    pthread_join( host->thread, NULL );
    close( host->listener );
    unlink( host->path );
}

static void test_paths(void)
{
    char path[32], longest[200];

    CHECK( host_socket_path( "/run/obelisk/xbox.sock", "/run/user/1000", path, sizeof(path) ) );
    CHECK( !strcmp( path, "/run/obelisk/xbox.sock" ) );
    /* a name that is no absolute path, or that does not fit, names no socket */
    CHECK( !host_socket_path( "xbox.sock", "/run/user/1000", path, sizeof(path) ) );
    memset( longest, 'a', sizeof(longest) - 1 );
    longest[0] = '/';
    longest[sizeof(longest) - 1] = 0;
    CHECK( !host_socket_path( longest, NULL, path, sizeof(path) ) );
    /* without a name, where xodus-service listens */
#ifdef __APPLE__
    CHECK( host_socket_path( NULL, NULL, path, sizeof(path) ) && !strcmp( path, "/tmp/xodus.sock" ) );
    CHECK( host_socket_path( "", "/elsewhere", path, sizeof(path) ) && !strcmp( path, "/tmp/xodus.sock" ) );
#else
    CHECK( host_socket_path( NULL, "/run/user/1000", path, sizeof(path) ) && !strcmp( path, "/run/user/1000/xodus.sock" ) );
    CHECK( !host_socket_path( NULL, NULL, path, sizeof(path) ) );
    CHECK( !host_socket_path( NULL, "relative", path, sizeof(path) ) );
#endif
}

static void test_frames(void)
{
    static const unsigned char expected[] = { 0x58, 0x53, 0x44, 0x58, 0x03, 0x00, 0x34, 0x12 };
    unsigned char header[HOST_FRAME_HEADER_SIZE];
    uint16_t type = 0, size = 0;

    host_frame_header( header, HOST_FRAME_MSA_TOKEN_REQUEST, 0x1234 );
    CHECK( !memcmp( header, expected, sizeof(expected) ) );
    CHECK( host_frame_parse( header, &type, &size ) && type == HOST_FRAME_MSA_TOKEN_REQUEST && size == 0x1234 );
    header[0] ^= 1;
    CHECK( !host_frame_parse( header, &type, &size ) );
}

static void test_exchange( const char *directory )
{
    static const char request[] = "<MSATokenRequest><ClientId>0000000048183522</ClientId><AllowUi>false</AllowUi>"
                                  "<MSAFullTrust>false</MSAFullTrust></MSATokenRequest>";
    static const char answer[] = "<MSATokenResponse><Token>t=user</Token><Expiry>1</Expiry>"
                                 "<DeviceRps>t=device</DeviceRps><DeviceExpiry>2</DeviceExpiry></MSATokenResponse>";
    static const unsigned char not_a_frame[] = { 'H', 'T', 'T', 'P', '/', '1', '.', '1' };
    static const unsigned char half_a_frame[] = { 0x58, 0x53, 0x44, 0x58, 0x04, 0x00, 0x10, 0x00, 'x' };
    uint16_t type = 0xffff;
    uint32_t size = 0xffff;
    char reply[512], small[8];
    struct host host;
    uint64_t started;

    /* a request arrives as one frame, and its answer comes back whole */
    host_start( &host, directory, ANSWER, HOST_FRAME_MSA_TOKEN_RESPONSE, answer, sizeof(answer) - 1 );
    CHECK( host_exchange( host.path, HOST_FRAME_MSA_TOKEN_REQUEST, request, sizeof(request) - 1, 5000,
                          &type, reply, sizeof(reply), &size ) == HOST_OK );
    host_stop( &host );
    CHECK( type == HOST_FRAME_MSA_TOKEN_RESPONSE && size == sizeof(answer) - 1 && !memcmp( reply, answer, size ) );
    CHECK( host.request_size == HOST_FRAME_HEADER_SIZE + sizeof(request) - 1 );
    CHECK( host.request[0] == 0x58 && host.request[1] == 0x53 && host.request[2] == 0x44 && host.request[3] == 0x58 );
    CHECK( host.request[4] == HOST_FRAME_MSA_TOKEN_REQUEST && !host.request[5] );
    CHECK( host.request[6] == ((sizeof(request) - 1) & 0xff) && host.request[7] == ((sizeof(request) - 1) >> 8) );
    CHECK( !memcmp( host.request + HOST_FRAME_HEADER_SIZE, request, sizeof(request) - 1 ) );

    /* a ping carries nothing, and an answer may too: xodus-service fails that way */
    host_start( &host, directory, ANSWER, HOST_FRAME_PONG, NULL, 0 );
    CHECK( host_exchange( host.path, HOST_FRAME_PING, NULL, 0, 5000, &type, reply, sizeof(reply), &size ) == HOST_OK );
    host_stop( &host );
    CHECK( type == HOST_FRAME_PONG && !size && host.request_size == HOST_FRAME_HEADER_SIZE );

    /* an answer larger than the caller's buffer is refused, not cut */
    host_start( &host, directory, ANSWER, HOST_FRAME_MSA_TOKEN_RESPONSE, answer, sizeof(answer) - 1 );
    CHECK( host_exchange( host.path, HOST_FRAME_PING, NULL, 0, 5000, &type, small, sizeof(small), &size ) == HOST_TOO_LARGE );
    host_stop( &host );
    CHECK( !size );

    /* whatever else listens there is no host */
    host_start( &host, directory, RAW, 0, not_a_frame, sizeof(not_a_frame) );
    CHECK( host_exchange( host.path, HOST_FRAME_PING, NULL, 0, 5000, &type, reply, sizeof(reply), &size ) == HOST_INVALID );
    host_stop( &host );

    /* a host that goes away, before or while it answers */
    host_start( &host, directory, HANG_UP, 0, NULL, 0 );
    CHECK( host_exchange( host.path, HOST_FRAME_PING, NULL, 0, 5000, &type, reply, sizeof(reply), &size ) == HOST_UNAVAILABLE );
    host_stop( &host );
    host_start( &host, directory, RAW, 0, half_a_frame, sizeof(half_a_frame) );
    CHECK( host_exchange( host.path, HOST_FRAME_PING, NULL, 0, 5000, &type, reply, sizeof(reply), &size ) == HOST_UNAVAILABLE );
    host_stop( &host );
    CHECK( !size );

    /* a host that never answers costs the timeout, and no more */
    host_start( &host, directory, SILENT, 0, NULL, 0 );
    started = host_now_ms();
    CHECK( host_exchange( host.path, HOST_FRAME_PING, NULL, 0, 300, &type, reply, sizeof(reply), &size ) == HOST_TIMEOUT );
    CHECK( host_now_ms() - started >= 300 && host_now_ms() - started < 3000 );
    host_stop( &host );

    /* no host at all, and a request no frame can carry */
    CHECK( host_exchange( host.path, HOST_FRAME_PING, NULL, 0, 1000, &type, reply, sizeof(reply), &size ) == HOST_UNAVAILABLE );
    CHECK( host_exchange( host.path, HOST_FRAME_PING, reply, HOST_FRAME_MAX_PAYLOAD + 1, 1000, &type, reply, sizeof(reply), &size ) == HOST_INVALID );
}

int main(void)
{
    char directory[] = "/tmp/xbox-host-wire-XXXXXX";

    /* a write to a host that hung up must fail, not end the game */
    signal( SIGPIPE, SIG_DFL );
    if (!mkdtemp( directory ))
    {
        perror( "mkdtemp" );
        return 2;
    }
    test_paths();
    test_frames();
    test_exchange( directory );
    rmdir( directory );
    if (failures) fprintf( stderr, "%d checks failed\n", failures );
    else printf( "xbox-host-wire: ok\n" );
    return failures != 0;
}
