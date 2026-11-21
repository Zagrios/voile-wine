/*
 * Signs in to Xbox as a title does, through the Xbox runtime and the host that
 * holds the player's Microsoft session, and says who signed in or why nobody
 * did. A Windows program: build it with llvm-mingw, put it beside a
 * MicrosoftGame.config, such as in a game's installation, and run it with a
 * Wine that has the runtime while a host listens (WINE_OBELISK_XBOX_SOCKET,
 * or xodus-service where it listens by itself):
 *
 *   xgameruntime-sign-in.exe        signs the default user in silently
 *   xgameruntime-sign-in.exe ui     lets the host show its sign-in window
 *
 * It reaches Xbox's servers: with real tickets it signs the account in.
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

#include <stdio.h>
#include <string.h>
#include <windows.h>

/* What the GDK declares of them. */
typedef struct XUser *XUserHandle;
typedef struct { UINT64 value; } XUserLocalId;
typedef struct XAsyncBlock XAsyncBlock;

struct XAsyncBlock
{
    void *queue;
    void *context;
    void (CALLBACK *callback)( XAsyncBlock *async );
    unsigned char internal[sizeof(void *) * 4];
};

enum { ADD_DEFAULT_USER_SILENTLY = 1, ADD_DEFAULT_USER_ALLOWING_UI = 4 };

typedef struct IXThreadingImpl { const struct IXThreadingImplVtbl *vtbl; } IXThreadingImpl;

struct IXThreadingImplVtbl
{
    HRESULT (WINAPI *QueryInterface)( IXThreadingImpl *, REFIID, void ** );
    ULONG   (WINAPI *AddRef)( IXThreadingImpl * );
    ULONG   (WINAPI *Release)( IXThreadingImpl * );
    HRESULT (WINAPI *XAsyncGetStatus)( IXThreadingImpl *, XAsyncBlock *, BOOLEAN );
};

typedef struct IXUserImpl { const struct IXUserImplVtbl *vtbl; } IXUserImpl;

struct IXUserImplVtbl
{
    HRESULT (WINAPI *QueryInterface)( IXUserImpl *, REFIID, void ** );
    ULONG   (WINAPI *AddRef)( IXUserImpl * );
    ULONG   (WINAPI *Release)( IXUserImpl * );
    HRESULT (WINAPI *XUserDuplicateHandle)( IXUserImpl *, XUserHandle, XUserHandle * );
    void    (WINAPI *XUserCloseHandle)( IXUserImpl *, XUserHandle );
    INT32   (WINAPI *XUserCompare)( IXUserImpl *, XUserHandle, XUserHandle );
    HRESULT (WINAPI *XUserGetMaxUsers)( IXUserImpl *, UINT32 * );
    HRESULT (WINAPI *XUserAddAsync)( IXUserImpl *, UINT32, XAsyncBlock * );
    HRESULT (WINAPI *XUserAddResult)( IXUserImpl *, XAsyncBlock *, XUserHandle * );
    HRESULT (WINAPI *XUserGetLocalId)( IXUserImpl *, XUserHandle, XUserLocalId * );
    HRESULT (WINAPI *XUserFindUserByLocalId)( IXUserImpl *, XUserLocalId, XUserHandle * );
    HRESULT (WINAPI *XUserGetId)( IXUserImpl *, XUserHandle, UINT64 * );
    HRESULT (WINAPI *XUserFindUserById)( IXUserImpl *, UINT64, XUserHandle * );
    HRESULT (WINAPI *XUserGetIsGuest)( IXUserImpl *, XUserHandle, BOOLEAN * );
    HRESULT (WINAPI *XUserGetState)( IXUserImpl *, XUserHandle, UINT32 * );
    HRESULT (WINAPI *unknown)( IXUserImpl * );
    HRESULT (WINAPI *XUserGetGamerPictureAsync)( IXUserImpl *, XUserHandle, UINT32, XAsyncBlock * );
    HRESULT (WINAPI *XUserGetGamerPictureResultSize)( IXUserImpl *, XAsyncBlock *, SIZE_T * );
    HRESULT (WINAPI *XUserGetGamerPictureResult)( IXUserImpl *, XAsyncBlock *, SIZE_T, void *, SIZE_T * );
    HRESULT (WINAPI *XUserGetAgeGroup)( IXUserImpl *, XUserHandle, UINT32 * );
    HRESULT (WINAPI *XUserCheckPrivilege)( IXUserImpl *, XUserHandle, UINT32, UINT32, BOOLEAN *, UINT32 * );
};

