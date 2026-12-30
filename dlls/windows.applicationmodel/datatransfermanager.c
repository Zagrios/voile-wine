/* DataTransferManager implementation
 *
 * Copyright (C) 2026 Wine contributors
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
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(model);

struct data_transfer_manager
{
    IDataTransferManager IDataTransferManager_iface;
    LONG ref;
};

static inline struct data_transfer_manager *impl_from_IDataTransferManager(IDataTransferManager *iface)
{
    return CONTAINING_RECORD(iface, struct data_transfer_manager, IDataTransferManager_iface);
}

static HRESULT WINAPI data_transfer_manager_QueryInterface(IDataTransferManager *iface, REFIID iid, void **out)
{
    struct data_transfer_manager *impl = impl_from_IDataTransferManager(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) ||
        IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IAgileObject) ||
        IsEqualGUID(iid, &IID_IDataTransferManager))
    {
        *out = &impl->IDataTransferManager_iface;
        IInspectable_AddRef(*out);
        return S_OK;
    }

    FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI data_transfer_manager_AddRef(IDataTransferManager *iface)
{
    struct data_transfer_manager *impl = impl_from_IDataTransferManager(iface);
    ULONG ref = InterlockedIncrement(&impl->ref);
    TRACE("iface %p increasing refcount to %lu.\n", iface, ref);
    return ref;
}

static ULONG WINAPI data_transfer_manager_Release(IDataTransferManager *iface)
{
    struct data_transfer_manager *impl = impl_from_IDataTransferManager(iface);
    ULONG ref = InterlockedDecrement(&impl->ref);
    TRACE("iface %p decreasing refcount to %lu.\n", iface, ref);
    return ref;
}

static HRESULT WINAPI data_transfer_manager_GetIids(IDataTransferManager *iface, ULONG *iid_count, IID **iids)
{
    FIXME("iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids);
    return E_NOTIMPL;
}

static HRESULT WINAPI data_transfer_manager_GetRuntimeClassName(IDataTransferManager *iface, HSTRING *class_name)
{
    FIXME("iface %p, class_name %p stub!\n", iface, class_name);
    return E_NOTIMPL;
}

static HRESULT WINAPI data_transfer_manager_GetTrustLevel(IDataTransferManager *iface, TrustLevel *trust_level)
{
    FIXME("iface %p, trust_level %p stub!\n", iface, trust_level);
    return E_NOTIMPL;
}

static HRESULT WINAPI data_transfer_manager_add_DataRequested(IDataTransferManager *iface,
        ITypedEventHandler_DataTransferManager_DataRequestedEventArgs *handler, EventRegistrationToken *token)
{
    FIXME("iface %p, handler %p, token %p semi-stub.\n", iface, handler, token);

    if (!token) return E_INVALIDARG;
    /* Wine has no share flow to ask the application for its data, so the
     * event never fires. Taking the registration keeps a caller that waits
     * for one from stalling. */
    token->value = 0;
    return S_OK;
}

static HRESULT WINAPI data_transfer_manager_remove_DataRequested(IDataTransferManager *iface,
        EventRegistrationToken token)
{
    TRACE("iface %p, token %#I64x.\n", iface, token.value);
    return S_OK;
}

static HRESULT WINAPI data_transfer_manager_add_TargetApplicationChosen(IDataTransferManager *iface,
        ITypedEventHandler_DataTransferManager_TargetApplicationChosenEventArgs *handler, EventRegistrationToken *token)
{
    FIXME("iface %p, handler %p, token %p semi-stub.\n", iface, handler, token);

    if (!token) return E_INVALIDARG;
    token->value = 0;
    return S_OK;
}

static HRESULT WINAPI data_transfer_manager_remove_TargetApplicationChosen(IDataTransferManager *iface,
        EventRegistrationToken token)
{
    TRACE("iface %p, token %#I64x.\n", iface, token.value);
    return S_OK;
}

static const struct IDataTransferManagerVtbl data_transfer_manager_vtbl =
{
    data_transfer_manager_QueryInterface,
    data_transfer_manager_AddRef,
    data_transfer_manager_Release,
    /* IInspectable methods */
    data_transfer_manager_GetIids,
    data_transfer_manager_GetRuntimeClassName,
    data_transfer_manager_GetTrustLevel,
    /* IDataTransferManager methods */
    data_transfer_manager_add_DataRequested,
    data_transfer_manager_remove_DataRequested,
    data_transfer_manager_add_TargetApplicationChosen,
    data_transfer_manager_remove_TargetApplicationChosen,
};

