/*
 * Tests the Xbox runtime's task queues and asynchronous calls as a title uses
 * them: through the interface xgameruntime.dll hands out, with the layouts the
 * GDK gives its blocks. A Windows program: build it with llvm-mingw and run it
 * with a Wine that has the runtime (see run.sh).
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
typedef struct XTaskQueueObject *XTaskQueueHandle;
typedef struct XTaskQueuePortObject *XTaskQueuePortHandle;
typedef struct { UINT64 token; } XTaskQueueRegistrationToken;
typedef void CALLBACK XTaskQueueCallback( void *context, BOOLEAN canceled );
typedef void CALLBACK XTaskQueueMonitorCallback( void *context, XTaskQueueHandle queue, UINT32 port );
typedef void CALLBACK XTaskQueueTerminatedCallback( void *context );

typedef struct XAsyncBlock XAsyncBlock;
typedef void CALLBACK XAsyncCompletionRoutine( XAsyncBlock *async );
typedef HRESULT CALLBACK XAsyncWork( XAsyncBlock *async );

struct XAsyncBlock
{
    XTaskQueueHandle queue;
    void *context;
    XAsyncCompletionRoutine *callback;
    unsigned char internal[sizeof(void *) * 4];
};

typedef enum { OP_BEGIN, OP_DO_WORK, OP_GET_RESULT, OP_CANCEL, OP_CLEANUP } XAsyncOp;

typedef struct
{
    XAsyncBlock *async;
    SIZE_T bufferSize;
    void *buffer;
    void *context;
} XAsyncProviderData;

typedef HRESULT CALLBACK XAsyncProvider( XAsyncOp op, const XAsyncProviderData *data );

enum { MANUAL, THREAD_POOL, SERIALIZED, IMMEDIATE };
enum { WORK, COMPLETION };

typedef struct IXThreadingImpl { const struct IXThreadingImplVtbl *vtbl; } IXThreadingImpl;

struct IXThreadingImplVtbl
{
    HRESULT (WINAPI *QueryInterface)( IXThreadingImpl *, REFIID, void ** );
    ULONG   (WINAPI *AddRef)( IXThreadingImpl * );
    ULONG   (WINAPI *Release)( IXThreadingImpl * );
    HRESULT (WINAPI *XAsyncGetStatus)( IXThreadingImpl *, XAsyncBlock *, BOOLEAN );
    HRESULT (WINAPI *XAsyncGetResultSize)( IXThreadingImpl *, XAsyncBlock *, SIZE_T * );
    void    (WINAPI *XAsyncCancel)( IXThreadingImpl *, XAsyncBlock * );
    HRESULT (WINAPI *XAsyncRun)( IXThreadingImpl *, XAsyncBlock *, XAsyncWork * );
    HRESULT (WINAPI *XAsyncBegin)( IXThreadingImpl *, XAsyncBlock *, void *, const void *, const char *, XAsyncProvider * );
    HRESULT (WINAPI *unknown)( IXThreadingImpl * );
    HRESULT (WINAPI *XAsyncSchedule)( IXThreadingImpl *, XAsyncBlock *, UINT32 );
    void    (WINAPI *XAsyncComplete)( IXThreadingImpl *, XAsyncBlock *, HRESULT, SIZE_T );
    HRESULT (WINAPI *XAsyncGetResult)( IXThreadingImpl *, XAsyncBlock *, const void *, SIZE_T, void *, SIZE_T * );
    HRESULT (WINAPI *XTaskQueueCreate)( IXThreadingImpl *, UINT32, UINT32, XTaskQueueHandle * );
    HRESULT (WINAPI *XTaskQueueCreateComposite)( IXThreadingImpl *, XTaskQueuePortHandle, XTaskQueuePortHandle, XTaskQueueHandle * );
    HRESULT (WINAPI *XTaskQueueGetPort)( IXThreadingImpl *, XTaskQueueHandle, UINT32, XTaskQueuePortHandle * );
    HRESULT (WINAPI *XTaskQueueDuplicateHandle)( IXThreadingImpl *, XTaskQueueHandle, XTaskQueueHandle * );
    BOOLEAN (WINAPI *XTaskQueueDispatch)( IXThreadingImpl *, XTaskQueueHandle, UINT32, UINT32 );
    void    (WINAPI *XTaskQueueCloseHandle)( IXThreadingImpl *, XTaskQueueHandle );
    HRESULT (WINAPI *XTaskQueueSubmitCallback)( IXThreadingImpl *, XTaskQueueHandle, UINT32, void *, XTaskQueueCallback * );
    HRESULT (WINAPI *XTaskQueueSubmitDelayedCallback)( IXThreadingImpl *, XTaskQueueHandle, UINT32, UINT32, void *, XTaskQueueCallback * );
    HRESULT (WINAPI *XTaskQueueRegisterWaiter)( IXThreadingImpl *, XTaskQueueHandle, UINT32, HANDLE, void *, XTaskQueueCallback *, XTaskQueueRegistrationToken * );
    void    (WINAPI *XTaskQueueUnregisterWaiter)( IXThreadingImpl *, XTaskQueueHandle, XTaskQueueRegistrationToken );
    HRESULT (WINAPI *XTaskQueueTerminate)( IXThreadingImpl *, XTaskQueueHandle, BOOLEAN, void *, XTaskQueueTerminatedCallback * );
    HRESULT (WINAPI *XTaskQueueRegisterMonitor)( IXThreadingImpl *, XTaskQueueHandle, void *, XTaskQueueMonitorCallback *, XTaskQueueRegistrationToken * );
    void    (WINAPI *XTaskQueueUnregisterMonitor)( IXThreadingImpl *, XTaskQueueHandle, XTaskQueueRegistrationToken );
    BOOLEAN (WINAPI *XTaskQueueGetCurrentProcessTaskQueue)( IXThreadingImpl *, XTaskQueueHandle * );
    void    (WINAPI *XTaskQueueSetCurrentProcessTaskQueue)( IXThreadingImpl *, XTaskQueueHandle );
};

static const GUID threading_id = { 0x073b7dcb, 0x1fcf, 0x4030, { 0x94, 0xbe, 0xe3, 0xc9, 0xeb, 0x62, 0x34, 0x28 } };

static IXThreadingImpl *x;
static LONG failures;

#define CHECK( condition ) \
    do { if (!(condition)) { InterlockedIncrement( &failures ); printf( "%s:%d: %s\n", __FILE__, __LINE__, #condition ); } } while (0)

/* What reading a result answers when the buffer is too small, and when there is none to read. */
#define RESULT_TOO_LARGE ((HRESULT)0x8007007a)
#define NO_RESULT        ((HRESULT)0x80070032)

