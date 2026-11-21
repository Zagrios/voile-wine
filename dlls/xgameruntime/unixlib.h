/*
 * Xbox Game runtime Library
 *  Unix library: the way out of Wine to the host service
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

#ifndef __WINE_XGAMERUNTIME_UNIXLIB_H
#define __WINE_XGAMERUNTIME_UNIXLIB_H

#include "wine/unixlib.h"

enum xgameruntime_unix_func
{
    xgameruntime_unix_func_host_exchange,
    xgameruntime_unix_func_count,
};

/* xgameruntime_unix_func_host_exchange: sends the host one frame and reads
 * the frame it answers. Its status says why there is none:
 *   STATUS_PIPE_NOT_AVAILABLE   no host listens
 *   STATUS_ACCESS_DENIED        the listener belongs to another account
 *   STATUS_IO_TIMEOUT           no answer within timeout
 *   STATUS_INVALID_PARAMETER    a request too large for a frame
 *   STATUS_DATA_ERROR           an answer that is no frame
 *   STATUS_BUFFER_TOO_SMALL     an answer larger than reply_capacity */
struct xgameruntime_host_exchange_params
{
    UINT16      type;
    const void *payload;
    UINT32      size;
    UINT32      timeout;  /* in milliseconds, for the whole exchange */
    UINT16     *reply_type;
    void       *reply;
    UINT32      reply_capacity;
    UINT32     *reply_size;
};

#endif
