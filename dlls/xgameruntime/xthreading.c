/*
 * Xbox Game runtime Library
 *  GDK Component: System API -> XAsync, XTaskQueue and XThread
 *
 * Written by Weather
 * Copyright 2026 Olivia Ryan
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

/*
 * A task queue has two ports, one for work and one for completions, and each
 * port runs the callbacks submitted to it as its dispatch mode says: on the
 * thread pool, there but one at a time, at once on the submitting thread, or
 * when the title calls XTaskQueueDispatch. An asynchronous call does its work
 * on the work port of its block's queue and reports on the completion port.
 *
 * A callback keeps the queue it was submitted through open, and a queue its
 * ports: nothing is freed under a callback that is still to run.
 */

#include "private.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(gdkc);

struct task
{
    struct list entry;          /* in its port's ready or delayed list */
    XTaskQueueHandle queue;     /* the queue it was submitted through */
    XTaskQueuePort side;
    XTaskQueueCallback *callback;
    void *context;
    TP_TIMER *timer;            /* of a delayed callback */
    BOOL cancelled;             /* taken out of the delayed list by a termination */
};

/* A queue over a port, in the port's list: a composite queue shares its ports
 * with the queue it was made from, and a callback queued on a port is to be
 * dispatched by whoever monitors that port, whichever queue it came in
 * through. */
struct port_user
{
    struct list entry;
    XTaskQueueHandle queue;
    XTaskQueuePort side;
};

struct XTaskQueuePortObject
{
    LONG ref;
    XTaskQueueDispatchMode mode;
    CRITICAL_SECTION cs;
    CONDITION_VARIABLE submitted;   /* a callback became ready: XTaskQueueDispatch waits for one */
    struct list ready;              /* in the order they became ready */
    struct list delayed;
    struct list users;              /* the queues over this port */
    BOOL draining;                  /* a pool thread runs the ready callbacks of a serialized port */
};

struct monitor
{
    XTaskQueueMonitorCallback *callback;
    void *context;
    UINT64 token;
};

struct XTaskQueueObject
{
    LONG ref;
    XTaskQueuePortHandle ports[2];
    struct port_user users[2];      /* its entries in its ports' user lists */
    CRITICAL_SECTION cs;
    CONDITION_VARIABLE idle;        /* none of its callbacks is outstanding */
    LONG outstanding;               /* the callbacks submitted through it that have not returned */
    BOOL terminated;
    XTaskQueueTerminatedCallback *terminatedCallback;   /* still to call, once idle */
    void *terminatedContext;
    struct monitor *monitors;
    UINT32 monitorCount;
    UINT32 monitorCapacity;
    UINT64 nextToken;
};

static void port_release( XTaskQueuePortHandle port )
{
    if (InterlockedDecrement( &port->ref )) return;
    DeleteCriticalSection( &port->cs );
    free( port );
}

static HRESULT port_create( XTaskQueueDispatchMode mode, XTaskQueuePortHandle *out )
{
    XTaskQueuePortHandle port;

    if (!(port = calloc( 1, sizeof(*port) ))) return E_OUTOFMEMORY;
    port->ref = 1;
    port->mode = mode;
    InitializeCriticalSection( &port->cs );
    InitializeConditionVariable( &port->submitted );
    list_init( &port->ready );
    list_init( &port->delayed );
    list_init( &port->users );
    *out = port;
    return S_OK;
}

static void queue_release( XTaskQueueHandle queue )
{
    if (InterlockedDecrement( &queue->ref )) return;
    for (XTaskQueuePort side = XTaskQueuePort_Work; side <= XTaskQueuePort_Completion; side++)
    {
        XTaskQueuePortHandle port = queue->ports[side];

        EnterCriticalSection( &port->cs );
        list_remove( &queue->users[side].entry );
        LeaveCriticalSection( &port->cs );
    }
    port_release( queue->ports[XTaskQueuePort_Work] );
    port_release( queue->ports[XTaskQueuePort_Completion] );
    DeleteCriticalSection( &queue->cs );
    free( queue->monitors );
    free( queue );
}

/* A queue over two ports, which it keeps. */
static HRESULT queue_create( XTaskQueuePortHandle work, XTaskQueuePortHandle completion, XTaskQueueHandle *out )
{
    XTaskQueueHandle queue;

    if (!(queue = calloc( 1, sizeof(*queue) ))) return E_OUTOFMEMORY;
    queue->ref = 1;
    queue->ports[XTaskQueuePort_Work] = work;
    queue->ports[XTaskQueuePort_Completion] = completion;
    InterlockedIncrement( &work->ref );
    InterlockedIncrement( &completion->ref );
    for (XTaskQueuePort side = XTaskQueuePort_Work; side <= XTaskQueuePort_Completion; side++)
    {
        XTaskQueuePortHandle port = queue->ports[side];

        queue->users[side].queue = queue;
        queue->users[side].side = side;
        EnterCriticalSection( &port->cs );
        list_add_tail( &port->users, &queue->users[side].entry );
        LeaveCriticalSection( &port->cs );
    }
    InitializeCriticalSection( &queue->cs );
    InitializeConditionVariable( &queue->idle );
    *out = queue;
    return S_OK;
}

/* Tells the queue's monitors that a callback is ready on one of its ports,
 * which is how a title that dispatches a port itself learns there is work. */
