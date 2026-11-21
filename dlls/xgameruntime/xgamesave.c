/*
 * Xbox Game runtime Library
 *  GDK Component: System API -> XGameSave and XGameSaveFiles
 *
 * Copyright 2026 Olivia Ryan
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

struct x_game_save
{
    IXGameSaveImpl3 IXGameSaveImpl3_iface;
    LONG ref;
};

WINE_DEFAULT_DEBUG_CHANNEL(gdkc);

static inline struct x_game_save *impl_from_IXGameSaveImpl3( IXGameSaveImpl3 *iface )
{
    return CONTAINING_RECORD( iface, struct x_game_save, IXGameSaveImpl3_iface );
}

static HRESULT WINAPI x_game_save_QueryInterface( IXGameSaveImpl3 *iface, REFIID iid, void **out )
{
    struct x_game_save *impl = impl_from_IXGameSaveImpl3( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown        ) ||
        IsEqualGUID( iid, &IID_IXGameSaveImpl  ) ||
        IsEqualGUID( iid, &IID_IXGameSaveImpl2 ) ||
        IsEqualGUID( iid, &IID_IXGameSaveImpl3 ))
    {
        IXGameSaveImpl_AddRef( *out = &impl->IXGameSaveImpl3_iface );
        return S_OK;
    }

    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI x_game_save_AddRef( IXGameSaveImpl3 *iface )
{
    struct x_game_save *impl = impl_from_IXGameSaveImpl3( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );
    TRACE( "iface %p increasing refcount to %lu.\n", iface, ref );
    return ref;
}

static ULONG WINAPI x_game_save_Release( IXGameSaveImpl3 *iface )
{
    struct x_game_save *impl = impl_from_IXGameSaveImpl3( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );
    TRACE( "iface %p decreasing refcount to %lu.\n", iface, ref );
    return ref;
}

static HRESULT WINAPI x_game_save_XGameSaveInitializeProvider( IXGameSaveImpl3 *iface, XUserHandle requestingUser, const char *configurationId, BOOLEAN syncOnDemand, XGameSaveProviderHandle *provider )
{
    FIXME( "iface %p, requestingUser %p, configurationId %s, syncOnDemand %d, provider %p stub!\n", iface, requestingUser, debugstr_a( configurationId ), syncOnDemand, provider );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveInitializeProviderAsync( IXGameSaveImpl3 *iface, XUserHandle requestingUser, const char *configurationId, BOOLEAN syncOnDemand, XAsyncBlock *async )
{
    FIXME( "iface %p, requestingUser %p, configurationId %s, syncOnDemand %d, async %p stub!\n", iface, requestingUser, debugstr_a( configurationId ), syncOnDemand, async );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveInitializeProviderResult( IXGameSaveImpl3 *iface, XAsyncBlock *async, XGameSaveProviderHandle *provider )
{
    FIXME( "iface %p, async %p, provider %p stub!\n", iface, async, provider );
    return E_NOTIMPL;
}

static void WINAPI x_game_save_XGameSaveCloseProvider( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider )
{
    FIXME( "iface %p, provider %p stub!\n", iface, provider );
}

static HRESULT WINAPI x_game_save_XGameSaveGetRemainingQuota( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider, INT64 *remainingQuota )
{
    FIXME( "iface %p, provider %p, remainingQuota %p stub!\n", iface, provider, remainingQuota );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveGetRemainingQuotaAsync( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider, XAsyncBlock *async )
{
    FIXME( "iface %p, provider %p, async %p stub!\n", iface, provider, async );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveGetRemainingQuotaResult( IXGameSaveImpl3 *iface, XAsyncBlock *async, INT64 *remainingQuota )
{
    FIXME( "iface %p, async %p, remainingQuota %p stub!\n", iface, async, remainingQuota );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveDeleteContainer( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider, const char *containerName )
{
    FIXME( "iface %p, provider %p, containerName %s stub!\n", iface, provider, debugstr_a( containerName ) );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveDeleteContainerAsync( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider, const char *containerName, XAsyncBlock *async )
{
    FIXME( "iface %p, provider %p, containerName %s, async %p stub!\n", iface, provider, debugstr_a( containerName ), async );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveDeleteContainerResult( IXGameSaveImpl3 *iface, XAsyncBlock *async )
{
    FIXME( "iface %p, async %p stub!\n", iface, async );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveGetContainerInfo( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider, const char *containerName, void *context, XGameSaveContainerInfoCallback *callback )
{
    FIXME( "iface %p, provider %p, containerName %s, context %p, callback %p stub!\n", iface, provider, debugstr_a( containerName ), context, callback );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveEnumerateContainerInfo( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider, void *context, XGameSaveContainerInfoCallback *callback )
{
    FIXME( "iface %p, provider %p, context %p, callback %p stub!\n", iface, provider, context, callback );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveEnumerateContainerInfoByName( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider, const char *containerNamePrefix, void *context, XGameSaveContainerInfoCallback *callback )
{
    FIXME( "iface %p, provider %p, containerNamePrefix %s, context %p, callback %p stub!\n", iface, provider, debugstr_a( containerNamePrefix ), context, callback );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveCreateContainer( IXGameSaveImpl3 *iface, XGameSaveProviderHandle provider, const char *containerName, XGameSaveContainerHandle *containerContext )
{
    FIXME( "iface %p, provider %p, containerName %s, containerContext %p stub!\n", iface, provider, debugstr_a( containerName ), containerContext );
    return E_NOTIMPL;
}

static void WINAPI x_game_save_XGameSaveCloseContainer( IXGameSaveImpl3 *iface, XGameSaveContainerHandle context )
{
    FIXME( "iface %p, context %p stub!\n", iface, context );
}

static HRESULT WINAPI x_game_save_XGameSaveEnumerateBlobInfo( IXGameSaveImpl3 *iface, XGameSaveContainerHandle container, void *context, XGameSaveBlobInfoCallback *callback )
{
    FIXME( "iface %p, container %p, context %p, callback %p stub!\n", iface, container, context, callback );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveEnumerateBlobInfoByName( IXGameSaveImpl3 *iface, XGameSaveContainerHandle container, const char *blobNamePrefix, void *context, XGameSaveBlobInfoCallback *callback )
{
    FIXME( "iface %p, container %p, blobNamePrefix %s, context %p, callback %p stub!\n", iface, container, debugstr_a( blobNamePrefix ), context, callback );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveReadBlobData( IXGameSaveImpl3 *iface, XGameSaveContainerHandle container, const char **blobNames, UINT32 *countOfBlobs, SIZE_T blobsSize, XGameSaveBlob *blobData )
{
    FIXME( "iface %p, container %p, blobNames %p, countOfBlobs %p, blobsSize %Iu, provider %p stub!\n", iface, container, blobNames, countOfBlobs, blobsSize, blobData );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveReadBlobDataAsync( IXGameSaveImpl3 *iface, XGameSaveContainerHandle container, const char **blobNames, UINT32 countOfBlobs, XAsyncBlock *async )
{
    FIXME( "iface %p, container %p, blobNames %p, countOfBlobs %u, async %p stub!\n", iface, container, blobNames, countOfBlobs, async );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveReadBlobDataResult( IXGameSaveImpl3 *iface, XAsyncBlock *async, SIZE_T blobsSize, XGameSaveBlob *blobData, UINT32 *countOfBlobs )
{
    FIXME( "iface %p, async %p, blobsSize %Iu, blobData %p, countOfBlobs %p stub!\n", iface, async, blobsSize, blobData, countOfBlobs );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveCreateUpdate( IXGameSaveImpl3 *iface, XGameSaveContainerHandle container, const char *containerDisplayName, XGameSaveUpdateHandle *updateContext )
{
    FIXME( "iface %p, container %p, containerDisplayName %s, updateContext %p stub!\n", iface, container, debugstr_a( containerDisplayName ), updateContext );
    return E_NOTIMPL;
}

static void WINAPI x_game_save_XGameSaveCloseUpdate( IXGameSaveImpl3 *iface, XGameSaveUpdateHandle context )
{
    FIXME( "iface %p, context %p stub!\n", iface, context );
}

static HRESULT WINAPI x_game_save_XGameSaveSubmitBlobWrite( IXGameSaveImpl3 *iface, XGameSaveUpdateHandle updateContext, const char *blobName, UINT8 *data, SIZE_T byteCount )
{
    FIXME( "iface %p, updateContext %p, blobName %s, data %p, byteCount %Iu stub!\n", iface, updateContext, debugstr_a( blobName ), data, byteCount );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveSubmitBlobDelete( IXGameSaveImpl3 *iface, XGameSaveUpdateHandle updateContext, const char *blobName )
{
    FIXME( "iface %p, updateContext %p, blobName %s stub!\n", iface, updateContext, debugstr_a( blobName ) );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveSubmitUpdate( IXGameSaveImpl3 *iface, XGameSaveUpdateHandle updateContext )
{
    FIXME( "iface %p, updateContext %p stub!\n", iface, updateContext );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveSubmitUpdateAsync( IXGameSaveImpl3 *iface, XGameSaveUpdateHandle updateContext, XAsyncBlock *async )
{
    FIXME( "iface %p, updateContext %p, async %p stub!\n", iface, updateContext, async );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_game_save_XGameSaveSubmitUpdateResult( IXGameSaveImpl3 *iface, XAsyncBlock *async )
{
    FIXME( "iface %p, async %p stub!\n", iface, async );
    return E_NOTIMPL;
}

/*
 * XGameSaveFiles gives a title a folder to keep its saves in as plain files.
 * Windows keeps it in the package's data and syncs it with Xbox. Here it is
 * a folder of the prefix, one per player and per service configuration:
 *
 *   %LOCALAPPDATA%\XGameSaveFiles\<the player's Xbox id, in hexadecimal>\<configuration id>
 *
 * Nothing syncs it with Xbox yet: the saves are those of this prefix only.
 */

