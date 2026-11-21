/*
 * Xbox Game runtime Library
 *  Unix library: the way out of Wine to the host service
 *
 * Wine's ws2_32 has no AF_UNIX, and a TCP port would put the player's
 * tickets within reach of every program on the machine: the socket is
 * reached from the unix side instead, as xodus-gaming/xgameruntime plans it.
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

#if 0
#pragma makedep unix
#endif

#include "config.h"

#include <stdlib.h>

#include "host_wire.h"

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wine/debug.h"
#include "unixlib.h"

WINE_DEFAULT_DEBUG_CHANNEL(xgameruntime);

static NTSTATUS host_exchange_call( void *args )
{
    struct xgameruntime_host_exchange_params *params = args;
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    uint32_t reply_size = 0;
    uint16_t reply_type = 0;
    enum host_result result;

    *params->reply_type = 0;
    *params->reply_size = 0;
    if (!host_socket_path( getenv( "WINE_OBELISK_XBOX_SOCKET" ), getenv( "XDG_RUNTIME_DIR" ), path, sizeof(path) ))
        return STATUS_PIPE_NOT_AVAILABLE;

    result = host_exchange( path, params->type, params->payload, params->size, params->timeout,
                            &reply_type, params->reply, params->reply_capacity, &reply_size );
    TRACE( "%s: type %u, %u bytes -> result %d, type %u, %u bytes.\n", debugstr_a( path ), params->type,
           (unsigned int)params->size, result, reply_type, (unsigned int)reply_size );
    switch (result)
    {
        case HOST_OK:
            *params->reply_type = reply_type;
            *params->reply_size = reply_size;
            return STATUS_SUCCESS;
        case HOST_DENIED:    return STATUS_ACCESS_DENIED;
        case HOST_TIMEOUT:   return STATUS_IO_TIMEOUT;
        case HOST_INVALID:   return params->size > HOST_FRAME_MAX_PAYLOAD ? STATUS_INVALID_PARAMETER : STATUS_DATA_ERROR;
        case HOST_TOO_LARGE: return STATUS_BUFFER_TOO_SMALL;
        default:             return STATUS_PIPE_NOT_AVAILABLE;
    }
}

const unixlib_entry_t __wine_unix_call_funcs[] =
{
    host_exchange_call,
};

C_ASSERT( ARRAYSIZE(__wine_unix_call_funcs) == xgameruntime_unix_func_count );