static void notify_monitors( XTaskQueueHandle queue, XTaskQueuePort side )
{
    struct monitor *monitors = NULL;
    UINT32 count;

    EnterCriticalSection( &queue->cs );
    if ((count = queue->monitorCount) && (monitors = malloc( count * sizeof(*monitors) )))
        memcpy( monitors, queue->monitors, count * sizeof(*monitors) );
    LeaveCriticalSection( &queue->cs );
    if (!monitors) return;
    for (UINT32 i = 0; i < count; i++) monitors[i].callback( monitors[i].context, queue, side );
    free( monitors );
}

/* Runs a callback, cancelled as well when its queue terminated meanwhile,
 * and gives back the queue it kept open. */
static void run_task( struct task *task, BOOLEAN canceled )
{
    XTaskQueueTerminatedCallback *terminated = NULL;
    XTaskQueueHandle queue = task->queue;
    void *context = NULL;

    EnterCriticalSection( &queue->cs );
    if (queue->terminated) canceled = TRUE;
    LeaveCriticalSection( &queue->cs );

    task->callback( task->context, canceled );
    free( task );

    EnterCriticalSection( &queue->cs );
    if (!--queue->outstanding)
    {
        WakeAllConditionVariable( &queue->idle );
        terminated = queue->terminatedCallback;
        context = queue->terminatedContext;
        queue->terminatedCallback = NULL;
    }
    LeaveCriticalSection( &queue->cs );
    if (terminated) terminated( context );
    queue_release( queue );
}

/* Runs the port's next ready callback, waiting timeout milliseconds for one. */
static BOOLEAN port_dispatch( XTaskQueuePortHandle port, UINT32 timeout )
{
    ULONGLONG deadline = GetTickCount64() + timeout;
    struct task *task = NULL;
    struct list *head;

    EnterCriticalSection( &port->cs );
    while (list_empty( &port->ready ) && timeout)
    {
        ULONGLONG now = GetTickCount64();
        DWORD wait = INFINITE;

        if (timeout != INFINITE)
        {
            if (now >= deadline) break;
            wait = deadline - now;
        }
        /* the clock says when the wait is over: a wait may end a little early, or for no reason */
        SleepConditionVariableCS( &port->submitted, &port->cs, wait );
    }
    if ((head = list_head( &port->ready )))
    {
        list_remove( head );
        task = LIST_ENTRY( head, struct task, entry );
    }
    LeaveCriticalSection( &port->cs );

    if (!task) return FALSE;
    run_task( task, FALSE );
    return TRUE;
}

static void CALLBACK pool_dispatch( TP_CALLBACK_INSTANCE *instance, void *context )
{
    XTaskQueuePortHandle port = context;

    port_dispatch( port, 0 );
    port_release( port );
}

/* A serialized port's callbacks run one after the other: one pool thread
 * runs them until none is ready. */
static void CALLBACK pool_drain( TP_CALLBACK_INSTANCE *instance, void *context )
{
    XTaskQueuePortHandle port = context;

    for (;;)
    {
        if (port_dispatch( port, 0 )) continue;
        EnterCriticalSection( &port->cs );
        if (list_empty( &port->ready ))
        {
            port->draining = FALSE;
            LeaveCriticalSection( &port->cs );
            break;
        }
        LeaveCriticalSection( &port->cs );
    }
    port_release( port );
}

/* Queues a ready callback on a port that does not run callbacks at once.
 * Returns whether a serialized port now needs a pool thread. The port's
 * section is held. */
static BOOL enqueue_ready( XTaskQueuePortHandle port, struct task *task )
{
    list_add_tail( &port->ready, &task->entry );
    if (port->mode != XTaskQueueDispatchMode_SerializedThreadPool || port->draining) return FALSE;
    return port->draining = TRUE;
}

/* Tells of the callback just queued: a dispatcher that waits for one, the
 * queue's monitors, and the pool for the ports it runs. */
/* Tells the monitors of every queue over the port, so that a callback queued
 * through a composite queue reaches the title that dispatches the port: it
 * monitors the queue the port came from, not the composite one. Snapshots the
 * queues first, because a monitor runs with no lock held. */
static void notify_port_monitors( XTaskQueuePortHandle port )
{
    struct port_user *user, *notify;
    SIZE_T count = 0, i = 0;

    EnterCriticalSection( &port->cs );
    LIST_FOR_EACH_ENTRY( user, &port->users, struct port_user, entry ) count++;
    if (!count || !(notify = malloc( count * sizeof(*notify) )))
    {
        LeaveCriticalSection( &port->cs );
        return;
    }
    LIST_FOR_EACH_ENTRY( user, &port->users, struct port_user, entry )
    {
        InterlockedIncrement( &user->queue->ref );
        notify[i++] = *user;
    }
    LeaveCriticalSection( &port->cs );

    while (i--)
    {
        notify_monitors( notify[i].queue, notify[i].side );
        queue_release( notify[i].queue );
    }
    free( notify );
}

static void announce_ready( XTaskQueueHandle queue, XTaskQueuePort side, BOOL drain )
{
    XTaskQueuePortHandle port = queue->ports[side];

    WakeConditionVariable( &port->submitted );
    notify_port_monitors( port );
    switch (port->mode)
    {
        case XTaskQueueDispatchMode_ThreadPool:
            InterlockedIncrement( &port->ref );
            if (!TrySubmitThreadpoolCallback( pool_dispatch, port, NULL )) pool_dispatch( NULL, port );
            break;
        case XTaskQueueDispatchMode_SerializedThreadPool:
            if (!drain) break;
            InterlockedIncrement( &port->ref );
            if (!TrySubmitThreadpoolCallback( pool_drain, port, NULL )) pool_drain( NULL, port );
            break;
        default:  /* the title dispatches the port itself */
            break;
    }
}