static struct data_transfer_manager data_transfer_manager =
{
    {&data_transfer_manager_vtbl},
    1,
};

struct data_transfer_manager_statics
{
    IActivationFactory IActivationFactory_iface;
    IDataTransferManagerStatics IDataTransferManagerStatics_iface;
    IDataTransferManagerStatics2 IDataTransferManagerStatics2_iface;
    IDataTransferManagerInterop IDataTransferManagerInterop_iface;
    LONG ref;
};

static inline struct data_transfer_manager_statics *impl_from_IActivationFactory(IActivationFactory *iface)
{
    return CONTAINING_RECORD(iface, struct data_transfer_manager_statics, IActivationFactory_iface);
}

static HRESULT WINAPI activation_factory_QueryInterface(IActivationFactory *iface, REFIID iid, void **out)
{
    struct data_transfer_manager_statics *impl = impl_from_IActivationFactory(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) ||
        IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IAgileObject) ||
        IsEqualGUID(iid, &IID_IActivationFactory))
    {
        *out = &impl->IActivationFactory_iface;
        IInspectable_AddRef(*out);
        return S_OK;
    }
    else if (IsEqualGUID(iid, &IID_IDataTransferManagerStatics))
    {
        *out = &impl->IDataTransferManagerStatics_iface;
        IDataTransferManagerStatics_AddRef(*out);
        return S_OK;
    }
    else if (IsEqualGUID(iid, &IID_IDataTransferManagerStatics2))
    {
        *out = &impl->IDataTransferManagerStatics2_iface;
        IDataTransferManagerStatics2_AddRef(*out);
        return S_OK;
    }
    else if (IsEqualGUID(iid, &IID_IDataTransferManagerInterop))
    {
        *out = &impl->IDataTransferManagerInterop_iface;
        IDataTransferManagerInterop_AddRef(*out);
        return S_OK;
    }

    FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI activation_factory_AddRef(IActivationFactory *iface)
{
    struct data_transfer_manager_statics *impl = impl_from_IActivationFactory(iface);
    ULONG ref = InterlockedIncrement(&impl->ref);
    TRACE("iface %p increasing refcount to %lu.\n", iface, ref);
    return ref;
}

static ULONG WINAPI activation_factory_Release(IActivationFactory *iface)
{
    struct data_transfer_manager_statics *impl = impl_from_IActivationFactory(iface);
    ULONG ref = InterlockedDecrement(&impl->ref);
    TRACE("iface %p decreasing refcount to %lu.\n", iface, ref);
    return ref;
}