/* What the callbacks of a test record. */
struct record
{
    LONG calls;
    LONG canceled;
    LONG order[64];
    LONG running;
    LONG overlapped;
    DWORD thread;
    HANDLE done;
    LONG expected;
};

struct call
{
    struct record *record;
    LONG number;
};

static void CALLBACK note( void *context, BOOLEAN canceled )
{
    struct call *call = context;
    struct record *record = call->record;
    LONG index = InterlockedIncrement( &record->calls ) - 1;

    if (index < (LONG)ARRAYSIZE(record->order)) record->order[index] = call->number;
    if (canceled) InterlockedIncrement( &record->canceled );
    record->thread = GetCurrentThreadId();
    if (record->done && index + 1 == record->expected) SetEvent( record->done );
}

/* Stays long enough for a second callback to overlap it, if any may. */
static void CALLBACK linger( void *context, BOOLEAN canceled )
{
    struct call *call = context;
    struct record *record = call->record;

    if (InterlockedIncrement( &record->running ) > 1) InterlockedIncrement( &record->overlapped );
    Sleep( 2 );
    InterlockedDecrement( &record->running );
    note( context, canceled );
}

static void test_manual_queue(void)
{
    struct record record = { 0 };
    struct call calls[3] = { { &record, 1 }, { &record, 2 }, { &record, 3 } };
    XTaskQueueHandle queue = NULL;
    DWORD started;

    CHECK( x->vtbl->XTaskQueueCreate( x, MANUAL, MANUAL, &queue ) == S_OK && queue );
    CHECK( x->vtbl->XTaskQueueCreate( x, 4, MANUAL, &queue ) == E_INVALIDARG );
    /* nothing runs until the title dispatches, then one callback at a time, in order */
    for (int i = 0; i < 3; i++) CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &calls[i], note ) == S_OK );
    CHECK( !record.calls );
    CHECK( !x->vtbl->XTaskQueueDispatch( x, queue, COMPLETION, 0 ) );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) && record.calls == 1 );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) && x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) );
    CHECK( record.calls == 3 && record.order[0] == 1 && record.order[1] == 2 && record.order[2] == 3 && !record.canceled );
    CHECK( record.thread == GetCurrentThreadId() );

    /* an empty port costs the timeout */
    started = GetTickCount();
    CHECK( !x->vtbl->XTaskQueueDispatch( x, queue, WORK, 100 ) );
    CHECK( GetTickCount() - started >= 90 && GetTickCount() - started < 2000 );

    /* a delayed callback is ready once its delay passed, and a waiting dispatch runs it then */
    started = GetTickCount();
    CHECK( x->vtbl->XTaskQueueSubmitDelayedCallback( x, queue, COMPLETION, 150, &calls[0], note ) == S_OK );
    CHECK( !x->vtbl->XTaskQueueDispatch( x, queue, COMPLETION, 0 ) );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, COMPLETION, 5000 ) );
    CHECK( GetTickCount() - started >= 130 && record.calls == 4 );

    x->vtbl->XTaskQueueCloseHandle( x, queue );
}