static void CALLBACK task_due( TP_CALLBACK_INSTANCE *instance, void *context, TP_TIMER *timer )
{
    struct task *task = context;
    XTaskQueueHandle queue = task->queue;
    XTaskQueuePort side = task->side;
    XTaskQueuePortHandle port = queue->ports[side];
    BOOL queued = FALSE, drain = FALSE;

    EnterCriticalSection( &port->cs );
    if (task->cancelled)
    {
        /* a termination took it, and waits for this callback before it frees it */
        LeaveCriticalSection( &port->cs );
        return;
    }
    list_remove( &task->entry );
    task->timer = NULL;
    if (port->mode != XTaskQueueDispatchMode_Immediate)
    {
        drain = enqueue_ready( port, task );
        queued = TRUE;
        /* the callback keeps its queue open only until it ran, which may be before it is announced */
        InterlockedIncrement( &queue->ref );
    }
    LeaveCriticalSection( &port->cs );
    CloseThreadpoolTimer( timer );

    if (!queued) run_task( task, FALSE );
    else
    {
        announce_ready( queue, side, drain );
        queue_release( queue );
    }
}

/* Submits a callback to one of a queue's ports. From then on it is either in
 * one of the port's lists or about to run, so that a termination finds it or
 * waits for it. */
static HRESULT submit_task( XTaskQueueHandle queue, XTaskQueuePort side, UINT32 delay, void *context, XTaskQueueCallback *callback )
{
    BOOL queued = FALSE, drain = FALSE;
    XTaskQueuePortHandle port;
    struct task *task;

    if (!queue || !callback || (side != XTaskQueuePort_Work && side != XTaskQueuePort_Completion)) return E_INVALIDARG;
    port = queue->ports[side];
    if (!(task = calloc( 1, sizeof(*task) ))) return E_OUTOFMEMORY;
    task->queue = queue;
    task->side = side;
    task->callback = callback;
    task->context = context;
    if (delay && !(task->timer = CreateThreadpoolTimer( task_due, task, NULL )))
    {
        free( task );
        return HRESULT_FROM_WIN32( GetLastError() );
    }

    EnterCriticalSection( &queue->cs );
    if (queue->terminated)
    {
        LeaveCriticalSection( &queue->cs );
        if (task->timer) CloseThreadpoolTimer( task->timer );
        free( task );
        return E_ABORT;
    }
    queue->outstanding++;
    /* one reference for the callback, one for this call */
    InterlockedExchangeAdd( &queue->ref, 2 );
    EnterCriticalSection( &port->cs );
    if (delay) list_add_tail( &port->delayed, &task->entry );
    else if (port->mode != XTaskQueueDispatchMode_Immediate)
    {
        drain = enqueue_ready( port, task );
        queued = TRUE;
    }
    LeaveCriticalSection( &port->cs );
    LeaveCriticalSection( &queue->cs );

    if (delay)
    {
        ULARGE_INTEGER due = { .QuadPart = -(LONGLONG)delay * 10000 };
        FILETIME when = { due.LowPart, due.HighPart };
        SetThreadpoolTimer( task->timer, &when, 0, 0 );
    }
    else if (queued) announce_ready( queue, side, drain );
    else run_task( task, FALSE );
    queue_release( queue );
    return S_OK;
}

struct x_threading
{
    IXThreadingImpl IXThreadingImpl_iface;
    LONG ref;
};

static inline struct x_threading *impl_from_IXThreadingImpl( IXThreadingImpl *iface )
{
    return CONTAINING_RECORD( iface, struct x_threading, IXThreadingImpl_iface );
}

static HRESULT WINAPI x_threading_QueryInterface( IXThreadingImpl *iface, REFIID iid, void **out )
{
    struct x_threading *impl = impl_from_IXThreadingImpl( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown        ) ||
        IsEqualGUID( iid, &IID_IXThreadingImpl ))
    {
        IXThreadingImpl_AddRef( *out = &impl->IXThreadingImpl_iface );
        return S_OK;
    }

    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI x_threading_AddRef( IXThreadingImpl *iface )
{
    struct x_threading *impl = impl_from_IXThreadingImpl( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );
    TRACE( "iface %p increasing refcount to %lu.\n", iface, ref );
    return ref;
}

static ULONG WINAPI x_threading_Release( IXThreadingImpl *iface )
{
    struct x_threading *impl = impl_from_IXThreadingImpl( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );
    TRACE( "iface %p decreasing refcount to %lu.\n", iface, ref );
    return ref;
}

/*
 * XAsync. A call's block belongs to the title, which may free it as soon as
 * its completion routine ran, or once it read the call's status when it gave
 * none. The call's own state lives apart from it: the block only names it,
 * until the provider cleaned up, and keeps the call's status after that.
 */

#define ASYNC_SIGNATURE 0x43595341  /* "ASYC" */

