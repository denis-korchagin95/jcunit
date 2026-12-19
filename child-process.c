#include <unistd.h>
#include <poll.h>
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

static bool read_output_chunk(int fd, struct process_output * output);
static void read_outputs(
    int stdout_fd,
    int stderr_fd,
    struct process_output * stdout_output,
    struct process_output * stderr_output
);

int child_process_run(
    const char * path,
    char * argv[],
    struct process_input * stdin_input,
    struct process_output * stdout_output,
    struct process_output * stderr_output
) {
    pid_t pid;
    int status;

    if (stdin_input != NULL) {
        if (pipe(pipes[PIPE_STDIN]) < 0) {
            jcunit_fatal_error("Cannot create stdin pipe: \"%s\"!", strerror(errno));
        }
    }
    if (pipe(pipes[PIPE_STDOUT]) < 0) {
        jcunit_fatal_error("Cannot create stdout pipe: \"%s\"!", strerror(errno));
    }
    if (pipe(pipes[PIPE_STDERR]) < 0) {
        jcunit_fatal_error("Cannot create stderr pipe: \"%s\"!", strerror(errno));
    }

    pid = fork();

    if(pid < 0) {
        jcunit_fatal_error("Cannot fork the child process: \"%s\"!", strerror(errno));
    }

    if (pid == 0) {
        if (stdin_input != NULL) {
            dup2(pipes[PIPE_STDIN][PIPE_INPUT_FD], STDIN_FILENO);
            close(pipes[PIPE_STDIN][PIPE_INPUT_FD]);
            close(pipes[PIPE_STDIN][PIPE_OUTPUT_FD]);
        }
        dup2(pipes[PIPE_STDOUT][PIPE_OUTPUT_FD], STDOUT_FILENO);
        dup2(pipes[PIPE_STDERR][PIPE_OUTPUT_FD], STDERR_FILENO);

        close(pipes[PIPE_STDOUT][PIPE_OUTPUT_FD]);
        close(pipes[PIPE_STDOUT][PIPE_INPUT_FD]);
        close(pipes[PIPE_STDERR][PIPE_OUTPUT_FD]);
        close(pipes[PIPE_STDERR][PIPE_INPUT_FD]);

        execv(path, argv);

        exit(127);
    }

    if (stdin_input != NULL) {
        close(pipes[PIPE_STDIN][PIPE_INPUT_FD]);
        if (stdin_input->data != NULL && stdin_input->len > 0) {
            ssize_t wr = write(pipes[PIPE_STDIN][PIPE_OUTPUT_FD], stdin_input->data, stdin_input->len);
            (void)wr;
        }
        close(pipes[PIPE_STDIN][PIPE_OUTPUT_FD]);
    }

    close(pipes[PIPE_STDOUT][PIPE_OUTPUT_FD]);
    close(pipes[PIPE_STDERR][PIPE_OUTPUT_FD]);

    /* read both pipes before waitpid to avoid deadlock */
    read_outputs(
        pipes[PIPE_STDOUT][PIPE_INPUT_FD],
        pipes[PIPE_STDERR][PIPE_INPUT_FD],
        stdout_output,
        stderr_output
    );

    waitpid(pid, &status, 0);

    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }

    return -1;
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

void read_outputs(
    int stdout_fd,
    int stderr_fd,
    struct process_output * stdout_output,
    struct process_output * stderr_output
) {
    struct pollfd fds[2];
    struct process_output * outputs[2];
    unsigned int i, opened = 2;

    fds[0].fd = stdout_fd;
    fds[0].events = POLLIN;
    outputs[0] = stdout_output;

    fds[1].fd = stderr_fd;
    fds[1].events = POLLIN;
    outputs[1] = stderr_output;

    while (opened > 0) {
        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR) {
                continue;
            }
            jcunit_fatal_error("Cannot wait for the output of the child process: \"%s\"!", strerror(errno));
        }
        for (i = 0; i < 2; ++i) {
            bool can_continue;
            if (fds[i].fd < 0 || fds[i].revents == 0) {
                continue;
            }
            can_continue = read_output_chunk(fds[i].fd, outputs[i]);
            /*
             * Too long stdout is always an error, so it's closed to stop an endless program.
             * Too long stderr is read to the end, because the program may be correct.
             */
            if (outputs[i] == stdout_output && stdout_output->error_code == ERROR_CODE_OUTPUT_TOO_LONG) {
                can_continue = false;
            }
            if (!can_continue) {
                close(fds[i].fd);
                fds[i].fd = -1;
                --opened;
            }
        }
    }
}
