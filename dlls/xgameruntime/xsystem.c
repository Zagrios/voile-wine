/*
 * Xbox Game runtime Library
 *  GDK Component: System API -> XSystem
 *
 * Written by Weather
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

#include "private.h"

#include <bcrypt.h>

WINE_DEFAULT_DEBUG_CHANNEL(gdkc);

const SIZE_T XSystemAppSpecificDeviceIdBytes = 45;
const SIZE_T XSystemConsoleIdBytes = 39;
const SIZE_T XSystemXboxLiveSandboxIdMaxBytes = 16;

struct x_system
{
    IXSystemImpl5 IXSystemImpl5_iface;
    LONG ref;
};

static inline struct x_system *impl_from_IXSystemImpl5( IXSystemImpl5 *iface )
{
    return CONTAINING_RECORD( iface, struct x_system, IXSystemImpl5_iface );
}

static HRESULT WINAPI x_system_QueryInterface( IXSystemImpl5 *iface, REFIID iid, void **out )
{
    struct x_system *impl = impl_from_IXSystemImpl5( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown      ) ||
        IsEqualGUID( iid, &IID_IXSystemImpl  ) ||
        IsEqualGUID( iid, &IID_IXSystemImpl2 ) ||
        IsEqualGUID( iid, &IID_IXSystemImpl3 ) ||
        IsEqualGUID( iid, &IID_IXSystemImpl4 ) ||
        IsEqualGUID( iid, &IID_IXSystemImpl5 ))
    {
        IXSystemImpl5_AddRef( *out = &impl->IXSystemImpl5_iface );
        return S_OK;
    }

    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI x_system_AddRef( IXSystemImpl5 *iface )
{
    struct x_system *impl = impl_from_IXSystemImpl5( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );
    TRACE( "iface %p increasing refcount to %lu.\n", iface, ref );
    return ref;
}

static ULONG WINAPI x_system_Release( IXSystemImpl5 *iface )
{
    struct x_system *impl = impl_from_IXSystemImpl5( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );
    TRACE( "iface %p decreasing refcount to %lu.\n", iface, ref );
    return ref;
}

static HRESULT WINAPI x_system_XSystemGetConsoleId( IXSystemImpl5 *iface, INT32 consoleIdSize, char *consoleId, SIZE_T *consoleIdUsed )
{
    /* For Windows, Console ID is always `00000000.00000000.00000000.00000000.00 */
    const char *Id = "00000000.00000000.00000000.00000000.00";

    TRACE( "iface %p, consoleIdSize %d, consoleId %p, consoleIdUsed %p\n", iface, consoleIdSize, consoleId, consoleIdUsed );

    if (!consoleId) return E_POINTER;

    if (consoleIdSize < XSystemConsoleIdBytes)
        return HRESULT_FROM_WIN32( ERROR_INSUFFICIENT_BUFFER );

    strcpy_s( consoleId, consoleIdSize, Id );
    /* the size written back is optional */
    if (consoleIdUsed) *consoleIdUsed = strlen( Id ) + 1;
    return S_OK;
}

static HRESULT WINAPI x_system_XSystemGetXboxLiveSandboxId( IXSystemImpl5 *iface, INT32 sandboxIdSize, char *sandboxId, SIZE_T *sandboxIdUsed )
{
    /* Always assume RETAIL environment for Wine */
    const char *Id = "RETAIL";

    TRACE( "iface %p, sandboxIdSize %d, sandboxId %p, sandboxIdUsed %p\n", iface, sandboxIdSize, sandboxId, sandboxIdUsed );

    if (!sandboxId) return E_POINTER;

    if (sandboxIdSize < XSystemXboxLiveSandboxIdMaxBytes)
        return HRESULT_FROM_WIN32( ERROR_INSUFFICIENT_BUFFER );

    strcpy_s( sandboxId, sandboxIdSize, Id );
    /* the size written back is optional */
    if (sandboxIdUsed) *sandboxIdUsed = strlen( Id ) + 1;
    return S_OK;
}