struct async_state
{
    LONG ref;
    XAsyncBlock *async;
    XAsyncProvider *provider;
    XAsyncProviderData data;
    const void *identity;
    XTaskQueueHandle queue;
    SIZE_T resultSize;      /* what the provider said its result takes */
    XAsyncCompletionRoutine *callback;  /* the block's, as the call completed */
    HRESULT status;
    HANDLE done;            /* the call completed, and its completion routine returned */
};

/* What a call keeps in the internal part of its block. */
struct async_internal
{
    struct async_state *state;  /* until the provider cleaned up */
    HRESULT status;             /* E_PENDING until the call completes */
    UINT32 signature;
};

C_ASSERT( sizeof(struct async_internal) <= sizeof(((XAsyncBlock *)0)->internal) );

/* Guards the internal part of every block. */
static SRWLOCK asyncLock = SRWLOCK_INIT;

static inline struct async_internal *async_internal( XAsyncBlock *async )
{
    return (struct async_internal *)async->internal;
}

static void async_release( struct async_state *state )
{
    if (InterlockedDecrement( &state->ref )) return;
    queue_release( state->queue );
    CloseHandle( state->done );
    free( state );
}

/* The state of the call the block names, kept until released. */
static struct async_state *async_acquire( XAsyncBlock *async, HRESULT *status )
{
    struct async_internal *internal = async_internal( async );
    struct async_state *state = NULL;

    AcquireSRWLockShared( &asyncLock );
    if (internal->signature == ASYNC_SIGNATURE)
    {
        *status = internal->status;
        if ((state = internal->state)) InterlockedIncrement( &state->ref );
    }
    else *status = E_INVALIDARG;
    ReleaseSRWLockShared( &asyncLock );
    return state;
}

/* The provider frees what it kept for the call, once: the block named the
 * state until now, and that reference goes with it. */
static void async_cleanup( struct async_state *state )
{
    state->provider( XAsyncOp_Cleanup, &state->data );
    async_release( state );
}

static void CALLBACK async_completed( void *context, BOOLEAN canceled )
{
    struct async_state *state = context;

    /* the routine runs even from a queue that terminates: its title waits for it */
    if (state->callback) state->callback( state->async );
    /* the title may have freed the block by now */
    SetEvent( state->done );
    async_release( state );
}

static void async_complete( struct async_state *state, HRESULT result, SIZE_T resultSize )
{
    struct async_internal *internal = async_internal( state->async );
    BOOL cleanup;

    /* a provider with more work to do says so by not completing */
    if (result == E_PENDING) return;
    if (FAILED(result)) resultSize = 0;

    AcquireSRWLockExclusive( &asyncLock );
    if (internal->signature != ASYNC_SIGNATURE || internal->state != state || internal->status != E_PENDING)
    {
        /* completed before: the first result stands */
        ReleaseSRWLockExclusive( &asyncLock );
        return;
    }
    /* once the status is set, a title that polls it may free the block */
    state->callback = state->async->callback;
    state->resultSize = resultSize;
    state->data.bufferSize = resultSize;
    internal->status = state->status = result;
    /* a result is read once, after which the provider cleans up; without one it does now */
    if ((cleanup = !resultSize)) internal->state = NULL;
    ReleaseSRWLockExclusive( &asyncLock );

    InterlockedIncrement( &state->ref );
    if (cleanup) async_cleanup( state );
    if (!state->callback || FAILED(submit_task( state->queue, XTaskQueuePort_Completion, 0, state, async_completed )))
        async_completed( state, FALSE );
}

static void CALLBACK async_work( void *context, BOOLEAN canceled )
{
    struct async_state *state = context;
    HRESULT hr;

    /* work scheduled before the call completed, as by a cancellation, has nothing left to do:
     * the provider may have cleaned up */
    AcquireSRWLockShared( &asyncLock );
    hr = state->status;
    ReleaseSRWLockShared( &asyncLock );
    if (hr == E_PENDING)
    {
        if (canceled) hr = E_ABORT;
        else hr = state->provider( XAsyncOp_DoWork, &state->data );
        /* a provider that succeeds completed the call itself, or scheduled more work */
        if (FAILED(hr)) async_complete( state, hr, 0 );
    }
    async_release( state );
}

static HRESULT WINAPI x_threading_XAsyncGetStatus( IXThreadingImpl *iface, XAsyncBlock *asyncBlock, BOOLEAN wait )
{
    struct async_state *state;
    HRESULT status;

    TRACE( "iface %p, asyncBlock %p, wait %d.\n", iface, asyncBlock, wait );

    if (!asyncBlock) return E_INVALIDARG;
    if (!(state = async_acquire( asyncBlock, &status ))) return status;
    if (wait)
    {
        WaitForSingleObject( state->done, INFINITE );
        status = state->status;
    }
    async_release( state );
    return status;
}

static HRESULT WINAPI x_threading_XAsyncGetResultSize( IXThreadingImpl *iface, XAsyncBlock *asyncBlock, SIZE_T *bufferSize )
{
    struct async_state *state;
    HRESULT status;

    TRACE( "iface %p, asyncBlock %p, bufferSize %p.\n", iface, asyncBlock, bufferSize );

    if (!asyncBlock || !bufferSize) return E_INVALIDARG;
    *bufferSize = 0;
    if (!(state = async_acquire( asyncBlock, &status ))) return status;
    if (SUCCEEDED(status)) *bufferSize = state->resultSize;
    async_release( state );
    return status;
}

