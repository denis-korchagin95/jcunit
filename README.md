JCUnit - a very simple unit testing framework for C
===

## Installation

Build and install to `/usr/local/bin`:

```sh
make install
```

To build without installing:

```sh
make
```

## Getting Started

Write a test file (e.g. `example.test`):

```text
@test("echo prints hello")
@given("none")
@whenRun("/bin/echo", args="hello")
@expectOutput("stdout")
hello

@endtest
```

Run it:

```sh
jcunit example.test
```

Output:

```text
.                                                  (100%)

Time: 00:00.001
OK!
Passed: 1, Skipped: 0, Errors: 0, Failed: 0, Incomplete: 0
```

You can also pass a directory to run all `.test` files in it:

```sh
jcunit ./tests
```

Files run in the order of their names (byte by byte, so `10.test` goes before `2.test`), files of nested directories run after the files of the directory itself. Symbolic links to files and directories are followed, a file reachable by several paths runs once, broken links are ignored.

## Usage

```
jcunit [options] path [paths...]
```

### Options

| Option | Description |
|---|---|
| `--run-mode=(detail\|passthrough)` | Output mode (default: `passthrough`) |
| `--timeout=SECONDS` | Time limit of each program (default: `60`, `0` means no limit) |
| `--colors` | Enable colored diff output |
| `--no-cache` | Disable cache for parsing and assembling phases |
| `--clear-cache` | Clear the cache file before running |
| `--no-summary` | Hide the time and the final status; in the `detail` mode, also the line with the counts |
| `--version` | Show version |
| `--help` | Show help message |

Caching can also be disabled by setting the environment variable `JCUNIT_NO_CACHE=1`.

## Test Language

A test file contains one or more tests. Each test has:

- `@test("name")` — test declaration
- `@test("name", timeout="5")` — test declaration with the time limit of its program in seconds; it overrides `--timeout`, `0` means no limit
- `@given("file")` — input file content (follows on next lines)
- `@given("none")` — no input file; the program is invoked without a file argument (the same as a test without `@given`)
- `@given("reference", path="path/to/file.txt")` — use an existing file or directory; the path is passed as-is as the first argument, and the test ends with an error if nothing exists there
- `@given("stdin")` — pipe content (follows on next lines) to the program's stdin; no file argument is passed
- `@whenRun("./program")` — program to execute (with the given file as first argument if `@given("file")` or `@given("reference")`)
- `@expectOutput("stdout")` or `@expectOutput("stderr")` — expected output (follows on next lines); without content, the output must be empty
- `@expectExitCode("2")` — expected exit code (from 0 to 255)
- `@endtest` — end of test

The last newline of any content is dropped. If the output ends with a newline, leave an empty line before the next directive.

Write `@` as `@@` in any content, because `@` followed by a letter starts a directive. In the quoted arguments write it as is:

```text
@test("echo prints an email")
@whenRun("/bin/echo", args="me@example.com")
@expectOutput("stdout")
me@@example.com

@endtest
```

Omit `@given` or use `@given("none")` for testing programs that don't need input files (e.g. `--help` output).
Use `@given("reference", path="...")` to test with an existing file without inlining its content.
A program without `/` in its name, e.g. `@whenRun("grep")`, is searched for in the current directory and then in `PATH`. All relative paths start from the directory where `jcunit` was run.
Use `@given("stdin")` for programs that read from standard input. Without it, the standard input is empty.

A test fails when its program:

- is terminated by a signal (e.g. `SIGSEGV`), no matter what the test expects;
- exits with a code other than the one given in `@expectExitCode`;
- exits with a non-zero code when the test has neither `@expectExitCode` nor a non-empty `@expectOutput("stderr")`.

A program that exceeds the time limit is stopped together with the processes it started, and the test ends with an error.

A file with a syntax error is skipped and counted in `Errors`, the tests of the other files still run. The exit code is 2 if there are any errors, failures or incomplete tests.

A test with neither `@expectOutput` nor `@expectExitCode` is **incomplete**: its program does not run.

A test with `@shouldBeSkipped` is **skipped**, even if it is incomplete. Skipped tests do not change the exit code.

### Arguments

`args` of `@whenRun` are separated by spaces and tabs. Put an argument in single quotes to keep spaces in it, `''` is an empty argument:

```text
@test("sh runs a command")
@whenRun("/bin/sh", args="-c 'echo \"$1\"' sh 'two  spaces'")
@expectOutput("stdout")
two  spaces

@endtest
```

Write `"` as `\"` in any quoted string, and `'` as `\'` outside single quotes. Any other backslash is kept as is, e.g. `args="a\nb"` passes `a\nb`.

### Placeholders

`{{any}}` in the content of `@expectOutput` matches any text, including an empty one and several lines. Use it for the parts of the output that change from run to run:

```text
@test("date prints the current year")
@whenRun("/bin/date", args="+year:%Y.")
@expectOutput("stdout")
year:{{any}}.

@endtest
```

`{{file}}` in `args` of `@whenRun` is replaced with the path of the given file. Use it when the file must not be the first argument:

```text
@test("head prints the first line")
@given("file")
first
second

@whenRun("/usr/bin/head", args="-n 1 {{file}}")
@expectOutput("stdout")
first

@endtest
```

It requires `@given("file")` or `@given("reference")`, can be a part of an argument (e.g. `--input={{file}}`) and can be used several times.

See the full grammar in [test-grammar](./test-grammar) and examples in the [examples/](./examples/) directory.

## About

JCUnit is an Open Source project covered by the [MIT License](./LICENSE).

The name "JCUnit" is just an abbreviation of "Just C Unit".