static const GUID threading_id = { 0x073b7dcb, 0x1fcf, 0x4030, { 0x94, 0xbe, 0xe3, 0xc9, 0xeb, 0x62, 0x34, 0x28 } };
static const GUID user_id = { 0x01acd177, 0x91f9, 0x4763, { 0xa3, 0x8e, 0xcc, 0xbb, 0x55, 0xce, 0x32, 0xe0 } };

/* XUserPrivilege::Multiplayer */
#define PRIVILEGE_MULTIPLAYER 254

int main( int argc, char **argv )
{
    static const char *const ages[] = { "unknown", "child", "teen", "adult" };
    HRESULT (WINAPI *initialize)( ULONG, ULONG );
    HRESULT (WINAPI *query)( const GUID *, const GUID *, void ** );
    UINT32 options = argc > 1 && !strcmp( argv[1], "ui" ) ? ADD_DEFAULT_USER_ALLOWING_UI : ADD_DEFAULT_USER_SILENTLY;
    UINT32 state = ~0u, age = ~0u, reason = ~0u;
    XUserHandle user = NULL, found = NULL;
    BOOLEAN guest = TRUE, allowed = FALSE;
    IXThreadingImpl *threading = NULL;
    XUserLocalId local = { 0 };
    XAsyncBlock async = { 0 };
    IXUserImpl *users = NULL;
    HMODULE runtime;
    UINT64 xuid = 0;
    HRESULT hr;

    setvbuf( stdout, NULL, _IONBF, 0 );
    if (!(runtime = LoadLibraryA( "xgameruntime.dll" )) ||
        !(initialize = (void *)GetProcAddress( runtime, "InitializeApiImpl" )) ||
        !(query = (void *)GetProcAddress( runtime, "QueryApiImpl" )))
    {
        printf( "this Wine has no xgameruntime.dll (error %lu)\n", GetLastError() );
        return 2;
    }
    /* the versions a title built with the April 2026 GDK asks for */
    if (FAILED(hr = initialize( 10002, 7874 )))
    {
        printf( "the runtime did not initialize: %#lx (is there a MicrosoftGame.config beside this program?)\n", hr );
        return 2;
    }
    if (FAILED(query( &threading_id, &threading_id, (void **)&threading )) || FAILED(query( &user_id, &user_id, (void **)&users )))
    {
        printf( "the runtime has no XThreading or no XUser\n" );
        return 2;
    }

    if (SUCCEEDED(hr = users->vtbl->XUserAddAsync( users, options, &async )))
        hr = threading->vtbl->XAsyncGetStatus( threading, &async, TRUE );
    if (SUCCEEDED(hr)) hr = users->vtbl->XUserAddResult( users, &async, &user );
    if (FAILED(hr))
    {
        printf( "nobody signed in: %#lx\n", hr );
        return 1;
    }

    users->vtbl->XUserGetId( users, user, &xuid );
    users->vtbl->XUserGetLocalId( users, user, &local );
    users->vtbl->XUserGetState( users, user, &state );
    users->vtbl->XUserGetIsGuest( users, user, &guest );
    users->vtbl->XUserGetAgeGroup( users, user, &age );
    users->vtbl->XUserCheckPrivilege( users, user, 0, PRIVILEGE_MULTIPLAYER, &allowed, &reason );
    printf( "signed in: xuid %I64u, local id %I64u, state %u, guest %d, age group %s, multiplayer %d (deny reason %u)\n",
            xuid, local.value, state, guest, age < ARRAYSIZE(ages) ? ages[age] : "?", allowed, reason );

    /* the user is found again by both of its ids, as the same user */
    if (FAILED(users->vtbl->XUserFindUserById( users, xuid, &found )) || users->vtbl->XUserCompare( users, user, found ))
        printf( "not found again by its Xbox id\n" );
    else users->vtbl->XUserCloseHandle( users, found );
    if (FAILED(users->vtbl->XUserFindUserByLocalId( users, local, &found )) || users->vtbl->XUserCompare( users, user, found ))
        printf( "not found again by its local id\n" );
    else users->vtbl->XUserCloseHandle( users, found );

    users->vtbl->XUserCloseHandle( users, user );
    return 0;
}
