#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>

#include "headers/child-process.h"
#include "headers/errors.h"

#define PIPE_COUNT (3)

#define PIPE_STDIN  (0)
#define PIPE_STDOUT (1)
#define PIPE_STDERR (2)

#define PIPE_INPUT_FD   (0)
#define PIPE_OUTPUT_FD  (1)

#define DISCARD_BUFFER_SIZE (4096)

#define STOP_SIGNALS_COUNT (3)

static int pipes[PIPE_COUNT][2] = {0};
static const int stop_signals[STOP_SIGNALS_COUNT] = {SIGINT, SIGTERM, SIGHUP};
static volatile pid_t running_group = 0;

static bool write_input_chunk(int fd, struct process_input * input, unsigned int * written);
static bool read_output_chunk(int fd, struct process_output * output);
static bool exchange_data(
    struct process_input * stdin_input,
    struct process_output * stdout_output,
    struct process_output * stderr_output,
    const struct timespec * start,
    unsigned int timeout
);
static bool wait_for_exit(pid_t pid, int * status, const struct timespec * start, unsigned int timeout);
static int get_remaining_time(const struct timespec * start, unsigned int timeout);
static void stop_with_running_group(int signal_number);

int child_process_run(
    const char * path,
    char * argv[],
    unsigned int timeout,
    struct process_input * stdin_input,
    struct process_output * stdout_output,
    struct process_output * stderr_output,
    int * signal_number
) {
    pid_t pid;
    int status, exec_error;
    int exec_error_pipe[2];
    unsigned int i;
    bool is_in_time;
    struct timespec start;
    void (*sigpipe_handler)(int);
    void (*stop_handlers[STOP_SIGNALS_COUNT])(int);

    if (stdin_input != NULL) {
        if (pipe(pipes[PIPE_STDIN]) < 0) {
            jcunit_fatal_error("Cannot create stdin pipe: \"%s\"!", strerror(errno));
        }
    } else {
        /* otherwise the program would read the stdin of jcunit and could wait for the user */
        pipes[PIPE_STDIN][PIPE_INPUT_FD] = open("/dev/null", O_RDONLY);
        if (pipes[PIPE_STDIN][PIPE_INPUT_FD] < 0) {
            jcunit_fatal_error("Cannot open /dev/null: \"%s\"!", strerror(errno));
        }
    }
    if (pipe(pipes[PIPE_STDOUT]) < 0) {
        jcunit_fatal_error("Cannot create stdout pipe: \"%s\"!", strerror(errno));
    }
    if (pipe(pipes[PIPE_STDERR]) < 0) {
        jcunit_fatal_error("Cannot create stderr pipe: \"%s\"!", strerror(errno));
    }
    /* a successful execv closes this pipe, so the parent reads something from it only on an error */
    if (pipe(exec_error_pipe) < 0 || fcntl(exec_error_pipe[PIPE_OUTPUT_FD], F_SETFD, FD_CLOEXEC) < 0) {
        jcunit_fatal_error("Cannot create pipe for execv errors: \"%s\"!", strerror(errno));
    }

    /* the program may exit without reading its stdin */
    sigpipe_handler = signal(SIGPIPE, SIG_IGN);

    clock_gettime(CLOCK_MONOTONIC, &start);

    pid = fork();

    if(pid < 0) {
        jcunit_fatal_error("Cannot fork the child process: \"%s\"!", strerror(errno));
    }

    if (pid == 0) {
        signal(SIGPIPE, sigpipe_handler);
        if (timeout > 0) {
            setpgid(0, 0);
        }
        dup2(pipes[PIPE_STDIN][PIPE_INPUT_FD], STDIN_FILENO);
        close(pipes[PIPE_STDIN][PIPE_INPUT_FD]);
        if (stdin_input != NULL) {
            close(pipes[PIPE_STDIN][PIPE_OUTPUT_FD]);
        }
        dup2(pipes[PIPE_STDOUT][PIPE_OUTPUT_FD], STDOUT_FILENO);
        dup2(pipes[PIPE_STDERR][PIPE_OUTPUT_FD], STDERR_FILENO);

        close(pipes[PIPE_STDOUT][PIPE_OUTPUT_FD]);
        close(pipes[PIPE_STDOUT][PIPE_INPUT_FD]);
        close(pipes[PIPE_STDERR][PIPE_OUTPUT_FD]);
        close(pipes[PIPE_STDERR][PIPE_INPUT_FD]);

        close(exec_error_pipe[PIPE_INPUT_FD]);

        execv(path, argv);

        exec_error = errno;
        (void) !write(exec_error_pipe[PIPE_OUTPUT_FD], &exec_error, sizeof(exec_error));

        /* exit would print the buffered output of jcunit */
        _exit(127);
    }

    close(pipes[PIPE_STDIN][PIPE_INPUT_FD]);
    close(pipes[PIPE_STDOUT][PIPE_OUTPUT_FD]);
    close(pipes[PIPE_STDERR][PIPE_OUTPUT_FD]);
    close(exec_error_pipe[PIPE_OUTPUT_FD]);

    if (timeout > 0) {
        /* the own group allows to stop the program with all its children, but Ctrl+C doesn't reach this group */
        setpgid(pid, pid);
        running_group = pid;
        for (i = 0; i < STOP_SIGNALS_COUNT; ++i) {
            stop_handlers[i] = signal(stop_signals[i], stop_with_running_group);
            if (stop_handlers[i] == SIG_IGN) {
                signal(stop_signals[i], SIG_IGN);
            }
        }
    }

    /* use all pipes at once before waitpid to avoid deadlock */
    is_in_time = exchange_data(stdin_input, stdout_output, stderr_output, &start, timeout)
        && wait_for_exit(pid, &status, &start, timeout);

    if (!is_in_time) {
        kill(-pid, SIGKILL);
        waitpid(pid, &status, 0);
        stdout_output->error_code = ERROR_CODE_TIMEOUT;
    }

    if (timeout > 0) {
        for (i = 0; i < STOP_SIGNALS_COUNT; ++i) {
            signal(stop_signals[i], stop_handlers[i]);
        }
    }
    signal(SIGPIPE, sigpipe_handler);

    if (read(exec_error_pipe[PIPE_INPUT_FD], &exec_error, sizeof(exec_error)) == (ssize_t)sizeof(exec_error)) {
        stdout_output->error_code = ERROR_CODE_CANNOT_RUN;
        stdout_output->system_error = exec_error;
    }
    close(exec_error_pipe[PIPE_INPUT_FD]);

    *signal_number = WIFSIGNALED(status) ? WTERMSIG(status) : 0;

    return WIFEXITED(status) ? WEXITSTATUS(status) : 0;
}