static void WINAPI x_threading_XAsyncCancel( IXThreadingImpl *iface, XAsyncBlock *asyncBlock )
{
    struct async_state *state;
    HRESULT status;

    TRACE( "iface %p, asyncBlock %p.\n", iface, asyncBlock );

    if (!asyncBlock || !(state = async_acquire( asyncBlock, &status ))) return;
    /* its provider completes a call it could cancel with E_ABORT */
    if (status == E_PENDING) state->provider( XAsyncOp_Cancel, &state->data );
    async_release( state );
}

static HRESULT WINAPI run_provider( XAsyncOp op, const XAsyncProviderData *data )
{
    switch (op)
    {
        case XAsyncOp_Begin:
            return IXThreadingImpl_XAsyncSchedule( x_threading_impl, data->async, 0 );
        case XAsyncOp_DoWork:
            IXThreadingImpl_XAsyncComplete( x_threading_impl, data->async, ((XAsyncWork *)data->context)( data->async ), 0 );
            break;
        case XAsyncOp_GetResult:
        case XAsyncOp_Cancel:
        case XAsyncOp_Cleanup:
            break;
    }
    return S_OK;
}

static HRESULT WINAPI x_threading_XAsyncRun( IXThreadingImpl *iface, XAsyncBlock *asyncBlock, XAsyncWork *work )
{
    TRACE( "iface %p, asyncBlock %p, work %p.\n", iface, asyncBlock, work );
    if (!work) return E_INVALIDARG;
    return IXThreadingImpl_XAsyncBegin( iface, asyncBlock, work, NULL, "XAsyncRun", run_provider );
}

static HRESULT WINAPI x_threading_XAsyncBegin( IXThreadingImpl *iface, XAsyncBlock *asyncBlock, void *context, const void *identity, const char *identityName, XAsyncProvider *provider )
{
    struct async_internal *internal;
    struct async_state *state;
    HRESULT hr;

    TRACE( "iface %p, asyncBlock %p, context %p, identity %p, identityName %s, provider %p.\n", iface, asyncBlock, context, identity, debugstr_a( identityName ), provider );

    if (!asyncBlock || !provider) return E_INVALIDARG;
    if (!(state = calloc( 1, sizeof(*state) ))) return E_OUTOFMEMORY;
    /* a block without a queue runs on the process's */
    if (asyncBlock->queue) InterlockedIncrement( &(state->queue = asyncBlock->queue)->ref );
    else if (!IXThreadingImpl_XTaskQueueGetCurrentProcessTaskQueue( iface, &state->queue ))
    {
        free( state );
        return E_FAIL;
    }
    if (!(state->done = CreateEventW( NULL, TRUE, FALSE, NULL )))
    {
        hr = HRESULT_FROM_WIN32( GetLastError() );
        queue_release( state->queue );
        free( state );
        return hr;
    }
    state->ref = 1;  /* the block's */
    state->async = asyncBlock;
    state->provider = provider;
    state->identity = identity;
    state->status = E_PENDING;
    state->data.async = asyncBlock;
    state->data.context = context;

    internal = async_internal( asyncBlock );
    AcquireSRWLockExclusive( &asyncLock );
    internal->state = state;
    internal->status = E_PENDING;
    internal->signature = ASYNC_SIGNATURE;
    ReleaseSRWLockExclusive( &asyncLock );

    /* a provider that cannot begin fails the call, not its start: the title
     * then learns of both kinds of failure the same way */
    InterlockedIncrement( &state->ref );
    if (FAILED(hr = provider( XAsyncOp_Begin, &state->data ))) async_complete( state, hr, 0 );
    async_release( state );
    return S_OK;
}

static HRESULT WINAPI __PADDING__( IXThreadingImpl *iface )
{
    WARN( "iface %p padding function called! It's unknown what this function does.\n", iface );
    return E_NOTIMPL;
}

static HRESULT WINAPI x_threading_XAsyncSchedule( IXThreadingImpl *iface, XAsyncBlock *asyncBlock, UINT32 delayInMs )
{
    struct async_state *state;
    HRESULT hr;

    TRACE( "iface %p, asyncBlock %p, delayInMs %d.\n", iface, asyncBlock, delayInMs );

    if (!asyncBlock) return E_INVALIDARG;
    if (!(state = async_acquire( asyncBlock, &hr ))) return FAILED(hr) ? hr : E_INVALIDARG;
    /* the work keeps the state until it ran */
    if (FAILED(hr = submit_task( state->queue, XTaskQueuePort_Work, delayInMs, state, async_work ))) async_release( state );
    return hr;
}

static void WINAPI x_threading_XAsyncComplete( IXThreadingImpl *iface, XAsyncBlock *asyncBlock, HRESULT result, SIZE_T requiredBufferSize )
{
    struct async_state *state;
    HRESULT status;

    TRACE( "iface %p, asyncBlock %p, result %#lx, requiredBufferSize %Iu.\n", iface, asyncBlock, result, requiredBufferSize );

    if (!asyncBlock || !(state = async_acquire( asyncBlock, &status ))) return;
    async_complete( state, result, requiredBufferSize );
    async_release( state );
}

