#!/bin/sh
jcunit="$(pwd)/bin/jcunit"
dir=$(mktemp -d) || exit 1
trap 'rm -rf "${dir:?}"' EXIT
cd "$dir" || exit 1

print_test() {
    printf '@test("%s")\n@whenRun("/bin/echo")\n@expectOutput("stdout")\n\n\n@endtest\n' "$1"
}

mkdir -p tests/a-dir tests/b-dir shared/dir
for name in c 10 a 2 B b-dir/d a-dir/e; do
    print_test "$name" > "tests/$name.test"
done
print_test "linked file" > shared/file.txt
print_test "file in the linked directory" > shared/dir/inner.test
print_test "link without the extension" > shared/skipped.test

ln -s ../shared/file.txt tests/link.test
ln -s ../shared/skipped.test tests/link-without-extension
ln -s ../shared/dir tests/c-linked-dir
ln -s a.test tests/same-file.test
ln -s a-dir tests/same-dir
ln -s .. tests/a-dir/loop
ln -s missing tests/dangling.test

"$jcunit" --no-cache --run-mode=detail --no-summary tests