static HRESULT WINAPI activation_factory_GetIids(IActivationFactory *iface, ULONG *iid_count, IID **iids)
{
    FIXME("iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids);
    return E_NOTIMPL;
}

static HRESULT WINAPI activation_factory_GetRuntimeClassName(IActivationFactory *iface, HSTRING *class_name)
{
    FIXME("iface %p, class_name %p stub!\n", iface, class_name);
    return E_NOTIMPL;
}

static HRESULT WINAPI activation_factory_GetTrustLevel(IActivationFactory *iface, TrustLevel *trust_level)
{
    FIXME("iface %p, trust_level %p stub!\n", iface, trust_level);
    return E_NOTIMPL;
}

static HRESULT WINAPI activation_factory_ActivateInstance(IActivationFactory *iface, IInspectable **instance)
{
    FIXME("iface %p, instance %p stub!\n", iface, instance);
    return E_NOTIMPL;
}

static const struct IActivationFactoryVtbl activation_factory_vtbl =
{
    activation_factory_QueryInterface,
    activation_factory_AddRef,
    activation_factory_Release,
    /* IInspectable methods */
    activation_factory_GetIids,
    activation_factory_GetRuntimeClassName,
    activation_factory_GetTrustLevel,
    /* IActivationFactory methods */
    activation_factory_ActivateInstance,
};

DEFINE_IINSPECTABLE(data_transfer_manager_statics, IDataTransferManagerStatics,
                    struct data_transfer_manager_statics, IActivationFactory_iface)

static HRESULT WINAPI data_transfer_manager_statics_ShowShareUI(IDataTransferManagerStatics *iface)
{
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI data_transfer_manager_statics_GetForCurrentView(IDataTransferManagerStatics *iface,
        IDataTransferManager **result)
{
    TRACE("iface %p, result %p.\n", iface, result);

    if (!result) return E_INVALIDARG;

    /* A process with no core window has no current view; such a caller is
     * meant to reach for IDataTransferManagerInterop and a window of its
     * own. */
    *result = NULL;
    return RO_E_CLOSED;
}

static const struct IDataTransferManagerStaticsVtbl data_transfer_manager_statics_vtbl =
{
    data_transfer_manager_statics_QueryInterface,
    data_transfer_manager_statics_AddRef,
    data_transfer_manager_statics_Release,
    /* IInspectable methods */
    data_transfer_manager_statics_GetIids,
    data_transfer_manager_statics_GetRuntimeClassName,
    data_transfer_manager_statics_GetTrustLevel,
    /* IDataTransferManagerStatics methods */
    data_transfer_manager_statics_ShowShareUI,
    data_transfer_manager_statics_GetForCurrentView,
};

DEFINE_IINSPECTABLE(data_transfer_manager_statics2, IDataTransferManagerStatics2,
                    struct data_transfer_manager_statics, IActivationFactory_iface)

static HRESULT WINAPI data_transfer_manager_statics2_IsSupported(IDataTransferManagerStatics2 *iface, boolean *result)
{
    TRACE("iface %p, result %p.\n", iface, result);

    if (!result) return E_INVALIDARG;

    /* There is no share target to hand data to, which is what a caller asks
     * this to find out before it offers the user a share command. */
    *result = FALSE;
    return S_OK;
}

static const struct IDataTransferManagerStatics2Vtbl data_transfer_manager_statics2_vtbl =
{
    data_transfer_manager_statics2_QueryInterface,
    data_transfer_manager_statics2_AddRef,
    data_transfer_manager_statics2_Release,
    /* IInspectable methods */
    data_transfer_manager_statics2_GetIids,
    data_transfer_manager_statics2_GetRuntimeClassName,
    data_transfer_manager_statics2_GetTrustLevel,
    /* IDataTransferManagerStatics2 methods */
    data_transfer_manager_statics2_IsSupported,
};

DEFINE_IINSPECTABLE(data_transfer_manager_interop, IDataTransferManagerInterop,
                    struct data_transfer_manager_statics, IActivationFactory_iface)

static HRESULT WINAPI data_transfer_manager_interop_GetForWindow(IDataTransferManagerInterop *iface,
        HWND window, REFIID iid, void **out)
{
    TRACE("iface %p, window %p, iid %s, out %p.\n", iface, window, debugstr_guid(iid), out);

    if (!out) return E_INVALIDARG;

    /* FIXME: One manager for the process, where Windows keeps one per
     * window. Nothing is told apart by window as long as the events never
     * fire. */
    return IDataTransferManager_QueryInterface(&data_transfer_manager.IDataTransferManager_iface, iid, out);
}

static HRESULT WINAPI data_transfer_manager_interop_ShowShareUIForWindow(IDataTransferManagerInterop *iface, HWND window)
{
    FIXME("iface %p, window %p stub!\n", iface, window);
    return E_NOTIMPL;
}

static const struct IDataTransferManagerInteropVtbl data_transfer_manager_interop_vtbl =
{
    data_transfer_manager_interop_QueryInterface,
    data_transfer_manager_interop_AddRef,
    data_transfer_manager_interop_Release,
    /* IInspectable methods */
    data_transfer_manager_interop_GetIids,
    data_transfer_manager_interop_GetRuntimeClassName,
    data_transfer_manager_interop_GetTrustLevel,
    /* IDataTransferManagerInterop methods */
    data_transfer_manager_interop_GetForWindow,
    data_transfer_manager_interop_ShowShareUIForWindow,
};

static struct data_transfer_manager_statics data_transfer_manager_statics =
{
    {&activation_factory_vtbl},
    {&data_transfer_manager_statics_vtbl},
    {&data_transfer_manager_statics2_vtbl},
    {&data_transfer_manager_interop_vtbl},
    1,
};

IActivationFactory *data_transfer_manager_factory = &data_transfer_manager_statics.IActivationFactory_iface;