static HRESULT WINAPI x_threading_XAsyncGetResult( IXThreadingImpl *iface, XAsyncBlock *asyncBlock, const void *identity, SIZE_T bufferSize, void *buffer, SIZE_T *bufferUsed )
{
    struct async_state *state = NULL;
    struct async_internal *internal;
    HRESULT hr;

    TRACE( "iface %p asyncBlock %p, identity %p, bufferSize %Iu, buffer %p, bufferUsed %p.\n", iface, asyncBlock, identity, bufferSize, buffer, bufferUsed );

    if (bufferUsed) *bufferUsed = 0;
    if (!asyncBlock) return E_INVALIDARG;
    internal = async_internal( asyncBlock );

    AcquireSRWLockExclusive( &asyncLock );
    if (internal->signature != ASYNC_SIGNATURE) hr = E_INVALIDARG;
    else if (FAILED(hr = internal->status)) /* pending, or failed */;
    /* a call without a result, or whose result was read */
    else if (!(state = internal->state)) hr = HRESULT_FROM_WIN32( ERROR_NOT_SUPPORTED );
    else if (identity != state->identity || !buffer) hr = E_INVALIDARG;
    else if (bufferSize < state->resultSize) hr = HRESULT_FROM_WIN32( ERROR_INSUFFICIENT_BUFFER );
    else internal->state = NULL;  /* this reader has the result, and the block's reference */
    ReleaseSRWLockExclusive( &asyncLock );
    if (FAILED(hr)) return hr;

    state->data.buffer = buffer;
    state->data.bufferSize = bufferSize;
    if (SUCCEEDED(hr = state->provider( XAsyncOp_GetResult, &state->data )) && bufferUsed) *bufferUsed = state->resultSize;
    async_cleanup( state );
    return hr;
}

static BOOL valid_mode( XTaskQueueDispatchMode mode )
{
    return mode == XTaskQueueDispatchMode_Manual || mode == XTaskQueueDispatchMode_ThreadPool ||
           mode == XTaskQueueDispatchMode_SerializedThreadPool || mode == XTaskQueueDispatchMode_Immediate;
}

static HRESULT WINAPI x_threading_XTaskQueueCreate( IXThreadingImpl *iface, XTaskQueueDispatchMode workDispatchMode, XTaskQueueDispatchMode completionDispatchMode, XTaskQueueHandle *queue )
{
    XTaskQueuePortHandle work, completion;
    HRESULT hr;

    TRACE( "iface %p, workDispatchMode %d, completionDispatchMode %d, queue %p.\n", iface, workDispatchMode, completionDispatchMode, queue );

    if (!queue || !valid_mode( workDispatchMode ) || !valid_mode( completionDispatchMode )) return E_INVALIDARG;
    *queue = NULL;
    if (FAILED(hr = port_create( workDispatchMode, &work ))) return hr;
    if (SUCCEEDED(hr = port_create( completionDispatchMode, &completion )))
    {
        hr = queue_create( work, completion, queue );
        port_release( completion );
    }
    port_release( work );
    return hr;
}

static HRESULT WINAPI x_threading_XTaskQueueCreateComposite( IXThreadingImpl *iface, XTaskQueuePortHandle workPort, XTaskQueuePortHandle completionPort, XTaskQueueHandle *queue )
{
    TRACE( "iface %p, workPort %p, completionPort %p, queue %p.\n", iface, workPort, completionPort, queue );
    if (!workPort || !completionPort || !queue) return E_INVALIDARG;
    return queue_create( workPort, completionPort, queue );
}

/* A queue's ports are its own: their handles are not closed, and are good
 * for as long as the queue is. */
static HRESULT WINAPI x_threading_XTaskQueueGetPort( IXThreadingImpl *iface, XTaskQueueHandle queue, XTaskQueuePort port, XTaskQueuePortHandle *portHandle )
{
    TRACE( "iface %p, queue %p, port %d, portHandle %p.\n", iface, queue, port, portHandle );
    if (!queue || !portHandle || (port != XTaskQueuePort_Work && port != XTaskQueuePort_Completion)) return E_INVALIDARG;
    *portHandle = queue->ports[port];
    return S_OK;
}

static HRESULT WINAPI x_threading_XTaskQueueDuplicateHandle( IXThreadingImpl *iface, XTaskQueueHandle queueHandle, XTaskQueueHandle *duplicatedHandle )
{
    TRACE( "iface %p, queueHandle %p, duplicatedHandle %p.\n", iface, queueHandle, duplicatedHandle );
    if (!queueHandle || !duplicatedHandle) return E_INVALIDARG;
    InterlockedIncrement( &queueHandle->ref );
    *duplicatedHandle = queueHandle;
    return S_OK;
}

static BOOLEAN WINAPI x_threading_XTaskQueueDispatch( IXThreadingImpl *iface, XTaskQueueHandle queue, XTaskQueuePort port, UINT32 timeoutInMs )
{
    XTaskQueuePortHandle handle;
    BOOLEAN dispatched;

    TRACE( "iface %p, queue %p, port %d, timeoutInMs %d.\n", iface, queue, port, timeoutInMs );

    if (!queue || (port != XTaskQueuePort_Work && port != XTaskQueuePort_Completion)) return FALSE;
    /* the callback it runs may close the queue's last handle */
    InterlockedIncrement( &(handle = queue->ports[port])->ref );
    dispatched = port_dispatch( handle, timeoutInMs );
    port_release( handle );
    return dispatched;
}

static void WINAPI x_threading_XTaskQueueCloseHandle( IXThreadingImpl *iface, XTaskQueueHandle queue )
{
    TRACE( "iface %p, queue %p.\n", iface, queue );
    if (queue) queue_release( queue );
}

