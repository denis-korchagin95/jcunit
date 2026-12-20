#ifndef JCUNIT_CHILD_PROCESS_H
#define JCUNIT_CHILD_PROCESS_H 1

#define ERROR_CODE_NONE             (0)
#define ERROR_CODE_FILE_NOT_FOUND   (1)
#define ERROR_CODE_NOT_EXECUTABLE   (2)
#define ERROR_CODE_READ_CHILD_DATA  (3)
#define ERROR_CODE_OUTPUT_TOO_LONG  (4)
#define ERROR_CODE_CANNOT_RUN       (5)
#define ERROR_CODE_TIMEOUT          (6)
#define ERROR_CODE_GIVEN_NOT_FOUND  (7)

struct process_input
{
    const char * data;
    unsigned int len;
};

struct process_output
{
    char * buffer;
    unsigned int size;
    unsigned int len;
    unsigned int error_code;
    int system_error;   /* it is set only with ERROR_CODE_CANNOT_RUN */
};

int child_process_run(
    const char * path,
    char * argv[],
    unsigned int timeout,
    struct process_input * stdin_input,
    struct process_output * stdout_output,
    struct process_output * stderr_output,
    int * signal_number
);

#endif /* JCUNIT_CHILD_PROCESS_H */
