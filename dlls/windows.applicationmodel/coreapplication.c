/* CoreApplication implementation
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

struct core_application
{
    IActivationFactory IActivationFactory_iface;
    ICoreApplication ICoreApplication_iface;
    LONG ref;

    IPropertySet *properties;
};

static CRITICAL_SECTION properties_cs;
static CRITICAL_SECTION_DEBUG properties_cs_debug =
{
    0, 0, &properties_cs,
    { &properties_cs_debug.ProcessLocksList, &properties_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": properties_cs") }
};
static CRITICAL_SECTION properties_cs = { &properties_cs_debug, -1, 0, 0, 0, 0 };

static inline struct core_application *impl_from_IActivationFactory(IActivationFactory *iface)
{
    return CONTAINING_RECORD(iface, struct core_application, IActivationFactory_iface);
}

static HRESULT WINAPI activation_factory_QueryInterface(IActivationFactory *iface, REFIID iid, void **out)
{
    struct core_application *impl = impl_from_IActivationFactory(iface);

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
    else if (IsEqualGUID(iid, &IID_ICoreApplication))
    {
        *out = &impl->ICoreApplication_iface;
        ICoreApplication_AddRef(*out);
        return S_OK;
    }

    FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI activation_factory_AddRef(IActivationFactory *iface)
{
    struct core_application *impl = impl_from_IActivationFactory(iface);
    ULONG ref = InterlockedIncrement(&impl->ref);
    TRACE("iface %p increasing refcount to %lu.\n", iface, ref);
    return ref;
}

static ULONG WINAPI activation_factory_Release(IActivationFactory *iface)
{
    struct core_application *impl = impl_from_IActivationFactory(iface);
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

DEFINE_IINSPECTABLE(core_application, ICoreApplication, struct core_application, IActivationFactory_iface)

static HRESULT WINAPI core_application_get_Id(ICoreApplication *iface, HSTRING *value)
{
    WCHAR buffer[MAX_PATH];
    UINT32 length = ARRAY_SIZE(buffer);

    TRACE("iface %p, value %p.\n", iface, value);

    if (!value) return E_INVALIDARG;

    /* The identifier of a packaged application is its application user model
     * id; a process with no package has none, and an empty string is what a
     * caller then gets on Windows too. */
    if (GetCurrentApplicationUserModelId(&length, buffer)) length = 0;
    return WindowsCreateString(buffer, length ? length - 1 : 0, value);
}

static HRESULT WINAPI core_application_add_Suspending(ICoreApplication *iface,
        IEventHandler_SuspendingEventArgs *handler, EventRegistrationToken *token)
{
    FIXME("iface %p, handler %p, token %p semi-stub.\n", iface, handler, token);

    if (!token) return E_INVALIDARG;
    /* Wine does not suspend a process, so the event never fires. Taking the
     * registration keeps a caller that waits on one from stalling. */
    token->value = 0;
    return S_OK;
}

static HRESULT WINAPI core_application_remove_Suspending(ICoreApplication *iface, EventRegistrationToken token)
{
    TRACE("iface %p, token %#I64x.\n", iface, token.value);
    return S_OK;
}

static HRESULT WINAPI core_application_add_Resuming(ICoreApplication *iface,
        IEventHandler_IInspectable *handler, EventRegistrationToken *token)
{
    FIXME("iface %p, handler %p, token %p semi-stub.\n", iface, handler, token);

    if (!token) return E_INVALIDARG;
    token->value = 0;
    return S_OK;
}

static HRESULT WINAPI core_application_remove_Resuming(ICoreApplication *iface, EventRegistrationToken token)
{
    TRACE("iface %p, token %#I64x.\n", iface, token.value);
    return S_OK;
}

static HRESULT WINAPI core_application_get_Properties(ICoreApplication *iface, IPropertySet **value)
{
    struct core_application *impl = impl_from_ICoreApplication(iface);
    HRESULT hr = S_OK;

    TRACE("iface %p, value %p.\n", iface, value);

    if (!value) return E_INVALIDARG;

    /* One set for the life of the process: a caller puts its own state in it
     * and expects to find it again. */
    EnterCriticalSection(&properties_cs);
    if (!impl->properties)
    {
        IInspectable *inspectable;
        HSTRING_HEADER header;
        HSTRING class_name;

        if (SUCCEEDED(hr = WindowsCreateStringReference(RuntimeClass_Windows_Foundation_Collections_PropertySet,
                ARRAY_SIZE(RuntimeClass_Windows_Foundation_Collections_PropertySet) - 1, &header, &class_name)) &&
            SUCCEEDED(hr = RoActivateInstance(class_name, &inspectable)))
        {
            hr = IInspectable_QueryInterface(inspectable, &IID_IPropertySet, (void **)&impl->properties);
            IInspectable_Release(inspectable);
        }
    }
    if (SUCCEEDED(hr))
    {
        *value = impl->properties;
        IPropertySet_AddRef(*value);
    }
    LeaveCriticalSection(&properties_cs);
    return hr;
}

static HRESULT WINAPI core_application_GetCurrentView(ICoreApplication *iface, ICoreApplicationView **value)
{
    FIXME("iface %p, value %p stub!\n", iface, value);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_application_Run(ICoreApplication *iface, IFrameworkViewSource *view_source)
{
    FIXME("iface %p, view_source %p stub!\n", iface, view_source);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_application_RunWithActivationFactories(ICoreApplication *iface,
        IGetActivationFactory *factory)
{
    FIXME("iface %p, factory %p stub!\n", iface, factory);
    return E_NOTIMPL;
}

static const struct ICoreApplicationVtbl core_application_vtbl =
{
    core_application_QueryInterface,
    core_application_AddRef,
    core_application_Release,
    /* IInspectable methods */
    core_application_GetIids,
    core_application_GetRuntimeClassName,
    core_application_GetTrustLevel,
    /* ICoreApplication methods */
    core_application_get_Id,
    core_application_add_Suspending,
    core_application_remove_Suspending,
    core_application_add_Resuming,
    core_application_remove_Resuming,
    core_application_get_Properties,
    core_application_GetCurrentView,
    core_application_Run,
    core_application_RunWithActivationFactories,
};

static struct core_application core_application =
{
    {&activation_factory_vtbl},
    {&core_application_vtbl},
    1,
};

IActivationFactory *core_application_factory = &core_application.IActivationFactory_iface;