static HRESULT WINAPI x_threading_XTaskQueueSubmitCallback( IXThreadingImpl *iface, XTaskQueueHandle queue, XTaskQueuePort port, void *callbackContext, XTaskQueueCallback *callback )
{
    TRACE( "iface %p, queue %p, port %d, callbackContext %p, callback %p.\n", iface, queue, port, callbackContext, callback );
    return submit_task( queue, port, 0, callbackContext, callback );
}

static HRESULT WINAPI x_threading_XTaskQueueSubmitDelayedCallback( IXThreadingImpl *iface, XTaskQueueHandle queue, XTaskQueuePort port, UINT32 delayMs, void *callbackContext, XTaskQueueCallback *callback )
{
    TRACE( "iface %p, queue %p, port %d, delayMs %d, callbackContext %p, callback %p.\n", iface, queue, port, delayMs, callbackContext, callback );
    return submit_task( queue, port, delayMs, callbackContext, callback );
}

static HRESULT WINAPI x_threading_XTaskQueueRegisterWaiter( IXThreadingImpl *iface, XTaskQueueHandle queue, XTaskQueuePort port, HANDLE waitHandle, void *callbackContext, XTaskQueueCallback *callback, XTaskQueueRegistrationToken *token )
{
    FIXME( "iface %p, queue %p, port %d, waitHandle %p, callbackContext %p, callback %p, token %p stub!\n", iface, queue, port, waitHandle, callbackContext, callback, token );
    return E_NOTIMPL;
}

static void WINAPI x_threading_XTaskQueueUnregisterWaiter( IXThreadingImpl *iface, XTaskQueueHandle queue, XTaskQueueRegistrationToken token )
{
    FIXME( "iface %p, queue %p, token %p stub!\n", iface, queue, &token );
}

/* Takes the callbacks submitted through the queue out of one of its ports,
 * which a composite queue shares with others. */
static void take_tasks( XTaskQueueHandle queue, XTaskQueuePort side, struct list *taken )
{
    XTaskQueuePortHandle port = queue->ports[side];
    struct task *task, *next;

    EnterCriticalSection( &port->cs );
    LIST_FOR_EACH_ENTRY_SAFE( task, next, &port->ready, struct task, entry )
    {
        if (task->queue != queue || task->side != side) continue;
        list_remove( &task->entry );
        list_add_tail( taken, &task->entry );
    }
    LIST_FOR_EACH_ENTRY_SAFE( task, next, &port->delayed, struct task, entry )
    {
        if (task->queue != queue || task->side != side) continue;
        list_remove( &task->entry );
        list_add_tail( taken, &task->entry );
        task->cancelled = TRUE;
    }
    LeaveCriticalSection( &port->cs );
}

/* The queue takes no more callbacks, and those still to run are cancelled:
 * each is called once more, told so. Its handle stays the caller's to close. */
static HRESULT WINAPI x_threading_XTaskQueueTerminate( IXThreadingImpl *iface, XTaskQueueHandle queue, BOOLEAN wait, void *callbackContext, XTaskQueueTerminatedCallback *callback )
{
    struct list taken = LIST_INIT( taken );
    struct task *task, *next;

    TRACE( "iface %p, queue %p, wait %d, callbackContext %p, callback %p.\n", iface, queue, wait, callbackContext, callback );

    if (!queue) return E_INVALIDARG;
    EnterCriticalSection( &queue->cs );
    if (queue->terminated)
    {
        LeaveCriticalSection( &queue->cs );
        return E_ABORT;
    }
    queue->terminated = TRUE;
    queue->terminatedCallback = callback;
    queue->terminatedContext = callbackContext;
    queue->outstanding++;  /* the termination itself, until it cancelled what it found */
    LeaveCriticalSection( &queue->cs );

    take_tasks( queue, XTaskQueuePort_Work, &taken );
    take_tasks( queue, XTaskQueuePort_Completion, &taken );
    LIST_FOR_EACH_ENTRY_SAFE( task, next, &taken, struct task, entry )
    {
        list_remove( &task->entry );
        if (task->timer)
        {
            /* its timer may be firing: it leaves the callback alone, and is waited for */
            SetThreadpoolTimer( task->timer, NULL, 0, 0 );
            WaitForThreadpoolTimerCallbacks( task->timer, TRUE );
            CloseThreadpoolTimer( task->timer );
        }
        run_task( task, TRUE );
    }

    EnterCriticalSection( &queue->cs );
    queue->outstanding--;
    while (wait && queue->outstanding) SleepConditionVariableCS( &queue->idle, &queue->cs, INFINITE );
    if (!queue->outstanding)
    {
        WakeAllConditionVariable( &queue->idle );
        callback = queue->terminatedCallback;
        callbackContext = queue->terminatedContext;
        queue->terminatedCallback = NULL;
    }
    else callback = NULL;  /* the last of its callbacks to return calls it */
    LeaveCriticalSection( &queue->cs );
    if (callback) callback( callbackContext );
    return S_OK;
}

