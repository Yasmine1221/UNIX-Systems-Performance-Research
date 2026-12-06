#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <errno.h>

#define MAXBUF 1024
#define MAXARG 128
#define MAXJOBS 64

#define EOL 1
#define ARG 2
#define AMPERSAND 3
#define SEMICOLON 4

#define FOREGROUND 0
#define BACKGROUND 1

typedef struct {
    int id;
    pid_t pid;
    int stopped;
    char command[MAXBUF];
} Job;

Job jobs[MAXJOBS];
int next_id = 1;
pid_t shell_pgid;
char input[MAXBUF];
char *ptr;
char tokenbuf[MAXBUF * 2];
char *tok;

void update_jobs(void)
{
    int status;

    for (int i = 0; i < MAXJOBS; i++) {
        if (jobs[i].pid == 0)
            continue;

        pid_t result = waitpid(jobs[i].pid, &status,
            WNOHANG | WUNTRACED | WCONTINUED);

        if (result > 0) {
            if (WIFEXITED(status) || WIFSIGNALED(status)) {
                printf("[%d] Done %s\n",
                    jobs[i].id, jobs[i].command);
                jobs[i].pid = 0;
            } else if (WIFSTOPPED(status)) {
                jobs[i].stopped = 1;
            } else if (WIFCONTINUED(status)) {
                jobs[i].stopped = 0;
            }
        }
    }
}

int add_job(pid_t pid, char **args)
{
    for (int i = 0; i < MAXJOBS; i++) {
        if (jobs[i].pid == 0) {
            jobs[i].id = next_id++;
            jobs[i].pid = pid;
            jobs[i].stopped = 0;
            jobs[i].command[0] = '\0';

            for (int j = 0; args[j]; j++) {
                size_t used = strlen(jobs[i].command);
                snprintf(jobs[i].command + used,
                    MAXBUF - used, "%s%s",
                    j ? " " : "", args[j]);
            }
            return i;
        }
    }
    return -1;
}

int find_job(char *arg)
{
    if (!arg)
        return -1;

    int number = atoi(arg[0] == '%' ? arg + 1 : arg);

    for (int i = 0; i < MAXJOBS; i++) {
        if (jobs[i].pid != 0 &&
            (jobs[i].id == number ||
             jobs[i].pid == number))
            return i;
    }
    return -1;
}

void list_jobs(void)
{
    update_jobs();

    for (int i = 0; i < MAXJOBS; i++) {
        if (jobs[i].pid != 0) {
            printf("[%d] PID=%d %s %s\n",
                jobs[i].id,
                jobs[i].pid,
                jobs[i].stopped ? "Stopped" : "Running",
                jobs[i].command);
        }
    }
}

void foreground_job(int i)
{
    int status;
    pid_t result;

    tcsetpgrp(STDIN_FILENO, jobs[i].pid);

    if (jobs[i].stopped) {
        jobs[i].stopped = 0;
        kill(-jobs[i].pid, SIGCONT);
    }

    do {
        result = waitpid(jobs[i].pid, &status, WUNTRACED);
    } while (result < 0 && errno == EINTR);

    tcsetpgrp(STDIN_FILENO, shell_pgid);

    if (result < 0) {
        perror("waitpid");
        jobs[i].pid = 0;
        return;
    }

    if (WIFSTOPPED(status)) {
        jobs[i].stopped = 1;
        printf("\n[%d] Stopped %s\n",
            jobs[i].id, jobs[i].command);
    } else {
        if (WIFSIGNALED(status))
            printf("\nProcess terminated by signal %d\n",
                WTERMSIG(status));

        jobs[i].pid = 0;
    }
}

void cleanup(void)
{
    for (int i = 0; i < MAXJOBS; i++) {
        if (jobs[i].pid != 0) {
            kill(-jobs[i].pid, SIGHUP);
            kill(-jobs[i].pid, SIGCONT);
        }
    }
}