static HRESULT WINAPI x_system_XSystemGetAppSpecificDeviceId( IXSystemImpl5 *iface, INT32 appSpecificDeviceIdSize, char *appSpecificDeviceId, SIZE_T *appSpecificDeviceIdUsed )
{
    static const char base64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char source[128], machineGuid[64] = {0};
    BYTE hash[32];
    DWORD size = sizeof(machineGuid);
    SIZE_T needed;
    NTSTATUS status;

    TRACE( "iface %p, appSpecificDeviceIdSize %d, appSpecificDeviceId %p, appSpecificDeviceIdUsed %p.\n",
           iface, appSpecificDeviceIdSize, appSpecificDeviceId, appSpecificDeviceIdUsed );

    if (!appSpecificDeviceId) return E_POINTER;

    needed = XSystemAppSpecificDeviceIdBytes;
    if ((SIZE_T)appSpecificDeviceIdSize < needed)
        return HRESULT_FROM_WIN32( ERROR_INSUFFICIENT_BUFFER );

    /* The id identifies this device to this application alone, and stays the same
     * across runs: derive it from the machine and the MSA application it runs as. */
    RegGetValueA( HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Cryptography", "MachineGuid",
                  RRF_RT_REG_SZ, NULL, machineGuid, &size );
    snprintf( source, sizeof(source), "%s:%s", machineGuid, msaAppId ? msaAppId : "" );

    if ((status = BCryptHash( BCRYPT_SHA256_ALG_HANDLE, NULL, 0, (UCHAR *)source, strlen( source ),
                              hash, sizeof(hash) )))
        return HRESULT_FROM_NT( status );

    /* 32 bytes become the 44 characters that XSystemAppSpecificDeviceIdBytes has room for */
    for (size = 0; size < sizeof(hash); size += 3)
    {
        UINT32 group = hash[size] << 16;
        char *out = appSpecificDeviceId + (size / 3) * 4;

        if (size + 1 < sizeof(hash)) group |= hash[size + 1] << 8;
        if (size + 2 < sizeof(hash)) group |= hash[size + 2];

        out[0] = base64[(group >> 18) & 0x3f];
        out[1] = base64[(group >> 12) & 0x3f];
        out[2] = size + 1 < sizeof(hash) ? base64[(group >> 6) & 0x3f] : '=';
        out[3] = size + 2 < sizeof(hash) ? base64[group & 0x3f] : '=';
    }
    appSpecificDeviceId[needed - 1] = 0;

    if (appSpecificDeviceIdUsed) *appSpecificDeviceIdUsed = needed;
    return S_OK;
}

static HRESULT WINAPI x_system_XSystemHandleTrack( IXSystemImpl5 *iface, XSystemHandleCallback callback, void *context )
{
    FIXME( "iface %p, callback %p, context %p stub!\n", iface, callback, context );
    return E_NOTIMPL;
}

static BOOLEAN WINAPI x_system_XSystemIsHandleValid( IXSystemImpl5 *iface, XSystemHandle handle )
{
    /* always assume it's valid. */
    FIXME( "iface %p, handle %p stub!\n", iface, handle );
    return TRUE;
}

static void WINAPI x_system_XSystemAllowFullDownloadBandwidth( IXSystemImpl5 *iface, BOOLEAN enable )
{
    FIXME( "iface %p, enable %d stub!\n", iface, enable );
}

static const struct IXSystemImpl5Vtbl x_system_vtbl =
{
    x_system_QueryInterface,
    x_system_AddRef,
    x_system_Release,
    /* IXSystemImpl/IXSystemImpl2 methods */
    x_system_XSystemGetConsoleId,
    x_system_XSystemGetXboxLiveSandboxId,
    x_system_XSystemGetAppSpecificDeviceId,
    /* IXSystemImpl3 methods */
    x_system_XSystemHandleTrack,
    x_system_XSystemIsHandleValid,
    /* IXSystemImpl4 methods */
    x_system_XSystemAllowFullDownloadBandwidth,
};

static struct x_system x_system =
{
    {&x_system_vtbl},
    0,
};

IXSystemImpl *x_system_impl = (IXSystemImpl *)&x_system.IXSystemImpl5_iface;
