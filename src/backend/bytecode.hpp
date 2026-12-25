// Kuro bytecode (format version 5): a typed, stack-based instruction set.
//
// Every instruction has up to three 32-bit operands. Locals live in per-frame slots; the
// operand stack holds temporaries. Mutation of nested storage (a.b[i].c = v, xs.push(1))
// goes through "place paths" so the VM can perform copy-on-write along the path.
#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace kuro::bc {

constexpr std::uint32_t kVersion = 5;    // v5: bitwise opcodes; v4: functions list their `var` parameter slots
constexpr std::uint32_t kMinVersion = 2; // v3 only added instructions

#define KURO_OPCODES(X)                                                        \
    X(Const, 1)        /* a=const index           push constant           */ \
    X(Null, 0)                                                                 \
    X(True, 0)                                                                 \
    X(False, 0)                                                                \
    X(Int, 1)          /* a=immediate              push small Int          */ \
    X(Load, 1)         /* a=slot                                           */ \
    X(Store, 1)        /* a=slot                   pop into slot           */ \
    X(Pop, 0)                                                                  \
    X(Dup, 0)                                                                  \
    X(AddI, 0) X(SubI, 0) X(MulI, 0) X(DivI, 0) X(ModI, 0) X(NegI, 0)          \
    X(AddF, 0) X(SubF, 0) X(MulF, 0) X(DivF, 0) X(ModF, 0) X(NegF, 0)          \
    X(Concat, 0)                                                               \
    X(Eq, 0) X(Ne, 0)                                                          \
    X(Lt, 0) X(Le, 0) X(Gt, 0) X(Ge, 0)   /* Int, Float or String operands */ \
    X(Not, 0)                                                                  \
    X(IsNull, 0)                                                               \
    X(Jump, 1)         /* a=target                                         */ \
    X(JumpIfFalse, 1)  /* pop; jump if false                               */ \
    X(JumpIfTrue, 1)                                                           \
    X(JumpIfFalseOrPop, 1) /* if top is false jump (keep) else pop         */ \
    X(JumpIfTrueOrPop, 1)                                                      \
    X(JumpIfNotNullOrPop, 1) /* if top is not null jump (keep) else pop    */ \
    X(Call, 2)         /* a=function b=argc                                */ \
    X(CallValue, 1)    /* a=argc; callee below the arguments               */ \
    X(CallBuiltin, 2)  /* a=builtin b=argc                                 */ \
    X(Return, 0)                                                               \
    X(MakeArray, 1)    /* a=count                                          */ \
    X(MakeMap, 1)      /* a=pair count (key, value, key, value, ...)       */ \
    X(MakeStruct, 2)   /* a=type b=field count (declaration order)         */ \
    X(MakeEnum, 3)     /* a=type b=variant c=payload count                 */ \
    X(MakeClosure, 2)  /* a=function b=capture count                       */ \
    X(GetField, 1)     /* a=field index                                    */ \
    X(Index, 0)        /* array element (checked) or map lookup (optional) */ \
    X(EnumTag, 0)                                                              \
    X(EnumField, 1)    /* a=payload index                                  */ \
    X(Len, 0)                                                                  \
    X(ToStr, 0)                                                                \
    X(ConcatN, 1)      /* a=count; concatenates strings                    */ \
    X(PlaceGet, 1)     /* a=path                                           */ \
    X(PlaceSet, 1)     /* a=path; pop value and store                     */ \
    X(PlaceTake, 1)    /* a=path; move the value out (leaves null)         */ \
    X(PlaceBuiltin, 3) /* a=path b=builtin c=argc; mutating builtin method */ \
    X(MatchFail, 0)                                                            \
    X(IncLocal, 2)     /* a=slot b=immediate: slot += b (checked Int)      */ \
    X(LoadField, 2)    /* a=slot b=field: push slots[a].fields[b]          */ \
    X(LtLocals, 2)     /* a=slot b=slot: push slots[a] < slots[b] (Int)    */ \
    X(EqI, 0)          /* typed Int comparisons (operands known Int)       */ \
    X(NeI, 0)                                                                  \
    X(LtI, 0)                                                                  \
    X(LeI, 0)                                                                  \
    X(GtI, 0)                                                                  \
    X(GeI, 0)                                                                  \
    X(IndexLocal, 1)   /* a=slot: push slots[a][pop] without copying slots[a] */ \
    X(BitAnd, 0) X(BitOr, 0) X(BitXor, 0) X(BitNot, 0)                          \
    X(Shl, 0) X(Shr, 0) /* Int; the amount must be in 0..63                 */

enum class Op : std::uint8_t {
#define KURO_ENUM(name, n) name,
    KURO_OPCODES(KURO_ENUM)
#undef KURO_ENUM
    Count
};

const char* op_name(Op op);
int op_operand_count(Op op);

struct Instr {
    Op op = Op::Null;
    std::int32_t a = 0, b = 0, c = 0;
};

struct Constant {
    enum class Kind : std::uint8_t { Int, Float, String } kind = Kind::Int;
    std::int64_t i = 0;
    double f = 0;
    std::string s;
};

struct PathStep {
    bool dynamic = false; // true: index/key taken from slot `value`; false: struct field `value`
    std::int32_t value = 0;
};
struct Path {
    std::int32_t root = 0;
    std::vector<PathStep> steps;
};

struct Function {
    std::string name;
    std::int32_t arity = 0;
    std::int32_t num_locals = 0;
    bool self_mut = false;          // returns its final `self` (slot 0) after the result
    std::vector<std::int32_t> var_slots; // `var` parameters: returned (in order) after `self`
    std::int32_t file = 0;
    std::vector<std::int32_t> capture_slots; // closures: slots receiving captured values
    std::vector<Instr> code;
    std::vector<std::int32_t> lines;          // parallel to code
    std::int32_t max_stack = 0;     // computed by the verifier
};

struct TypeInfo {
    std::string name;
    bool is_enum = false;
    std::vector<std::string> fields;         // struct field names
    std::vector<std::string> variants;       // enum variant names
    std::vector<std::int32_t> payload_counts; // enum payload sizes
};

struct TestEntry { std::string name; std::int32_t function = 0; };

struct Module {
    std::vector<Constant> constants;
    std::vector<Function> functions;
    std::vector<Path> paths;
    std::vector<TypeInfo> types;
    std::vector<std::string> files;
    std::vector<TestEntry> tests;
    std::int32_t entry = 0;          // script entry function
};

// Limits enforced when loading untrusted bytecode.
constexpr std::size_t kMaxFunctions = 1u << 20;
constexpr std::size_t kMaxCode = 1u << 26;
constexpr std::size_t kMaxString = 1u << 28;
constexpr std::int32_t kMaxLocals = 1 << 16;
constexpr std::int32_t kMaxStack = 1 << 16;

std::vector<std::uint8_t> serialize(const Module& m);
// Returns false and sets `error` on malformed input. Does not verify; call verify() next.
bool deserialize(const std::vector<std::uint8_t>& data, Module& m, std::string& error);
// Structural verification: operand ranges, jump targets, consistent stack heights,
// call arities. Fills Function::max_stack. Required before execution.
bool verify(Module& m, std::string& error);
void disassemble(const Module& m, std::ostream& out);

} // namespace kuro::bc
