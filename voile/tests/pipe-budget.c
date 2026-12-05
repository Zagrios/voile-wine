/* The pipes of the Linux engine are macOS pipes: one holds 512 bytes until a write needs more, and cannot grow while
 * the pipes of the whole Mac use 16 MB. A Wine thread that leaves 16 replies unread in its reply pipe is then ended by
 * wineserver ("reply write: Resource temporarily unavailable"), and its process freezes behind the locks it held: the
 * error and the freeze of ELDEN RING NIGHTREIGN's online sessions (2026-12-05).
 *
 *   pipe-budget --replies N   checks that, once the budget is used up, a new pipe still takes N replies of 64 bytes
 *                             (union generic_reply) without a reader: N is MAX_UNREAD_REPLIES of
 *                             dlls/ntdll/unix/unix_private.h, the replies a Wine thread may leave unread.
 *   pipe-budget COMMAND...    runs COMMAND while the budget is used up, and exits with its status; after 300 s,
 *                             kills COMMAND's process group and exits with 124.
 *
 * The budget is used up only while this program runs, by at most 400 pipes of 64 KB: meanwhile no pipe of the Mac can
 * grow. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define REPLY_SIZE 64
#define MOST_PIPES 400
#define TIME_LIMIT 300

/* How many bytes a new pipe takes without a reader, in writes of 64 bytes, up to limit. */
static long takes(long limit)
{
    char reply[REPLY_SIZE] = {0};
    long n = 0;
    int p[2];

    if (pipe(p)) return -1;
    fcntl(p[1], F_SETFL, O_NONBLOCK);
    while (n < limit && write(p[1], reply, sizeof reply) == (ssize_t)sizeof reply) n += sizeof reply;
    close(p[0]);
    close(p[1]);
    return n;
}

/* Fills pipes of 64 KB until a new pipe stays at 512 bytes; they stay open, close-on-exec, until the program ends. */
static int use_up_budget(void)
{
    static char fill[65536];
    int pipes = 0;

    memset(fill, 'b', sizeof fill);
    while (takes(1024) > 512)
    {
        int p[2];

        if (pipes == MOST_PIPES || pipe(p)) return -1;
        fcntl(p[0], F_SETFD, FD_CLOEXEC);
        fcntl(p[1], F_SETFD, FD_CLOEXEC);
        fcntl(p[1], F_SETFL, O_NONBLOCK);
        while (write(p[1], fill, sizeof fill) > 0) {}
        pipes++;
    }
    return pipes;
}

int main(int argc, char **argv)
{
    int pipes, status;
    pid_t child;

    if (argc < 2)
    {
        fprintf(stderr, "usage: pipe-budget --replies N | pipe-budget COMMAND...\n");
        return 2;
    }
    if ((pipes = use_up_budget()) < 0)
    {
        fprintf(stderr, "pipe-budget: %d pipes of 64 KB did not use up the pipe budget\n", MOST_PIPES);
        return 1;
    }
    if (!strcmp(argv[1], "--replies"))
    {
        long replies = argc > 2 ? atol(argv[2]) : 0, taken = takes(65536) / REPLY_SIZE;

        if (replies <= 0) return 2;
        printf("pipe-budget: with the pipe budget used up, a pipe takes %ld replies; Wine leaves at most %ld unread\n",
               taken, replies);
        return taken >= replies ? 0 : 1;
    }
    fflush(stdout);
    if ((child = fork()) < 0) return 1;
    if (!child)
    {
        setpgid(0, 0);
        execvp(argv[1], argv + 1);
        fprintf(stderr, "pipe-budget: %s: %s\n", argv[1], strerror(errno));
        _exit(127);
    }
    setpgid(child, child);
    for (int waited = 0; !waitpid(child, &status, WNOHANG); waited++)
    {
        if (waited == TIME_LIMIT * 10)
        {
            fprintf(stderr, "pipe-budget: %s still ran after %d s\n", argv[1], TIME_LIMIT);
            kill(-child, SIGKILL);
            waitpid(child, &status, 0);
            return 124;
        }
        usleep(100000);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
