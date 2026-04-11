/*
 * 02_zombie_demo.c - Demonstrate zombie processes and proper cleanup
 *
 * Part 1: Creates a zombie process by having the child exit while the
 *          parent sleeps without calling wait(). Uses `ps` to show the
 *          zombie in the process table.
 *
 * Part 2: Demonstrates proper cleanup with waitpid().
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

int main(void)
{
    printf("========================================\n");
    printf("  Part 1: Creating a zombie process\n");
    printf("========================================\n\n");

    pid_t pid1 = fork();
    if (pid1 < 0) {
        perror("fork");
        return 1;
    }

    if (pid1 == 0) {
        /* Child: exit immediately to become a zombie */
        printf("[Child PID %d] Exiting immediately...\n", getpid());
        exit(0);
    }

    /* Parent: sleep without calling wait(), creating a zombie */
    printf("[Parent PID %d] Child PID is %d\n", getpid(), pid1);
    printf("[Parent] Sleeping for 3 seconds without calling wait()...\n");
    printf("[Parent] The child should appear as a zombie (Z state).\n\n");
    sleep(1);  /* Give child time to exit */

    /* Show zombie process in ps output */
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "ps -o pid,ppid,state,comm -p %d 2>/dev/null || "
             "ps -o pid,ppid,stat,comm | grep -E 'PID|%d'",
             pid1, pid1);
    printf("[Parent] Running: %s\n", cmd);
    system(cmd);
    printf("\n");

    /* Now reap the zombie */
    printf("[Parent] Now calling waitpid() to reap the zombie...\n");
    int status;
    pid_t reaped = waitpid(pid1, &status, 0);
    if (reaped > 0) {
        printf("[Parent] Reaped zombie child PID %d", reaped);
        if (WIFEXITED(status)) {
            printf(", exit code=%d", WEXITSTATUS(status));
        }
        printf("\n\n");
    }

    /* Verify zombie is gone */
    printf("[Parent] After reaping, checking process table:\n");
    system(cmd);
    printf("(Child should no longer appear or be gone)\n\n");

    printf("========================================\n");
    printf("  Part 2: Proper cleanup with waitpid()\n");
    printf("========================================\n\n");

    /* Create multiple children and reap them properly */
    #define NUM_CHILDREN 5
    pid_t children[NUM_CHILDREN];

    for (int i = 0; i < NUM_CHILDREN; i++) {
        children[i] = fork();
        if (children[i] < 0) {
            perror("fork");
            return 1;
        }
        if (children[i] == 0) {
            /* Child: sleep briefly then exit with unique code */
            printf("[Child %d, PID %d] Running, will exit with code %d\n",
                   i, getpid(), i + 10);
            usleep((unsigned)(100000 * (i + 1)));  /* Stagger exits */
            exit(i + 10);
        }
    }

    printf("\n[Parent] Created %d children. Reaping with waitpid(WNOHANG) loop...\n\n",
           NUM_CHILDREN);

    /* Reap all children using non-blocking waitpid */
    int reaped_count = 0;
    while (reaped_count < NUM_CHILDREN) {
        pid_t w = waitpid(-1, &status, WNOHANG);
        if (w > 0) {
            reaped_count++;
            printf("[Parent] Reaped child PID %d", w);
            if (WIFEXITED(status)) {
                printf(", exit code=%d", WEXITSTATUS(status));
            } else if (WIFSIGNALED(status)) {
                printf(", killed by signal %d", WTERMSIG(status));
            }
            printf(" (%d/%d reaped)\n", reaped_count, NUM_CHILDREN);
        } else if (w == 0) {
            /* No child has exited yet, sleep briefly and retry */
            usleep(50000);
        } else {
            /* w < 0: error, likely no more children */
            perror("waitpid");
            break;
        }
    }

    printf("\n[Parent] All %d children reaped. No zombies!\n", reaped_count);

    /* Final check - no zombies should remain */
    printf("[Parent] Verifying no zombie children remain:\n");
    snprintf(cmd, sizeof(cmd),
             "ps --ppid %d -o pid,state,comm 2>/dev/null | grep -c Z || echo '0 zombies'",
             getpid());
    system(cmd);

    printf("\nDone.\n");
    return 0;
}