bool wait_for_exit(pid_t pid, int * status, const struct timespec * start, unsigned int timeout)
{
    if (timeout == 0) {
        waitpid(pid, status, 0);
        return true;
    }
    while (waitpid(pid, status, WNOHANG) == 0) {
        if (get_remaining_time(start, timeout) == 0) {
            return false;
        }
        poll(NULL, 0, 1);
    }
    return true;
}

/* in milliseconds, -1 means no limit as in poll */
int get_remaining_time(const struct timespec * start, unsigned int timeout)
{
    struct timespec now;
    long elapsed;

    if (timeout == 0) {
        return -1;
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    elapsed = (long)(now.tv_sec - start->tv_sec) * 1000 + (now.tv_nsec - start->tv_nsec) / 1000000;
    return elapsed < (long)timeout * 1000 ? (int)((long)timeout * 1000 - elapsed) : 0;
}

void stop_with_running_group(int signal_number)
{
    kill(-running_group, SIGKILL);
    signal(signal_number, SIG_DFL);
    raise(signal_number);
}

bool write_input_chunk(int fd, struct process_input * input, unsigned int * written)
{
    ssize_t nbytes = write(fd, input->data + *written, input->len - *written);

    if (nbytes < 0) {
        return errno == EINTR || errno == EAGAIN;
    }
    *written += (unsigned int)nbytes;
    return *written < input->len;
}

bool read_output_chunk(int fd, struct process_output * output)
{
    static char discard_buffer[DISCARD_BUFFER_SIZE];
    bool is_full = output->len >= output->size;
    ssize_t nbytes = is_full
        ? read(fd, discard_buffer, DISCARD_BUFFER_SIZE)
        : read(fd, output->buffer + output->len, output->size - output->len);

    if (nbytes < 0) {
        if (errno == EINTR) {
            return true;
        }
        output->error_code = ERROR_CODE_READ_CHILD_DATA;
        output->len = 0;
        return false;
    }
    if (nbytes == 0) {
        return false;
    }
    if (!is_full) {
        output->len += (unsigned int)nbytes;
        if (output->len >= output->size) {
            output->error_code = ERROR_CODE_OUTPUT_TOO_LONG;
        }
    }
    return true;
}

bool exchange_data(
    struct process_input * stdin_input,
    struct process_output * stdout_output,
    struct process_output * stderr_output,
    const struct timespec * start,
    unsigned int timeout
) {
    struct pollfd fds[PIPE_COUNT];
    unsigned int i, written = 0;

    fds[PIPE_STDIN].fd = -1;
    fds[PIPE_STDIN].events = POLLOUT;
    if (stdin_input != NULL) {
        int stdin_fd = pipes[PIPE_STDIN][PIPE_OUTPUT_FD];
        if (stdin_input->data != NULL && stdin_input->len > 0) {
            if (fcntl(stdin_fd, F_SETFL, O_NONBLOCK) < 0) {
                jcunit_fatal_error("Cannot set up the stdin pipe: \"%s\"!", strerror(errno));
            }
            fds[PIPE_STDIN].fd = stdin_fd;
        } else {
            close(stdin_fd);
        }
    }

    fds[PIPE_STDOUT].fd = pipes[PIPE_STDOUT][PIPE_INPUT_FD];
    fds[PIPE_STDOUT].events = POLLIN;

    fds[PIPE_STDERR].fd = pipes[PIPE_STDERR][PIPE_INPUT_FD];
    fds[PIPE_STDERR].events = POLLIN;

    while (fds[PIPE_STDIN].fd >= 0 || fds[PIPE_STDOUT].fd >= 0 || fds[PIPE_STDERR].fd >= 0) {
        int remaining_time = get_remaining_time(start, timeout);
        if (remaining_time == 0) {
            for (i = 0; i < PIPE_COUNT; ++i) {
                if (fds[i].fd >= 0) {
                    close(fds[i].fd);
                }
            }
            return false;
        }
        if (poll(fds, PIPE_COUNT, remaining_time) < 0) {
            if (errno == EINTR) {
                continue;
            }
            jcunit_fatal_error("Cannot exchange data with the child process: \"%s\"!", strerror(errno));
        }
        for (i = 0; i < PIPE_COUNT; ++i) {
            bool can_continue = false;
            if (fds[i].fd < 0 || fds[i].revents == 0) {
                continue;
            }
            switch (i) {
                case PIPE_STDIN:
                    can_continue = write_input_chunk(fds[i].fd, stdin_input, &written);
                    break;
                case PIPE_STDOUT:
                    /* too long stdout is always an error, so it's closed to stop an endless program */
                    can_continue = read_output_chunk(fds[i].fd, stdout_output)
                        && stdout_output->error_code != ERROR_CODE_OUTPUT_TOO_LONG;
                    break;
                case PIPE_STDERR:
                    /* too long stderr is read to the end, because the program may be correct */
                    can_continue = read_output_chunk(fds[i].fd, stderr_output);
                    break;
            }
            if (!can_continue) {
                close(fds[i].fd);
                fds[i].fd = -1;
            }
        }
    }
    return true;
}