/* Nothing limits what a title saves here: it is told there is room. */
#define SAVE_FILES_QUOTA (256 * 1024 * 1024)

static HRESULT save_files_folder( XUserHandle user, const char *configurationId, WCHAR folder[MAX_PATH] )
{
    WCHAR root[MAX_PATH], configuration[64];
    UINT64 xuid;
    HRESULT hr;
    DWORD len;
    WCHAR *end;

    if (!user || !configurationId) return E_INVALIDARG;
    if (FAILED(hr = IXUserImpl_XUserGetId( x_user_impl, user, &xuid ))) return hr;

    /* a configuration id is a GUID: nothing else may name a folder */
    for (len = 0; configurationId[len]; len++)
    {
        char c = configurationId[len];
        if (len == ARRAY_SIZE(configuration) - 1) return E_INVALIDARG;
        if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && c != '-' && c != '_' && c != '{' && c != '}')
            return E_INVALIDARG;
        configuration[len] = c;
    }
    if (!len) return E_INVALIDARG;
    configuration[len] = 0;

    if (!(len = GetEnvironmentVariableW( L"LOCALAPPDATA", root, ARRAY_SIZE(root) )) || len >= ARRAY_SIZE(root))
        return HRESULT_FROM_WIN32( ERROR_PATH_NOT_FOUND );
    if (len + wcslen( L"\\XGameSaveFiles\\0123456789abcdef\\" ) + wcslen( configuration ) >= MAX_PATH)
        return HRESULT_FROM_WIN32( ERROR_FILENAME_EXCED_RANGE );

    /* each folder of the path, from the first that is the runtime's own */
    end = folder + swprintf( folder, MAX_PATH, L"%s\\XGameSaveFiles", root );
    if (!CreateDirectoryW( folder, NULL ) && GetLastError() != ERROR_ALREADY_EXISTS) return HRESULT_FROM_WIN32( GetLastError() );
    end += swprintf( end, MAX_PATH - (end - folder), L"\\%016I64x", xuid );
    if (!CreateDirectoryW( folder, NULL ) && GetLastError() != ERROR_ALREADY_EXISTS) return HRESULT_FROM_WIN32( GetLastError() );
    swprintf( end, MAX_PATH - (end - folder), L"\\%s", configuration );
    if (!CreateDirectoryW( folder, NULL ) && GetLastError() != ERROR_ALREADY_EXISTS) return HRESULT_FROM_WIN32( GetLastError() );
    return S_OK;
}

