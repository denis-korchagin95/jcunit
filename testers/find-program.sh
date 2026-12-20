#!/bin/sh
jcunit="$(pwd)/bin/jcunit"
dir=$(mktemp -d) || exit 1
trap 'rm -rf "${dir:?}"' EXIT
cd "$dir" || exit 1

print_result() {
    echo "$1: $("$jcunit" --no-cache --run-mode=detail --no-summary some.test | grep -E '^\+(local|from PATH)$|^The ' | sed 's/^+//')"
}

make_program() {
    printf '#!/bin/sh\necho "%s"\n' "$2" > "$1"
    chmod +x "$1"
}

printf '@test("Test")\n@whenRun("some-program")\n@expectOutput("stdout")\n@endtest\n' > some.test
mkdir bin empty
make_program bin/some-program "from PATH"
original_path=$PATH

PATH="$dir/no-such-directory::$dir/empty:$dir/bin:$original_path"
make_program some-program local
print_result "executable file"
chmod -x some-program
print_result "not executable file"
rm some-program
mkdir some-program
print_result "directory"
rmdir some-program
print_result "no file"
PATH="$original_path:$dir/bin"
print_result "last in PATH"
PATH="$original_path"
print_result "not in PATH"
jcunit_path=$jcunit
jcunit=run_without_path
run_without_path() { /usr/bin/env -u PATH "$jcunit_path" "$@"; }
print_result "no PATH"
