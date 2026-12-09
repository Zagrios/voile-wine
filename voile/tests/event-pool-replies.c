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

static DWORD WINAPI create_and_close(void *arg)
{
    HANDLE events[EVENTS];
    int round, i;

    (void)arg;
    for (round = 0; round < ROUNDS; round++)
    {
        for (i = 0; i < EVENTS; i++)
            if (!(events[i] = CreateEventW(NULL, i & 1, FALSE, NULL))) return 2;
        for (i = 0; i < EVENTS; i++)
            if (!SetEvent(events[i])) return 3;
        for (i = 0; i < EVENTS; i++)
            if (WaitForSingleObject(events[i], 0) != WAIT_OBJECT_0) return 4;
        for (i = 0; i < EVENTS; i++)
            if (!CloseHandle(events[i])) return 5;
    }
    return 0;
}

/* What the pool and the deferred closes must not change; returns the number of the first check that fails. */
static int check_pooled_events(void)
{
    HANDLE event, copy;

    /* A pooled event is created unsignaled, then set when asked to be. */
    if (!(event = CreateEventW(NULL, TRUE, TRUE, NULL))) return 1;
    if (WaitForSingleObject(event, 0) != WAIT_OBJECT_0) return 2;
    if (!CloseHandle(event)) return 3;
    if (!(event = CreateEventW(NULL, FALSE, TRUE, NULL))) return 4;
    if (WaitForSingleObject(event, 0) != WAIT_OBJECT_0) return 5;
    if (WaitForSingleObject(event, 0) != WAIT_TIMEOUT) return 6;

    /* A closed event's handle is invalid at once, and closing it again fails. */
    if (!CloseHandle(event)) return 7;
    if (WaitForSingleObject(event, 0) != WAIT_FAILED || GetLastError() != ERROR_INVALID_HANDLE) return 8;
    if (CloseHandle(event) || GetLastError() != ERROR_INVALID_HANDLE) return 9;

    /* A handle protected from close stays open. */
    if (!(event = CreateEventW(NULL, FALSE, FALSE, NULL))) return 10;
    if (!SetHandleInformation(event, HANDLE_FLAG_PROTECT_FROM_CLOSE, HANDLE_FLAG_PROTECT_FROM_CLOSE)) return 11;
    if (CloseHandle(event)) return 12;
    if (!SetEvent(event)) return 13;
    if (!SetHandleInformation(event, HANDLE_FLAG_PROTECT_FROM_CLOSE, 0)) return 14;
    if (!CloseHandle(event)) return 15;

    /* A duplication that closes its source leaves the copy alone open. */
    if (!(event = CreateEventW(NULL, FALSE, FALSE, NULL))) return 16;
    if (!DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(), &copy, 0, FALSE,
                         DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE)) return 17;
    if (CloseHandle(event) || GetLastError() != ERROR_INVALID_HANDLE) return 18;
    if (!SetEvent(copy)) return 19;
    if (!CloseHandle(copy)) return 20;
    return 0;
}

int main(void)
{
    HANDLE threads[THREADS];
    DWORD code;
    int i, failed = 0;

    /* A process creates events one at a time until it has created 64 plain ones. */
    for (i = 0; i < 200; i++) CloseHandle(CreateEventW(NULL, FALSE, FALSE, NULL));
    if ((code = check_pooled_events()))
    {
        printf("event-pool-replies: pooled event check %lu failed\n", code);
        return 1;
    }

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
    for (i = 0; i < THREADS; i++)
    {
        GetExitCodeThread(threads[i], &code);
        if (code)
        {
            printf("event-pool-replies: thread %d ended with %lu\n", i, code);
            failed = 1;
        }
    }
    if (!failed) printf("event-pool-replies: %d threads created and closed %d events each\n", THREADS, ROUNDS * EVENTS);
    return failed;
}
