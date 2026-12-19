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

#include "headers/child-process.h"
#include "headers/errors.h"

#define PIPE_COUNT (3)

#define PIPE_STDIN  (0)
#define PIPE_STDOUT (1)
#define PIPE_STDERR (2)

#define PIPE_INPUT_FD   (0)
#define PIPE_OUTPUT_FD  (1)

#define DISCARD_BUFFER_SIZE (4096)

static int pipes[PIPE_COUNT][2] = {0};

static bool write_input_chunk(int fd, struct process_input * input, unsigned int * written);
static bool read_output_chunk(int fd, struct process_output * output);
static void exchange_data(
    struct process_input * stdin_input,
    struct process_output * stdout_output,
    struct process_output * stderr_output
);

int child_process_run(
    const char * path,
    char * argv[],
    struct process_input * stdin_input,
    struct process_output * stdout_output,
    struct process_output * stderr_output,
    int * signal_number
) {
    pid_t pid;
    int status, exec_error;
    int exec_error_pipe[2];
    void (*sigpipe_handler)(int);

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

    pid = fork();

    if(pid < 0) {
        jcunit_fatal_error("Cannot fork the child process: \"%s\"!", strerror(errno));
    }

    if (pid == 0) {
        signal(SIGPIPE, sigpipe_handler);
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

    /* use all pipes at once before waitpid to avoid deadlock */
    exchange_data(stdin_input, stdout_output, stderr_output);

    signal(SIGPIPE, sigpipe_handler);

    waitpid(pid, &status, 0);

    if (read(exec_error_pipe[PIPE_INPUT_FD], &exec_error, sizeof(exec_error)) == (ssize_t)sizeof(exec_error)) {
        stdout_output->error_code = ERROR_CODE_CANNOT_RUN;
        stdout_output->system_error = exec_error;
    }
    close(exec_error_pipe[PIPE_INPUT_FD]);

    *signal_number = WIFSIGNALED(status) ? WTERMSIG(status) : 0;

    return WIFEXITED(status) ? WEXITSTATUS(status) : 0;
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

void exchange_data(
    struct process_input * stdin_input,
    struct process_output * stdout_output,
    struct process_output * stderr_output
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
        if (poll(fds, PIPE_COUNT, -1) < 0) {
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
}