struct monitored
{
    LONG calls;
    LONG ports[2];
    XTaskQueueHandle queue;
};

static void CALLBACK monitor( void *context, XTaskQueueHandle queue, UINT32 port )
{
    struct monitored *monitored = context;

    InterlockedIncrement( &monitored->calls );
    if (port < 2) InterlockedIncrement( &monitored->ports[port] );
    monitored->queue = queue;
}

static void test_monitors(void)
{
    struct record record = { 0 };
    struct call call = { &record, 1 };
    struct monitored monitored = { 0 };
    XTaskQueueRegistrationToken token = { 0 };
    XTaskQueueHandle queue = NULL;

    CHECK( x->vtbl->XTaskQueueCreate( x, MANUAL, MANUAL, &queue ) == S_OK );
    CHECK( x->vtbl->XTaskQueueRegisterMonitor( x, queue, &monitored, monitor, &token ) == S_OK );
    /* a title that dispatches a port itself learns of each callback as it is submitted */
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, COMPLETION, &call, note ) == S_OK );
    CHECK( monitored.calls == 1 && monitored.ports[COMPLETION] == 1 && monitored.queue == queue && !record.calls );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &call, note ) == S_OK );
    CHECK( monitored.calls == 2 && monitored.ports[WORK] == 1 );
    x->vtbl->XTaskQueueUnregisterMonitor( x, queue, token );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &call, note ) == S_OK );
    CHECK( monitored.calls == 2 );
    while (x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 )) /* run what was submitted */;
    while (x->vtbl->XTaskQueueDispatch( x, queue, COMPLETION, 0 )) /* likewise */;
    CHECK( record.calls == 3 );
    x->vtbl->XTaskQueueCloseHandle( x, queue );
}

