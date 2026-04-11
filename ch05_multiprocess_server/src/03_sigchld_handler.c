/*
 * 03_sigchld_handler.c - Demonstrate SIGCHLD signal handling
 *
 * Shows:
 *   - Installing a SIGCHLD handler with sigaction (SA_RESTART | SA_NOCLDSTOP)
 *   - Forking multiple children that exit at different times
 *   - Handler calls waitpid() in a loop with WNOHANG to reap all children
 *   - Verification that no zombie processes remain
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>

static volatile sig_atomic_t children_reaped = 0;

/*
 * SIGCHLD handler: reap ALL exited children in a loop.
 * Multiple children may exit before the handler runs (signals don't queue),
 * so we must loop with WNOHANG until no more children are available.
 */
static void sigchld_handler(int sig)
{
    (void)sig;
    int saved_errno = errno;  /* Preserve errno across handler */

    pid_t pid;
    int status;
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        children_reaped++;
        /* Note: printf is not async-signal-safe, but we use it here
         * for demonstration purposes. In production code, use write(). */
        if (WIFEXITED(status)) {
            printf("  [Handler] Reaped child PID %d, exit code %d "
                   "(total reaped: %d)\n",
                   pid, WEXITSTATUS(status), children_reaped);
        } else if (WIFSIGNALED(status)) {
            printf("  [Handler] Reaped child PID %d, killed by signal %d "
                   "(total reaped: %d)\n",
                   pid, WTERMSIG(status), children_reaped);
        }
    }

    errno = saved_errno;  /* Restore errno */
}

static void install_sigchld_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);

    /*
     * SA_RESTART:   Automatically restart interrupted system calls (e.g. accept, read).
     * SA_NOCLDSTOP: Only deliver SIGCHLD when a child terminates, not when stopped.
     */
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;

    if (sigaction(SIGCHLD, &sa, NULL) < 0) {
        perror("sigaction");
        exit(1);
    }
}

#define NUM_CHILDREN 6

int main(void)
{
    printf("=== SIGCHLD Handler Demo ===\n");
    printf("Parent PID: %d\n\n", getpid());

    /* Install the SIGCHLD handler before forking */
    install_sigchld_handler();
    printf("[Parent] SIGCHLD handler installed (SA_RESTART | SA_NOCLDSTOP)\n\n");

    /* Fork multiple children with different lifetimes */
    pid_t children[NUM_CHILDREN];
    for (int i = 0; i < NUM_CHILDREN; i++) {
        children[i] = fork();
        if (children[i] < 0) {
            perror("fork");
            return 1;
        }
        if (children[i] == 0) {
            /* Child process */
            int sleep_time = (i % 3) + 1;  /* 1, 2, or 3 seconds */
            printf("[Child %d, PID %d] Will exit in %d second(s) with code %d\n",
                   i, getpid(), sleep_time, i + 10);
            sleep(sleep_time);
            exit(i + 10);
        }
    }

    printf("\n[Parent] Forked %d children. Waiting for all to be reaped by the handler...\n",
           NUM_CHILDREN);
    printf("[Parent] (The parent is NOT calling wait() directly — "
           "the SIGCHLD handler does all the reaping.)\n\n");

    /* Parent does other work (simulated by sleeping).
     * The SIGCHLD handler will asynchronously reap children. */
    int timeout = 10;  /* Maximum wait time in seconds */
    while (children_reaped < NUM_CHILDREN && timeout > 0) {
        sleep(1);
        timeout--;
        printf("[Parent] ... still running, children_reaped = %d / %d\n",
               children_reaped, NUM_CHILDREN);
    }

    printf("\n[Parent] All done. Total children reaped by handler: %d / %d\n\n",
           children_reaped, NUM_CHILDREN);

    /* Verify no zombies remain */
    printf("[Parent] Checking for zombie children:\n");
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "ps --ppid %d -o pid,state,comm 2>/dev/null | grep Z; "
             "test $? -ne 0 && echo '  No zombies found!'",
             getpid());
    system(cmd);

    if (children_reaped == NUM_CHILDREN) {
        printf("\n=== SUCCESS: All %d children reaped without zombies ===\n",
               NUM_CHILDREN);
    } else {
        printf("\n=== WARNING: Only %d of %d children were reaped ===\n",
               children_reaped, NUM_CHILDREN);
    }

    return 0;
}
