#ifndef CODEX_OWNED_CHILD_H
#define CODEX_OWNED_CHILD_H

#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>

/* The direct owner is single-threaded, never attaches to another process,
 * and installs SIGCHLD=SIG_DFL without SA_NOCLDWAIT. WNOWAIT leaves even a
 * child that exits concurrently waitable, pinning its PID until our reap. */
static int owned_child_running(pid_t pid) {
    siginfo_t info = {0};
    int result;
    do {
        result = waitid(P_PID, (id_t)pid, &info, WEXITED | WNOHANG | WNOWAIT | __WALL);
    } while (result < 0 && errno == EINTR);
    return result < 0 ? -1 : info.si_pid == 0;
}

static int signal_owned_child(pid_t pid, int signum, int group) {
    int running = owned_child_running(pid);
    if (running < 0) return -1;
    if (!running) { errno = ESRCH; return -1; }
    /* setsid() establishes the PTY child's own process group. Its group ID
     * cannot identify an unrelated group while the child's PID stays pinned. */
    if (group && getpgid(pid) != pid) { errno = ESRCH; return -1; }
    return kill(group ? -pid : pid, signum);
}
#endif