static void test_pool_queues(void)
{
    struct record record = { .done = CreateEventW( NULL, TRUE, FALSE, NULL ), .expected = 40 };
    struct call calls[40];
    XTaskQueueHandle queue = NULL;

    for (int i = 0; i < 40; i++) calls[i] = (struct call){ &record, i };

    /* the pool runs every callback, off the submitting thread */
    CHECK( x->vtbl->XTaskQueueCreate( x, THREAD_POOL, THREAD_POOL, &queue ) == S_OK );
    for (int i = 0; i < 40; i++) CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, i % 2, &calls[i], note ) == S_OK );
    CHECK( WaitForSingleObject( record.done, 10000 ) == WAIT_OBJECT_0 );
    CHECK( record.calls == 40 && record.thread != GetCurrentThreadId() );
    x->vtbl->XTaskQueueCloseHandle( x, queue );

    /* a serialized port runs them one at a time, in the order they came */
    ResetEvent( record.done );
    record.calls = record.canceled = 0;
    CHECK( x->vtbl->XTaskQueueCreate( x, SERIALIZED, MANUAL, &queue ) == S_OK );
    for (int i = 0; i < 40; i++) CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &calls[i], linger ) == S_OK );
    CHECK( WaitForSingleObject( record.done, 10000 ) == WAIT_OBJECT_0 );
    CHECK( record.calls == 40 && !record.overlapped );
    for (int i = 0; i < 40; i++) CHECK( record.order[i] == i );
    x->vtbl->XTaskQueueCloseHandle( x, queue );

    /* an immediate port runs a callback as it is submitted, on that thread */
    record.calls = 0;
    record.thread = 0;
    record.expected = 0;
    CHECK( x->vtbl->XTaskQueueCreate( x, IMMEDIATE, IMMEDIATE, &queue ) == S_OK );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &calls[0], note ) == S_OK );
    CHECK( record.calls == 1 && record.thread == GetCurrentThreadId() );
    x->vtbl->XTaskQueueCloseHandle( x, queue );
    CloseHandle( record.done );
}

static void CALLBACK terminated( void *context )
{
    InterlockedIncrement( context );
}

static void test_termination(void)
{
    struct record record = { 0 };
    struct call calls[3] = { { &record, 1 }, { &record, 2 }, { &record, 3 } };
    XTaskQueueHandle queue = NULL, composite = NULL;
    XTaskQueuePortHandle work = NULL, completion = NULL;
    LONG ended = 0;

    /* a terminated queue cancels what it holds, delayed callbacks too, and takes no more */
    CHECK( x->vtbl->XTaskQueueCreate( x, MANUAL, MANUAL, &queue ) == S_OK );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &calls[0], note ) == S_OK );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, COMPLETION, &calls[1], note ) == S_OK );
    CHECK( x->vtbl->XTaskQueueSubmitDelayedCallback( x, queue, WORK, 60000, &calls[2], note ) == S_OK );
    CHECK( x->vtbl->XTaskQueueTerminate( x, queue, TRUE, &ended, terminated ) == S_OK );
    CHECK( record.calls == 3 && record.canceled == 3 && ended == 1 );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &calls[0], note ) == E_ABORT );
    CHECK( !x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) && record.calls == 3 );
    x->vtbl->XTaskQueueCloseHandle( x, queue );

    /* a composite queue borrows its ports: ending it leaves their own queue as it was */
    record.calls = record.canceled = 0;
    CHECK( x->vtbl->XTaskQueueCreate( x, MANUAL, MANUAL, &queue ) == S_OK );
    CHECK( x->vtbl->XTaskQueueGetPort( x, queue, WORK, &work ) == S_OK && work );
    CHECK( x->vtbl->XTaskQueueGetPort( x, queue, COMPLETION, &completion ) == S_OK && completion && completion != work );
    CHECK( x->vtbl->XTaskQueueCreateComposite( x, work, completion, &composite ) == S_OK && composite );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, composite, WORK, &calls[0], note ) == S_OK );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &calls[1], note ) == S_OK );
    /* what one submits, the other dispatches: the port is the same */
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) && record.calls == 1 && record.order[0] == 1 );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, composite, WORK, &calls[2], note ) == S_OK );
    CHECK( x->vtbl->XTaskQueueTerminate( x, composite, TRUE, NULL, NULL ) == S_OK );
    CHECK( record.calls == 2 && record.canceled == 1 && record.order[1] == 3 );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) && record.calls == 3 && record.canceled == 1 );
    CHECK( x->vtbl->XTaskQueueSubmitCallback( x, queue, WORK, &calls[0], note ) == S_OK );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) );
    x->vtbl->XTaskQueueCloseHandle( x, composite );
    x->vtbl->XTaskQueueCloseHandle( x, queue );
}