int builtin(char **args)
{
    if (strcmp(args[0], "exit") == 0) {
        cleanup();
        exit(0);
    }

    if (strcmp(args[0], "jobs") == 0) {
        list_jobs();
        return 1;
    }

    if (strcmp(args[0], "bg") == 0 ||
        strcmp(args[0], "fg") == 0 ||
        strcmp(args[0], "kill") == 0) {

        update_jobs();
        int i = find_job(args[1]);

        if (i < 0) {
            printf("Job not found. Use jobs to list jobs.\n");
            return 1;
        }

        if (strcmp(args[0], "bg") == 0) {
            if (kill(-jobs[i].pid, SIGCONT) == 0) {
                jobs[i].stopped = 0;
                printf("[%d] Running %s\n",
                    jobs[i].id, jobs[i].command);
            } else {
                perror("bg");
            }
        } else if (strcmp(args[0], "fg") == 0) {
            foreground_job(i);
        } else {
            if (kill(-jobs[i].pid, SIGTERM) == 0) {
                kill(-jobs[i].pid, SIGCONT);
                printf("[%d] Termination requested\n",
                    jobs[i].id);
            } else {
                perror("kill");
            }
        }

        return 1;
    }

    return 0;
}

int runcommand(char **args, int where)
{
    if (builtin(args))
        return 0;

    int gate[2];

    if (pipe(gate) < 0) {
        perror("pipe");
        return -1;
    }

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        close(gate[0]);
        close(gate[1]);
        return -1;
    }

    if (pid == 0) {
        close(gate[1]);
        setpgid(0, 0);

        signal(SIGINT, SIG_DFL);
        signal(SIGTSTP, SIG_DFL);
        signal(SIGQUIT, SIG_DFL);
        signal(SIGTTIN, SIG_DFL);
        signal(SIGTTOU, SIG_DFL);

        char ready;
        while (read(gate[0], &ready, 1) < 0 &&
               errno == EINTR) {}

        close(gate[0]);

        execvp(args[0], args);
        perror(args[0]);
        _exit(127);
    }

    close(gate[0]);
    setpgid(pid, pid);

    int i = add_job(pid, args);

    if (i < 0) {
        printf("Job table is full.\n");
        kill(pid, SIGKILL);
        close(gate[1]);
        waitpid(pid, NULL, 0);
        return -1;
    }

    if (where == BACKGROUND) {
        close(gate[1]);
        printf("[%d] PID=%d\n", jobs[i].id, pid);
    } else {
        tcsetpgrp(STDIN_FILENO, pid);
        close(gate[1]);
        foreground_job(i);
    }

    return 0;
}

int userin(void)
{
    update_jobs();

    printf("smallsh> ");
    fflush(stdout);

    if (!fgets(input, sizeof(input), stdin))
        return EOF;

    ptr = input;
    tok = tokenbuf;

    return 0;
}

int gettok(char **outptr)
{
    while (*ptr == ' ' || *ptr == '\t')
        ptr++;

    *outptr = tok;

    if (*ptr == '\n' || *ptr == '\0')
        return EOL;

    if (*ptr == '&') {
        ptr++;
        return AMPERSAND;
    }

    if (*ptr == ';') {
        ptr++;
        return SEMICOLON;
    }

    while (*ptr && *ptr != ' ' &&
           *ptr != '\t' && *ptr != '\n' &&
           *ptr != '&' && *ptr != ';') {
        *tok++ = *ptr++;
    }

    *tok++ = '\0';
    return ARG;
}

void procline(void)
{
    char *args[MAXARG + 1];
    char *word;
    int narg = 0;

    while (1) {
        int type = gettok(&word);

        if (type == ARG) {
            if (narg < MAXARG)
                args[narg++] = word;
        } else {
            if (narg > 0) {
                args[narg] = NULL;

                runcommand(args,
                    type == AMPERSAND ?
                    BACKGROUND : FOREGROUND);

                narg = 0;
            }

            if (type == EOL)
                return;
        }
    }
}

int main(void)
{
    signal(SIGINT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);

    shell_pgid = getpid();
    setpgid(0, 0);

    if (tcsetpgrp(STDIN_FILENO, shell_pgid) < 0) {
        perror("Terminal control");
        return 1;
    }

    printf("Enhanced UNIX Shell\n");
    printf("Commands: jobs, bg, fg, kill, exit\n");

    while (userin() != EOF)
        procline();

    cleanup();
    return 0;
}
