/* Events created and closed on new threads, as a game that creates an event per job does. With ntsync, ntdll creates
 * plain events in batches whose replies it reads after sending them all, and closes them without waiting for the
 * replies (dlls/ntdll/unix/sync.c, the event pool). It first checks that pooled events and their closes behave as
 * Windows' do. With PIPE_BUDGET=1, run.sh runs it under pipe-budget, with every pipe of the Mac held to 512 bytes: a
 * thread that leaves more replies unread than that is ended by wineserver ("reply write: Resource temporarily
 * unavailable") with the lock of the fd cache held, and the other threads, this one too, then wait forever:
 * pipe-budget ends the test after its time limit. Without ntsync (the macOS engine) there is no pool and it checks the
 * events alone. */
#include <windows.h>
#include <stdio.h>

#define THREADS 16
#define EVENTS 64
#define ROUNDS 8

static LONG failures;

#define CHECK( condition ) \
    do { if (!(condition)) { InterlockedIncrement( &failures ); printf( "%s:%d: %s\n", __FILE__, __LINE__, #condition ); } } while (0)

static DWORD WINAPI create_and_close(void *arg)
{
    HANDLE events[EVENTS];
    int round, i;

    (void)arg;
    for (round = 0; round < ROUNDS; round++)
    {
        for (i = 0; i < EVENTS; i++) CHECK((events[i] = CreateEventW(NULL, i & 1, FALSE, NULL)) != NULL);
        for (i = 0; i < EVENTS; i++) CHECK(SetEvent(events[i]));
        for (i = 0; i < EVENTS; i++) CHECK(WaitForSingleObject(events[i], 0) == WAIT_OBJECT_0);
        for (i = 0; i < EVENTS; i++) CHECK(CloseHandle(events[i]));
    }
    return 0;
}

/* What the pool and the deferred closes must not change. */
static void check_pooled_events(void)
{
    HANDLE event, copy;

    /* A pooled event is created unsignaled, then set when asked to be. */
    event = CreateEventW(NULL, TRUE, TRUE, NULL);
    CHECK(WaitForSingleObject(event, 0) == WAIT_OBJECT_0);
    CHECK(CloseHandle(event));
    event = CreateEventW(NULL, FALSE, TRUE, NULL);
    CHECK(WaitForSingleObject(event, 0) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(event, 0) == WAIT_TIMEOUT);

    /* A closed event's handle is invalid at once, and closing it again fails. */
    CHECK(CloseHandle(event));
    CHECK(WaitForSingleObject(event, 0) == WAIT_FAILED && GetLastError() == ERROR_INVALID_HANDLE);
    CHECK(!CloseHandle(event) && GetLastError() == ERROR_INVALID_HANDLE);

    /* A handle protected from close stays open. */
    event = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(SetHandleInformation(event, HANDLE_FLAG_PROTECT_FROM_CLOSE, HANDLE_FLAG_PROTECT_FROM_CLOSE));
    CHECK(!CloseHandle(event));
    CHECK(SetEvent(event));
    CHECK(SetHandleInformation(event, HANDLE_FLAG_PROTECT_FROM_CLOSE, 0));
    CHECK(CloseHandle(event));

    /* A duplication that closes its source leaves the copy alone open. */
    event = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(), &copy, 0, FALSE,
                          DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE));
    CHECK(!CloseHandle(event) && GetLastError() == ERROR_INVALID_HANDLE);
    CHECK(SetEvent(copy));
    CHECK(CloseHandle(copy));
}

int main(void)
{
    HANDLE threads[THREADS];
    int i;

    /* A process creates events one at a time until it has created 64 plain ones. */
    for (i = 0; i < 200; i++) CloseHandle(CreateEventW(NULL, FALSE, FALSE, NULL));
    check_pooled_events();

    for (i = 0; i < THREADS; i++)
        if (!(threads[i] = CreateThread(NULL, 0, create_and_close, NULL, 0, NULL)))
        {
            printf("event-pool-replies: CreateThread failed: %lu\n", GetLastError());
            return 1;
        }
    if (WaitForMultipleObjects(THREADS, threads, TRUE, 60000) != WAIT_OBJECT_0)
    {
        printf("event-pool-replies: the threads did not end within 60 s\n");
        fflush(stdout);
        ExitProcess(1);
    }

    if (failures) printf("%ld checks failed\n", failures);
    else printf("event-pool-replies: ok\n");
    return failures != 0;
}