static void test_process_queue(void)
{
    XTaskQueueHandle queue = NULL, own = NULL, current = NULL;

    /* a process has a queue from the start */
    CHECK( x->vtbl->XTaskQueueGetCurrentProcessTaskQueue( x, &queue ) && queue );
    x->vtbl->XTaskQueueSetCurrentProcessTaskQueue( x, NULL );
    CHECK( !x->vtbl->XTaskQueueGetCurrentProcessTaskQueue( x, &current ) );
    CHECK( x->vtbl->XTaskQueueCreate( x, MANUAL, MANUAL, &own ) == S_OK );
    x->vtbl->XTaskQueueSetCurrentProcessTaskQueue( x, own );
    CHECK( x->vtbl->XTaskQueueGetCurrentProcessTaskQueue( x, &current ) && current == own );
    x->vtbl->XTaskQueueCloseHandle( x, current );
    x->vtbl->XTaskQueueCloseHandle( x, own );
    x->vtbl->XTaskQueueSetCurrentProcessTaskQueue( x, queue );
    x->vtbl->XTaskQueueCloseHandle( x, queue );
}

static LONG routines;

static void CALLBACK routine( XAsyncBlock *async )
{
    InterlockedIncrement( &routines );
    if (async->context) SetEvent( async->context );
}

static HRESULT CALLBACK succeed( XAsyncBlock *async )
{
    (void)async;
    return S_OK;
}

static HRESULT CALLBACK fail( XAsyncBlock *async )
{
    (void)async;
    return E_ACCESSDENIED;
}

static void test_async_run(void)
{
    XTaskQueueHandle queue = NULL;
    XAsyncBlock async = { 0 };
    SIZE_T size = 1;
    char byte;

    CHECK( sizeof(async.internal) == 32 );
    CHECK( x->vtbl->XTaskQueueCreate( x, MANUAL, MANUAL, &queue ) == S_OK );

    /* work on the work port, then the title's routine on the completion port */
    routines = 0;
    async.queue = queue;
    async.callback = routine;
    CHECK( x->vtbl->XAsyncRun( x, &async, succeed ) == S_OK );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, FALSE ) == E_PENDING );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, FALSE ) == S_OK && !routines );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, COMPLETION, 0 ) && routines == 1 );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, TRUE ) == S_OK );
    /* such a call has no result to read */
    CHECK( x->vtbl->XAsyncGetResultSize( x, &async, &size ) == S_OK && !size );
    CHECK( x->vtbl->XAsyncGetResult( x, &async, NULL, 1, &byte, NULL ) == NO_RESULT );

    /* a failure is the call's status, and its routine runs all the same */
    memset( &async, 0, sizeof(async) );
    async.queue = queue;
    async.callback = routine;
    CHECK( x->vtbl->XAsyncRun( x, &async, fail ) == S_OK );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) && x->vtbl->XTaskQueueDispatch( x, queue, COMPLETION, 0 ) );
    CHECK( routines == 2 && x->vtbl->XAsyncGetStatus( x, &async, TRUE ) == E_ACCESSDENIED );
    CHECK( x->vtbl->XAsyncGetResult( x, &async, NULL, 1, &byte, &size ) == E_ACCESSDENIED && !size );

    /* a block without a queue runs on the process's, and one without a routine is waited for */
    memset( &async, 0, sizeof(async) );
    CHECK( x->vtbl->XAsyncRun( x, &async, succeed ) == S_OK );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, TRUE ) == S_OK );

    /* a call that was never begun */
    memset( &async, 0, sizeof(async) );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, FALSE ) == E_INVALIDARG );
    x->vtbl->XTaskQueueCloseHandle( x, queue );
}

/* A provider whose result is sixteen bytes, and which counts what it is asked. */
struct provided
{
    LONG begun, worked, read, cancelled, cleaned;
    HRESULT begin;
    BOOL complete_on_cancel;
};

static const char identity[] = "test";

