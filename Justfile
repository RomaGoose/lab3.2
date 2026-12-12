set positional-arguments

[private]
default:
    @just --list

alias bd := build-debug
alias br := build-release
alias rd := run-debug
alias rr := run-release
alias td := test-debug
alias tr := test-release
alias clang := compile-commands

compile-commands:
    cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
    @if [ ! -e compile_commands.json ] && [ ! -L compile_commands.json ]; then ln -s build/debug/compile_commands.json compile_commands.json; fi

build-debug: compile-commands
    cmake --build build/debug

build-release:
    cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
    cmake --build build/release

run-debug: build-debug
    ./build/debug/vfs_lab

run-release: build-release
    ./build/release/vfs_lab

test-debug: build-debug
    ctest --test-dir build/debug --output-on-failure

test-release: build-release
    ctest --test-dir build/release --output-on-failure

bench *args: build-release
    @bash benchmarks/run.sh "$@"