struct save_files_folder_context
{
    XUserHandle user;
    char *configurationId;
    /* in UTF-8, as the title reads it */
    char folder[MAX_PATH * 3];
};

static HRESULT WINAPI save_files_folder_provider( XAsyncOp op, const XAsyncProviderData *data )
{
    struct save_files_folder_context *context = data->context;
    WCHAR folder[MAX_PATH];
    HRESULT hr = S_OK;

    TRACE( "op %d, data %p.\n", op, data );

    switch (op)
    {
        case XAsyncOp_Begin:
            return IXThreadingImpl_XAsyncSchedule( x_threading_impl, data->async, 0 );

        case XAsyncOp_DoWork:
            if (SUCCEEDED(hr = save_files_folder( context->user, context->configurationId, folder )) &&
                !WideCharToMultiByte( CP_UTF8, 0, folder, -1, context->folder, sizeof(context->folder), NULL, NULL ))
                hr = HRESULT_FROM_WIN32( GetLastError() );
            IXThreadingImpl_XAsyncComplete( x_threading_impl, data->async, hr, SUCCEEDED(hr) ? strlen( context->folder ) + 1 : 0 );
            return S_OK;

        case XAsyncOp_GetResult:
            memcpy( data->buffer, context->folder, strlen( context->folder ) + 1 );
            break;

        case XAsyncOp_Cleanup:
            IXUserImpl_XUserCloseHandle( x_user_impl, context->user );
            free( context->configurationId );
            free( context );
            break;

        case XAsyncOp_Cancel:
            break;
    }
    return hr;
}