static HRESULT CALLBACK provider( XAsyncOp op, const XAsyncProviderData *data )
{
    struct provided *provided = data->context;

    switch (op)
    {
        case OP_BEGIN:
            InterlockedIncrement( &provided->begun );
            if (FAILED(provided->begin)) return provided->begin;
            return x->vtbl->XAsyncSchedule( x, data->async, 0 );
        case OP_DO_WORK:
            InterlockedIncrement( &provided->worked );
            x->vtbl->XAsyncComplete( x, data->async, S_OK, 16 );
            /* only the first completion counts */
            x->vtbl->XAsyncComplete( x, data->async, E_FAIL, 0 );
            break;
        case OP_GET_RESULT:
            InterlockedIncrement( &provided->read );
            memcpy( data->buffer, "0123456789abcdef", 16 );
            break;
        case OP_CANCEL:
            InterlockedIncrement( &provided->cancelled );
            if (provided->complete_on_cancel) x->vtbl->XAsyncComplete( x, data->async, E_ABORT, 0 );
            break;
        case OP_CLEANUP:
            InterlockedIncrement( &provided->cleaned );
            break;
    }
    return S_OK;
}

static void test_async_provider(void)
{
    struct provided provided = { 0 };
    XTaskQueueHandle queue = NULL;
    XAsyncBlock async = { 0 };
    char buffer[32] = { 0 };
    SIZE_T size = 0;

    CHECK( x->vtbl->XTaskQueueCreate( x, MANUAL, MANUAL, &queue ) == S_OK );

    /* a result is read once, into a buffer that holds it, by who began the call */
    async.queue = queue;
    CHECK( x->vtbl->XAsyncBegin( x, &async, &provided, identity, "test", provider ) == S_OK );
    CHECK( provided.begun == 1 && !provided.worked );
    CHECK( x->vtbl->XAsyncGetResult( x, &async, identity, sizeof(buffer), buffer, &size ) == E_PENDING );
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) && provided.worked == 1 );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, TRUE ) == S_OK && !provided.cleaned );
    CHECK( x->vtbl->XAsyncGetResultSize( x, &async, &size ) == S_OK && size == 16 );
    CHECK( x->vtbl->XAsyncGetResult( x, &async, identity, 8, buffer, &size ) == RESULT_TOO_LARGE );
    CHECK( x->vtbl->XAsyncGetResult( x, &async, "other", sizeof(buffer), buffer, &size ) == E_INVALIDARG );
    CHECK( !provided.read && !provided.cleaned );
    CHECK( x->vtbl->XAsyncGetResult( x, &async, identity, sizeof(buffer), buffer, &size ) == S_OK );
    CHECK( size == 16 && !memcmp( buffer, "0123456789abcdef", 16 ) && provided.read == 1 && provided.cleaned == 1 );
    CHECK( x->vtbl->XAsyncGetResult( x, &async, identity, sizeof(buffer), buffer, NULL ) == NO_RESULT );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, FALSE ) == S_OK && provided.cleaned == 1 );

    /* a provider that cannot begin fails the call, which still starts */
    memset( &provided, 0, sizeof(provided) );
    memset( &async, 0, sizeof(async) );
    provided.begin = E_OUTOFMEMORY;
    async.queue = queue;
    CHECK( x->vtbl->XAsyncBegin( x, &async, &provided, identity, "test", provider ) == S_OK );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, TRUE ) == E_OUTOFMEMORY && provided.cleaned == 1 && !provided.worked );

    /* a cancellation is the provider's to honour */
    memset( &provided, 0, sizeof(provided) );
    memset( &async, 0, sizeof(async) );
    provided.complete_on_cancel = TRUE;
    async.queue = queue;
    CHECK( x->vtbl->XAsyncBegin( x, &async, &provided, identity, "test", provider ) == S_OK );
    x->vtbl->XAsyncCancel( x, &async );
    CHECK( provided.cancelled == 1 && x->vtbl->XAsyncGetStatus( x, &async, FALSE ) == E_ABORT && provided.cleaned == 1 );
    /* its work was scheduled before, and has nothing left to do: the provider cleaned up */
    CHECK( x->vtbl->XTaskQueueDispatch( x, queue, WORK, 0 ) && !provided.worked );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, TRUE ) == E_ABORT && provided.cleaned == 1 );

    /* work that its queue cancels ends the call */
    memset( &provided, 0, sizeof(provided) );
    memset( &async, 0, sizeof(async) );
    async.queue = queue;
    CHECK( x->vtbl->XAsyncBegin( x, &async, &provided, identity, "test", provider ) == S_OK );
    CHECK( x->vtbl->XTaskQueueTerminate( x, queue, TRUE, NULL, NULL ) == S_OK );
    CHECK( x->vtbl->XAsyncGetStatus( x, &async, TRUE ) == E_ABORT && !provided.worked && provided.cleaned == 1 );
    x->vtbl->XTaskQueueCloseHandle( x, queue );
}