static HRESULT WINAPI x_threading_XTaskQueueRegisterMonitor( IXThreadingImpl *iface, XTaskQueueHandle queue, void *callbackContext, XTaskQueueMonitorCallback *callback, XTaskQueueRegistrationToken *token )
{
    TRACE( "iface %p, queue %p, callbackContext %p, callback %p, token %p.\n", iface, queue, callbackContext, callback, token );

    if (!queue || !callback || !token) return E_POINTER;
    EnterCriticalSection( &queue->cs );
    if (queue->monitorCount == queue->monitorCapacity)
    {
        UINT32 capacity = queue->monitorCapacity ? queue->monitorCapacity * 2 : 4;
        struct monitor *monitors;
        if (!(monitors = realloc( queue->monitors, capacity * sizeof(*monitors) )))
        {
            LeaveCriticalSection( &queue->cs );
            return E_OUTOFMEMORY;
        }
        queue->monitorCapacity = capacity;
        queue->monitors = monitors;
    }
    token->token = ++queue->nextToken;
    queue->monitors[queue->monitorCount].callback = callback;
    queue->monitors[queue->monitorCount].context = callbackContext;
    queue->monitors[queue->monitorCount++].token = token->token;
    LeaveCriticalSection( &queue->cs );
    return S_OK;
}

static void WINAPI x_threading_XTaskQueueUnregisterMonitor( IXThreadingImpl *iface, XTaskQueueHandle queue, XTaskQueueRegistrationToken token )
{
    TRACE( "iface %p, queue %p, token %I64u.\n", iface, queue, token.token );

    if (!queue) return;
    EnterCriticalSection( &queue->cs );
    for (UINT32 i = 0; i < queue->monitorCount; i++)
    {
        if (queue->monitors[i].token != token.token) continue;
        memmove( queue->monitors + i, queue->monitors + i + 1, (--queue->monitorCount - i) * sizeof(*queue->monitors) );
        break;
    }
    LeaveCriticalSection( &queue->cs );
}

static BOOLEAN WINAPI x_threading_XTaskQueueGetCurrentProcessTaskQueue( IXThreadingImpl *iface, XTaskQueueHandle *queue )
{
    TRACE( "iface %p, queue %p.\n", iface, queue );
    EnterCriticalSection( &processQueueSection );
    if (!processQueue)
    {
        LeaveCriticalSection( &processQueueSection );
        return FALSE;
    }
    InterlockedIncrement( &processQueue->ref );
    *queue = processQueue;
    LeaveCriticalSection( &processQueueSection );
    return TRUE;
}

static void WINAPI x_threading_XTaskQueueSetCurrentProcessTaskQueue( IXThreadingImpl *iface, XTaskQueueHandle queue )
{
    XTaskQueueHandle previous;

    TRACE( "iface %p, queue %p.\n", iface, queue );
    EnterCriticalSection( &processQueueSection );
    previous = processQueue;
    if (queue) InterlockedIncrement( &queue->ref );
    processQueue = queue;
    LeaveCriticalSection( &processQueueSection );
    if (previous) queue_release( previous );
}

static HRESULT WINAPI x_threading_XThreadSetTimeSensitive( IXThreadingImpl *iface, BOOLEAN isTimeSensitiveThread )
{
    TRACE( "iface %p, isTimeSensitiveThread %d.\n", iface, isTimeSensitiveThread );
    if (!TlsSetValue( tlsIndex, (void *)(UINT_PTR)isTimeSensitiveThread )) return HRESULT_FROM_WIN32( GetLastError() );
    return S_OK;
}

static void WINAPI x_threading_XThreadAssertNotTimeSensitive( IXThreadingImpl *iface )
{
    TRACE( "iface %p.\n", iface );
    if (TlsGetValue( tlsIndex )) DebugBreak();
}

static BOOLEAN WINAPI x_threading_XThreadIsTimeSensitive( IXThreadingImpl *iface )
{
    TRACE( "iface %p.\n", iface );
    return TlsGetValue( tlsIndex ) ? 1 : 0;
}

static const struct IXThreadingImplVtbl x_threading_vtbl =
{
    x_threading_QueryInterface,
    x_threading_AddRef,
    x_threading_Release,
    /* IXThreadingImpl methods */
    x_threading_XAsyncGetStatus,
    x_threading_XAsyncGetResultSize,
    x_threading_XAsyncCancel,
    x_threading_XAsyncRun,
    x_threading_XAsyncBegin,
    __PADDING__,
    x_threading_XAsyncSchedule,
    x_threading_XAsyncComplete,
    x_threading_XAsyncGetResult,
    x_threading_XTaskQueueCreate,
    x_threading_XTaskQueueCreateComposite,
    x_threading_XTaskQueueGetPort,
    x_threading_XTaskQueueDuplicateHandle,
    x_threading_XTaskQueueDispatch,
    x_threading_XTaskQueueCloseHandle,
    x_threading_XTaskQueueSubmitCallback,
    x_threading_XTaskQueueSubmitDelayedCallback,
    x_threading_XTaskQueueRegisterWaiter,
    x_threading_XTaskQueueUnregisterWaiter,
    x_threading_XTaskQueueTerminate,
    x_threading_XTaskQueueRegisterMonitor,
    x_threading_XTaskQueueUnregisterMonitor,
    x_threading_XTaskQueueGetCurrentProcessTaskQueue,
    x_threading_XTaskQueueSetCurrentProcessTaskQueue,
    x_threading_XThreadSetTimeSensitive,
    __PADDING__,
    x_threading_XThreadAssertNotTimeSensitive,
    x_threading_XThreadIsTimeSensitive
};

static struct x_threading x_threading =
{
    {&x_threading_vtbl},
    0,
};

IXThreadingImpl *x_threading_impl = &x_threading.IXThreadingImpl_iface;
