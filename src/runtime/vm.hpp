// The KuroScript bytecode virtual machine.
#pragma once

#include "backend/bytecode.hpp"
#include "runtime/value.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace kuro::rt {

struct VMOptions {
    std::vector<std::string> args;         // values returned by args()
    std::size_t max_frames = 50000;        // recursion limit
    std::size_t max_locals = 1u << 20;     // total local slots across all frames
    std::size_t max_stack = 1u << 18;      // operand stack capacity
};

// Raised for every runtime failure; the VM prints it with a stack trace.
struct RuntimeError {
    std::string kind;    // "runtime error", "panic" or "assertion failed"
    std::string message;
};
struct ExitRequest { int code; };

class VM {
public:
    // The module must have passed bc::verify().
    VM(const bc::Module& module, VMOptions options = {});
    ~VM();
    VM(const VM&) = delete;
    VM& operator=(const VM&) = delete;

    // Runs the script entry. Prints runtime errors with a stack trace to stderr.
    // Returns the process exit code.
    int run_main();

    // Runs test `index`; returns true on success, otherwise fills `failure`.
    bool run_test(std::size_t index, std::string& failure);

    std::string to_string(const Value& v, bool nested = false) const;

private:
    struct Frame {
        const bc::Function* fn;
        std::size_t ip;
        Value* locals;
        Value* stack_base;
    };

    const bc::Module& M;
    VMOptions opt_;
    std::vector<Value> constants_;
    std::vector<std::vector<Value>> unit_enums_;
    std::vector<Frame> frames_;
    Value* locals_ = nullptr;
    Value* locals_end_ = nullptr;
    Value* stack_ = nullptr;
    Value* stack_end_ = nullptr;
    Value* sp_ = nullptr;
    std::chrono::steady_clock::time_point start_;

    void run_function(std::int32_t index);
    void execute(std::size_t stop);
    void push_frame(const bc::Function& fn, std::int32_t argc, const FnObj* closure);
    Value invoke(const Value& fn, const Value* args, std::int32_t argc);
    void reset();
    std::string stack_trace() const;
    void report(const RuntimeError& e);

    Value builtin(std::int32_t id, Value* args, std::int32_t argc);
    Value mutating_builtin(std::int32_t id, Value& target, Value* args, std::int32_t argc);
    Value* place(std::int32_t path_index, std::size_t steps);
    bool equal(const Value& a, const Value& b) const;
    void append_string(std::string& out, const Value& v, bool nested) const;
};

[[noreturn]] void fail(const std::string& message);
[[noreturn]] void bad_bytecode(const char* what);

} // namespace kuro::rt
