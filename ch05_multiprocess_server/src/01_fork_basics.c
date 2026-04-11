/*
 * 01_fork_basics.c - Demonstrate fundamental fork() behavior
 *
 * Shows:
 *   - fork() return values (child gets 0, parent gets child PID)
 *   - Parent and child PIDs via getpid()/getppid()
 *   - Variables are COPIED: modifications in child do not affect parent
 *   - Proper child reaping with wait()
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

int global_var = 100;

int main(void)
{
    int local_var = 200;
    int *heap_var = malloc(sizeof(int));
    if (!heap_var) {
        perror("malloc");
        return 1;
    }
    *heap_var = 300;

    printf("=== Before fork() ===\n");
    printf("PID=%d, global_var=%d, local_var=%d, *heap_var=%d\n\n",
           getpid(), global_var, local_var, *heap_var);

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        free(heap_var);
        return 1;
    }

    if (pid == 0) {
        /* --- Child process --- */
        printf("=== Child Process ===\n");
        printf("  My PID      = %d\n", getpid());
        printf("  Parent PID  = %d\n", getppid());
        printf("  fork() returned: %d (0 means we are the child)\n\n", pid);

        /* Modify all variables in the child */
        global_var = 111;
        local_var  = 222;
        *heap_var  = 333;

        printf("  [Child] After modification:\n");
        printf("    global_var = %d\n", global_var);
        printf("    local_var  = %d\n", local_var);
        printf("    *heap_var  = %d\n\n", *heap_var);

        free(heap_var);
        exit(42);  /* Exit with code 42 so parent can inspect it */

    } else {
        /* --- Parent process --- */
        printf("=== Parent Process ===\n");
        printf("  My PID      = %d\n", getpid());
        printf("  Child PID   = %d\n", pid);
        printf("  fork() returned: %d (child's PID)\n\n", pid);

        /* Wait for the child to finish */
        int status;
        pid_t waited = waitpid(pid, &status, 0);
        if (waited < 0) {
            perror("waitpid");
            free(heap_var);
            return 1;
        }

        printf("  [Parent] Child (PID %d) terminated.\n", waited);

        if (WIFEXITED(status)) {
            printf("  [Parent] Child exit code: %d\n\n", WEXITSTATUS(status));
        } else if (WIFSIGNALED(status)) {
            printf("  [Parent] Child killed by signal: %d\n\n", WTERMSIG(status));
        }

        /* Verify that child's modifications did NOT affect parent */
        printf("  [Parent] Variables after child modified its copies:\n");
        printf("    global_var = %d (still 100? %s)\n",
               global_var, global_var == 100 ? "YES" : "NO");
        printf("    local_var  = %d (still 200? %s)\n",
               local_var, local_var == 200 ? "YES" : "NO");
        printf("    *heap_var  = %d (still 300? %s)\n\n",
               *heap_var, *heap_var == 300 ? "YES" : "NO");

        if (global_var == 100 && local_var == 200 && *heap_var == 300) {
            printf("=== CONFIRMED: Parent and child have independent memory spaces ===\n");
        } else {
            printf("=== ERROR: Memory was unexpectedly shared! ===\n");
        }

        free(heap_var);
    }

    return 0;
}