static HRESULT WINAPI x_game_save_XGameSaveFilesGetFolderWithUiAsync( IXGameSaveImpl3 *iface, XUserHandle requestingUser, const char *configurationId, XAsyncBlock *async )
{
    struct save_files_folder_context *context;
    HRESULT hr;

    TRACE( "iface %p, requestingUser %p, configurationId %s, async %p.\n", iface, requestingUser, debugstr_a( configurationId ), async );

    if (!requestingUser || !configurationId || !async) return E_INVALIDARG;
    if (!(context = calloc( 1, sizeof(*context) ))) return E_OUTOFMEMORY;
    if (!(context->configurationId = strdup( configurationId )))
    {
        free( context );
        return E_OUTOFMEMORY;
    }
    /* the call keeps the player's handle: the title may close its own meanwhile */
    if (FAILED(hr = IXUserImpl_XUserDuplicateHandle( x_user_impl, requestingUser, &context->user )) ||
        FAILED(hr = IXThreadingImpl_XAsyncBegin( x_threading_impl, async, context, NULL, "XGameSaveFilesGetFolderWithUiAsync", save_files_folder_provider )))
    {
        if (context->user) IXUserImpl_XUserCloseHandle( x_user_impl, context->user );
        free( context->configurationId );
        free( context );
    }
    return hr;
}

static HRESULT WINAPI x_game_save_XGameSaveFilesGetFolderWithUiResult( IXGameSaveImpl3 *iface, XAsyncBlock *async, SIZE_T folderSize, char *folderResult )
{
    TRACE( "iface %p, async %p, folderSize %Iu, folderResult %p.\n", iface, async, folderSize, folderResult );
    if (!async || !folderResult) return E_INVALIDARG;
    return IXThreadingImpl_XAsyncGetResult( x_threading_impl, async, NULL, folderSize, folderResult, NULL );
}

static HRESULT WINAPI x_game_save_XGameSaveFilesGetRemainingQuota( IXGameSaveImpl3 *iface, XUserHandle userContext, const char *configurationId, INT64 *remainingQuota )
{
    TRACE( "iface %p, userContext %p, configurationId %s, remainingQuota %p.\n", iface, userContext, debugstr_a( configurationId ), remainingQuota );
    if (!userContext || !configurationId || !remainingQuota) return E_INVALIDARG;
    *remainingQuota = SAVE_FILES_QUOTA;
    return S_OK;
}

static const struct IXGameSaveImpl3Vtbl x_game_save_vtbl =
{
    x_game_save_QueryInterface,
    x_game_save_AddRef,
    x_game_save_Release,
    /* IXGameSaveImpl methods */
    x_game_save_XGameSaveInitializeProvider,
    x_game_save_XGameSaveInitializeProviderAsync,
    x_game_save_XGameSaveInitializeProviderResult,
    x_game_save_XGameSaveCloseProvider,
    x_game_save_XGameSaveGetRemainingQuota,
    x_game_save_XGameSaveGetRemainingQuotaAsync,
    x_game_save_XGameSaveGetRemainingQuotaResult,
    x_game_save_XGameSaveDeleteContainer,
    x_game_save_XGameSaveDeleteContainerAsync,
    x_game_save_XGameSaveDeleteContainerResult,
    x_game_save_XGameSaveGetContainerInfo,
    x_game_save_XGameSaveEnumerateContainerInfo,
    x_game_save_XGameSaveEnumerateContainerInfoByName,
    x_game_save_XGameSaveCreateContainer,
    x_game_save_XGameSaveCloseContainer,
    x_game_save_XGameSaveEnumerateBlobInfo,
    x_game_save_XGameSaveEnumerateBlobInfoByName,
    x_game_save_XGameSaveReadBlobData,
    x_game_save_XGameSaveReadBlobDataAsync,
    x_game_save_XGameSaveReadBlobDataResult,
    x_game_save_XGameSaveCreateUpdate,
    x_game_save_XGameSaveCloseUpdate,
    x_game_save_XGameSaveSubmitBlobWrite,
    x_game_save_XGameSaveSubmitBlobDelete,
    x_game_save_XGameSaveSubmitUpdate,
    x_game_save_XGameSaveSubmitUpdateAsync,
    x_game_save_XGameSaveSubmitUpdateResult,
    /* IXGameSaveImpl2 methods */
    x_game_save_XGameSaveFilesGetFolderWithUiAsync,
    x_game_save_XGameSaveFilesGetFolderWithUiResult,
    x_game_save_XGameSaveFilesGetRemainingQuota,
};

static struct x_game_save x_game_save =
{
    {&x_game_save_vtbl},
    0,
};

IXGameSaveImpl *x_game_save_impl = (IXGameSaveImpl *)&x_game_save.IXGameSaveImpl3_iface;