static HANDLE freed;

static void CALLBACK free_block( XAsyncBlock *async )
{
    char buffer[16];

    /* as titles do: read the result, then free the block from its routine */
    CHECK( x->vtbl->XAsyncGetResult( x, async, identity, sizeof(buffer), buffer, NULL ) == S_OK );
    memset( async, 0xcc, sizeof(*async) );
    HeapFree( GetProcessHeap(), 0, async );
    SetEvent( freed );
}

static void test_async_block_lifetime(void)
{
    struct provided provided = { 0 };
    XTaskQueueHandle queue = NULL;
    XAsyncBlock *async;

    freed = CreateEventW( NULL, TRUE, FALSE, NULL );
    CHECK( x->vtbl->XTaskQueueCreate( x, THREAD_POOL, THREAD_POOL, &queue ) == S_OK );
    for (int i = 0; i < 200; i++)
    {
        ResetEvent( freed );
        async = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*async) );
        async->queue = queue;
        async->callback = free_block;
        CHECK( x->vtbl->XAsyncBegin( x, async, &provided, identity, "test", provider ) == S_OK );
        CHECK( WaitForSingleObject( freed, 10000 ) == WAIT_OBJECT_0 );
    }
    /* the last cleanup may still be on its way from the pool */
    for (int i = 0; i < 100 && provided.cleaned != 200; i++) Sleep( 10 );
    CHECK( provided.begun == 200 && provided.worked == 200 && provided.read == 200 && provided.cleaned == 200 );
    x->vtbl->XTaskQueueCloseHandle( x, queue );
    CloseHandle( freed );
}

/* A title that is done with the runtime says so, as it exits or before it
 * starts the runtime again, and reports its own errors to it: the runtime
 * answers every call it exports, where a missing one would end the title. */
static void test_uninitialize( HMODULE runtime )
{
    HRESULT (WINAPI *query)( const GUID *, const GUID *, void ** ) = (void *)GetProcAddress( runtime, "QueryApiImpl" );
    void (WINAPI *uninitialize)(void) = (void *)GetProcAddress( runtime, "UninitializeApiImpl" );
    void (WINAPI *report)( HRESULT, const char * ) = (void *)GetProcAddress( runtime, "XErrorReport" );
    HRESULT (WINAPI *unload)(void) = (void *)GetProcAddress( runtime, "DllCanUnloadNow" );
    IXThreadingImpl *again = NULL;

    CHECK( uninitialize && report && unload );
    if (!uninitialize || !report || !unload) return;
    CHECK( unload() == S_FALSE );
    report( E_FAIL, "an error of the title's own" );
    uninitialize();
    uninitialize();
    CHECK( SUCCEEDED(query( &threading_id, &threading_id, (void **)&again )) && again == x );
}

int main(void)
{
    HRESULT (WINAPI *query)( const GUID *, const GUID *, void ** );
    HMODULE runtime;

    setvbuf( stdout, NULL, _IONBF, 0 );
    if (!(runtime = LoadLibraryA( "xgameruntime.dll" )) || !(query = (void *)GetProcAddress( runtime, "QueryApiImpl" )))
    {
        printf( "this Wine has no xgameruntime.dll (error %lu)\n", GetLastError() );
        return 2;
    }
    if (FAILED(query( &threading_id, &threading_id, (void **)&x )) || !x)
    {
        printf( "the runtime has no XThreading\n" );
        return 2;
    }

    test_manual_queue();
    test_monitors();
    test_pool_queues();
    test_termination();
    test_process_queue();
    test_async_run();
    test_async_provider();
    test_async_block_lifetime();
    test_uninitialize( runtime );

    if (failures) printf( "%ld checks failed\n", failures );
    else printf( "xgameruntime-threading: ok\n" );
    return failures != 0;
}
