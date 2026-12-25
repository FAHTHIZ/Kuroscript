#include "backend/bytecode.hpp"

#include "sema/builtins.hpp"

#include <cstring>
#include <ostream>
#include <vector>

namespace kuro::bc {

const char* op_name(Op op) {
    switch (op) {
#define KURO_NAME(name, n) case Op::name: return #name;
        KURO_OPCODES(KURO_NAME)
#undef KURO_NAME
        case Op::Count: break;
    }
    return "?";
}

int op_operand_count(Op op) {
    switch (op) {
#define KURO_COUNT(name, n) case Op::name: return n;
        KURO_OPCODES(KURO_COUNT)
#undef KURO_COUNT
        case Op::Count: break;
    }
    return 0;
}

// ---------------------------------------------------------------- serialization
namespace {

struct Writer {
    std::vector<std::uint8_t> out;
    void u8(std::uint8_t v) { out.push_back(v); }
    void u32(std::uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }
    void i32(std::int32_t v) { u32(static_cast<std::uint32_t>(v)); }
    void u64(std::uint64_t v) { for (int i = 0; i < 8; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }
    void str(const std::string& s) { u32(static_cast<std::uint32_t>(s.size())); out.insert(out.end(), s.begin(), s.end()); }
};

struct Reader {
    const std::vector<std::uint8_t>& in;
    std::size_t pos = 0;
    bool ok = true;
    std::string error;
    explicit Reader(const std::vector<std::uint8_t>& d) : in(d) {}
    bool need(std::size_t n) {
        if (!ok) return false;
        if (in.size() - pos < n) { ok = false; error = "unexpected end of file"; return false; }
        return true;
    }
    std::uint8_t u8() { if (!need(1)) return 0; return in[pos++]; }
    std::uint32_t u32() {
        if (!need(4)) return 0;
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(in[pos++]) << (8 * i);
        return v;
    }
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    std::uint64_t u64() {
        if (!need(8)) return 0;
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(in[pos++]) << (8 * i);
        return v;
    }
    std::string str() {
        const std::uint32_t n = u32();
        if (n > kMaxString) { fail("string too large"); return {}; }
        if (!need(n)) return {};
        std::string s(reinterpret_cast<const char*>(in.data() + pos), n);
        pos += n;
        return s;
    }
    // Reads a count and checks it against both a hard limit and the remaining input
    // (each element needs at least `min_bytes`), so hostile counts cannot force huge allocations.
    std::size_t count(std::size_t limit, std::size_t min_bytes, const char* what) {
        const std::uint32_t n = u32();
        if (!ok) return 0;
        if (n > limit || (min_bytes && n > (in.size() - pos) / min_bytes)) { fail(std::string("invalid ") + what + " count"); return 0; }
        return n;
    }
    void fail(const std::string& m) { if (ok) { ok = false; error = m; } }
};

} // namespace

std::vector<std::uint8_t> serialize(const Module& m) {
    Writer w;
    w.u8('K'); w.u8('U'); w.u8('R'); w.u8('O');
    w.u32(kVersion);
    w.u32(static_cast<std::uint32_t>(m.files.size()));
    for (auto& f : m.files) w.str(f);
    w.u32(static_cast<std::uint32_t>(m.constants.size()));
    for (auto& c : m.constants) {
        w.u8(static_cast<std::uint8_t>(c.kind));
        switch (c.kind) {
            case Constant::Kind::Int: w.u64(static_cast<std::uint64_t>(c.i)); break;
            case Constant::Kind::Float: { std::uint64_t bits; std::memcpy(&bits, &c.f, 8); w.u64(bits); break; }
            case Constant::Kind::String: w.str(c.s); break;
        }
    }
    w.u32(static_cast<std::uint32_t>(m.types.size()));
    for (auto& t : m.types) {
        w.str(t.name);
        w.u8(t.is_enum ? 1 : 0);
        w.u32(static_cast<std::uint32_t>(t.fields.size()));
        for (auto& f : t.fields) w.str(f);
        w.u32(static_cast<std::uint32_t>(t.variants.size()));
        for (std::size_t i = 0; i < t.variants.size(); ++i) { w.str(t.variants[i]); w.i32(t.payload_counts[i]); }
    }
    w.u32(static_cast<std::uint32_t>(m.paths.size()));
    for (auto& p : m.paths) {
        w.i32(p.root);
        w.u32(static_cast<std::uint32_t>(p.steps.size()));
        for (auto& s : p.steps) { w.u8(s.dynamic ? 1 : 0); w.i32(s.value); }
    }
    w.u32(static_cast<std::uint32_t>(m.functions.size()));
    for (auto& f : m.functions) {
        w.str(f.name);
        w.i32(f.arity);
        w.i32(f.num_locals);
        w.u8(f.self_mut ? 1 : 0);
        w.i32(f.file);
        w.u32(static_cast<std::uint32_t>(f.capture_slots.size()));
        for (auto s : f.capture_slots) w.i32(s);
        w.u32(static_cast<std::uint32_t>(f.var_slots.size()));
        for (auto s : f.var_slots) w.i32(s);
        w.u32(static_cast<std::uint32_t>(f.code.size()));
        for (std::size_t i = 0; i < f.code.size(); ++i) {
            const Instr& in = f.code[i];
            w.u8(static_cast<std::uint8_t>(in.op));
            const int n = op_operand_count(in.op);
            if (n > 0) w.i32(in.a);
            if (n > 1) w.i32(in.b);
            if (n > 2) w.i32(in.c);
            w.i32(f.lines[i]);
        }
    }
    w.u32(static_cast<std::uint32_t>(m.tests.size()));
    for (auto& t : m.tests) { w.str(t.name); w.i32(t.function); }
    w.i32(m.entry);
    return w.out;
}

bool deserialize(const std::vector<std::uint8_t>& data, Module& m, std::string& error) {
    m = Module{};
    Reader r(data);
    if (data.size() < 8 || std::memcmp(data.data(), "KURO", 4) != 0) { error = "not a Kuro bytecode file (bad magic)"; return false; }
    r.pos = 4;
    const std::uint32_t version = r.u32();
    if (version < kMinVersion || version > kVersion) {
        error = "unsupported bytecode version " + std::to_string(version) + " (this toolchain reads version " + std::to_string(kVersion) + ")";
        return false;
    }
    const std::size_t nfiles = r.count(1u << 16, 4, "file");
    for (std::size_t i = 0; i < nfiles && r.ok; ++i) m.files.push_back(r.str());
    const std::size_t nconst = r.count(1u << 24, 5, "constant");
    for (std::size_t i = 0; i < nconst && r.ok; ++i) {
        Constant c;
        const std::uint8_t k = r.u8();
        if (k > 2) { r.fail("invalid constant kind"); break; }
        c.kind = static_cast<Constant::Kind>(k);
        if (c.kind == Constant::Kind::Int) c.i = static_cast<std::int64_t>(r.u64());
        else if (c.kind == Constant::Kind::Float) { const std::uint64_t bits = r.u64(); std::memcpy(&c.f, &bits, 8); }
        else c.s = r.str();
        m.constants.push_back(std::move(c));
    }
    const std::size_t ntypes = r.count(1u << 20, 13, "type");
    for (std::size_t i = 0; i < ntypes && r.ok; ++i) {
        TypeInfo t;
        t.name = r.str();
        t.is_enum = r.u8() != 0;
        const std::size_t nf = r.count(1u << 16, 4, "field");
        for (std::size_t j = 0; j < nf && r.ok; ++j) t.fields.push_back(r.str());
        const std::size_t nv = r.count(1u << 16, 8, "variant");
        for (std::size_t j = 0; j < nv && r.ok; ++j) {
            t.variants.push_back(r.str());
            const std::int32_t pc = r.i32();
            if (pc < 0 || pc > 1 << 16) r.fail("invalid payload count");
            t.payload_counts.push_back(pc);
        }
        m.types.push_back(std::move(t));
    }
    const std::size_t npaths = r.count(1u << 24, 8, "path");
    for (std::size_t i = 0; i < npaths && r.ok; ++i) {
        Path p;
        p.root = r.i32();
        const std::size_t ns = r.count(1u << 12, 5, "path step");
        for (std::size_t j = 0; j < ns && r.ok; ++j) { PathStep s; s.dynamic = r.u8() != 0; s.value = r.i32(); p.steps.push_back(s); }
        m.paths.push_back(std::move(p));
    }
    const std::size_t nfn = r.count(kMaxFunctions, 25, "function");
    for (std::size_t i = 0; i < nfn && r.ok; ++i) {
        Function f;
        f.name = r.str();
        f.arity = r.i32();
        f.num_locals = r.i32();
        f.self_mut = r.u8() != 0;
        f.file = r.i32();
        const std::size_t nc = r.count(1u << 16, 4, "capture");
        for (std::size_t j = 0; j < nc && r.ok; ++j) f.capture_slots.push_back(r.i32());
        if (version >= 4) {
            const std::size_t nv = r.count(1u << 16, 4, "var parameter");
            for (std::size_t j = 0; j < nv && r.ok; ++j) f.var_slots.push_back(r.i32());
        }
        const std::size_t ncode = r.count(kMaxCode, 5, "instruction");
        f.code.reserve(ncode);
        f.lines.reserve(ncode);
        for (std::size_t j = 0; j < ncode && r.ok; ++j) {
            Instr in;
            const std::uint8_t op = r.u8();
            if (op >= static_cast<std::uint8_t>(Op::Count)) { r.fail("invalid opcode " + std::to_string(op)); break; }
            in.op = static_cast<Op>(op);
            const int n = op_operand_count(in.op);
            if (n > 0) in.a = r.i32();
            if (n > 1) in.b = r.i32();
            if (n > 2) in.c = r.i32();
            f.code.push_back(in);
            f.lines.push_back(r.i32());
        }
        m.functions.push_back(std::move(f));
    }
    const std::size_t ntests = r.count(1u << 20, 8, "test");
    for (std::size_t i = 0; i < ntests && r.ok; ++i) { TestEntry t; t.name = r.str(); t.function = r.i32(); m.tests.push_back(t); }
    m.entry = r.i32();
    if (r.ok && r.pos != data.size()) r.fail("trailing bytes after module");
    if (!r.ok) { error = "malformed bytecode: " + r.error; return false; }
    return true;
}

// ---------------------------------------------------------------- verification
namespace {

bool is_jump(Op op) {
    switch (op) {
        case Op::Jump: case Op::JumpIfFalse: case Op::JumpIfTrue: case Op::JumpIfFalseOrPop:
        case Op::JumpIfTrueOrPop: case Op::JumpIfNotNullOrPop: return true;
        default: return false;
    }
}

} // namespace

bool verify(Module& m, std::string& error) {
    auto fail = [&](const Function* f, std::size_t pc, const std::string& msg) {
        error = "bytecode verification failed";
        if (f) error += " in '" + f->name + "' at instruction " + std::to_string(pc);
        error += ": " + msg;
        return false;
    };
    const auto nfn = static_cast<std::int32_t>(m.functions.size());
    if (m.entry < 0 || m.entry >= nfn) return fail(nullptr, 0, "entry function out of range");
    if (m.functions[static_cast<std::size_t>(m.entry)].arity != 0) return fail(nullptr, 0, "entry function must take no arguments");
    for (auto& t : m.tests)
        if (t.function < 0 || t.function >= nfn || m.functions[static_cast<std::size_t>(t.function)].arity != 0)
            return fail(nullptr, 0, "invalid test entry");
    for (auto& t : m.types)
        if (t.variants.size() != t.payload_counts.size()) return fail(nullptr, 0, "corrupt type table");

    for (auto& f : m.functions) {
        if (f.num_locals < 0 || f.num_locals > kMaxLocals) return fail(&f, 0, "invalid local count");
        if (f.arity < 0 || f.arity > f.num_locals) return fail(&f, 0, "arity exceeds local count");
        if (f.self_mut && f.arity < 1) return fail(&f, 0, "mutating method without self");
        for (std::size_t j = 0; j < f.var_slots.size(); ++j) {
            const std::int32_t s = f.var_slots[j];
            if (s < (f.self_mut ? 1 : 0) || s >= f.arity || (j > 0 && s <= f.var_slots[j - 1]))
                return fail(&f, 0, "invalid var parameter slot");
        }
        if (!f.var_slots.empty() && !f.capture_slots.empty()) return fail(&f, 0, "closure with var parameters");
        if (f.file < 0 || f.file >= static_cast<std::int32_t>(m.files.size())) return fail(&f, 0, "invalid file index");
        for (auto s : f.capture_slots)
            if (s < 0 || s >= f.num_locals) return fail(&f, 0, "capture slot out of range");
        if (f.code.empty()) return fail(&f, 0, "empty function");
        if (f.lines.size() != f.code.size()) return fail(&f, 0, "line table size mismatch");

        const std::size_t n = f.code.size();
        std::vector<std::int32_t> height(n, -1);
        std::vector<std::size_t> work;
        std::int32_t max_h = 0;
        auto slot_ok = [&](std::int32_t s) { return s >= 0 && s < f.num_locals; };
        auto path_ok = [&](std::int32_t p) {
            if (p < 0 || p >= static_cast<std::int32_t>(m.paths.size())) return false;
            const Path& path = m.paths[static_cast<std::size_t>(p)];
            if (!slot_ok(path.root)) return false;
            for (auto& s : path.steps) {
                if (s.dynamic && !slot_ok(s.value)) return false;
                if (!s.dynamic && (s.value < 0 || s.value > 1 << 16)) return false;
            }
            return true;
        };
        // Visits `to` with stack height h; returns false on inconsistency.
        std::string flow_error;
        auto flow = [&](std::size_t to, std::int32_t h) {
            if (to >= n) { flow_error = "control flows past the end of the function"; return false; }
            if (height[to] == -1) { height[to] = h; work.push_back(to); return true; }
            if (height[to] != h) { flow_error = "inconsistent stack height at instruction " + std::to_string(to); return false; }
            return true;
        };
        height[0] = 0;
        work.push_back(0);
        while (!work.empty()) {
            const std::size_t pc = work.back();
            work.pop_back();
            const Instr& in = f.code[pc];
            const std::int32_t h = height[pc];
            std::int32_t pop = 0, push = 0;
            bool falls = true;
            switch (in.op) {
                case Op::Const:
                    if (in.a < 0 || in.a >= static_cast<std::int32_t>(m.constants.size())) return fail(&f, pc, "constant index out of range");
                    push = 1; break;
                case Op::Null: case Op::True: case Op::False: case Op::Int: push = 1; break;
                case Op::Load: if (!slot_ok(in.a)) return fail(&f, pc, "slot out of range");
                    push = 1; break;
                case Op::Store: if (!slot_ok(in.a)) return fail(&f, pc, "slot out of range");
                    pop = 1; break;
                case Op::Pop: pop = 1; break;
                case Op::Dup: pop = 1; push = 2; break;
                case Op::AddI: case Op::SubI: case Op::MulI: case Op::DivI: case Op::ModI:
                case Op::AddF: case Op::SubF: case Op::MulF: case Op::DivF: case Op::ModF:
                case Op::Concat: case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
                case Op::Index:
                case Op::EqI: case Op::NeI: case Op::LtI: case Op::LeI: case Op::GtI: case Op::GeI:
                case Op::BitAnd: case Op::BitOr: case Op::BitXor: case Op::Shl: case Op::Shr:
                    pop = 2; push = 1; break;
                case Op::IndexLocal: if (!slot_ok(in.a)) return fail(&f, pc, "slot out of range");
                    pop = 1; push = 1; break;
                case Op::NegI: case Op::NegF: case Op::BitNot: case Op::Not: case Op::IsNull: case Op::EnumTag: case Op::Len: case Op::ToStr:
                    pop = 1; push = 1; break;
                case Op::GetField: case Op::EnumField:
                    if (in.a < 0) return fail(&f, pc, "negative field index");
                    pop = 1; push = 1; break;
                case Op::Jump: falls = false; break;
                case Op::JumpIfFalse: case Op::JumpIfTrue: pop = 1; break;
                case Op::JumpIfFalseOrPop: case Op::JumpIfTrueOrPop: case Op::JumpIfNotNullOrPop:
                    if (h < 1) return fail(&f, pc, "stack underflow");
                    pop = 1; break; // branch keeps the value (handled below)
                case Op::Call: {
                    if (in.a < 0 || in.a >= nfn) return fail(&f, pc, "function index out of range");
                    const Function& callee = m.functions[static_cast<std::size_t>(in.a)];
                    if (in.b != callee.arity) return fail(&f, pc, "argument count does not match '" + callee.name + "'");
                    if (!callee.capture_slots.empty()) return fail(&f, pc, "direct call to a closure body");
                    pop = in.b; push = 1 + (callee.self_mut ? 1 : 0) + static_cast<std::int32_t>(callee.var_slots.size()); break;
                }
                case Op::CallValue:
                    if (in.a < 0 || in.a > 255) return fail(&f, pc, "invalid argument count");
                    pop = in.a + 1; push = 1; break;
                case Op::CallBuiltin:
                    if (in.a < 0 || in.a >= static_cast<std::int32_t>(Builtin::Count)) return fail(&f, pc, "unknown builtin");
                    if (in.b < 0 || in.b > 8) return fail(&f, pc, "invalid builtin argument count");
                    pop = in.b; push = 1; break;
                case Op::Return:
                    if (h < 1) return fail(&f, pc, "return with an empty stack");
                    falls = false; break;
                case Op::MatchFail: falls = false; break;
                case Op::MakeArray: case Op::ConcatN:
                    if (in.a < 0 || in.a > kMaxStack) return fail(&f, pc, "invalid element count");
                    pop = in.a; push = 1; break;
                case Op::MakeMap:
                    if (in.a < 0 || in.a > kMaxStack / 2) return fail(&f, pc, "invalid pair count");
                    pop = in.a * 2; push = 1; break;
                case Op::MakeStruct: {
                    if (in.a < 0 || in.a >= static_cast<std::int32_t>(m.types.size())) return fail(&f, pc, "type index out of range");
                    const TypeInfo& t = m.types[static_cast<std::size_t>(in.a)];
                    if (t.is_enum || in.b != static_cast<std::int32_t>(t.fields.size())) return fail(&f, pc, "struct field count mismatch");
                    pop = in.b; push = 1; break;
                }
                case Op::MakeEnum: {
                    if (in.a < 0 || in.a >= static_cast<std::int32_t>(m.types.size())) return fail(&f, pc, "type index out of range");
                    const TypeInfo& t = m.types[static_cast<std::size_t>(in.a)];
                    if (!t.is_enum || in.b < 0 || in.b >= static_cast<std::int32_t>(t.variants.size()) ||
                        in.c != t.payload_counts[static_cast<std::size_t>(in.b)])
                        return fail(&f, pc, "invalid enum construction");
                    pop = in.c; push = 1; break;
                }
                case Op::MakeClosure: {
                    if (in.a < 0 || in.a >= nfn) return fail(&f, pc, "function index out of range");
                    const Function& callee = m.functions[static_cast<std::size_t>(in.a)];
                    if (in.b != static_cast<std::int32_t>(callee.capture_slots.size())) return fail(&f, pc, "capture count mismatch");
                    if (callee.self_mut || !callee.var_slots.empty()) return fail(&f, pc, "mutating function used as a value");
                    pop = in.b; push = 1; break;
                }
                case Op::PlaceGet: case Op::PlaceTake:
                    if (!path_ok(in.a)) return fail(&f, pc, "invalid place path");
                    push = 1; break;
                case Op::PlaceSet:
                    if (!path_ok(in.a)) return fail(&f, pc, "invalid place path");
                    pop = 1; break;
                case Op::PlaceBuiltin:
                    if (!path_ok(in.a)) return fail(&f, pc, "invalid place path");
                    if (in.b < 0 || in.b >= static_cast<std::int32_t>(Builtin::Count) || !builtin_mutates(static_cast<Builtin>(in.b)))
                        return fail(&f, pc, "invalid mutating builtin");
                    if (in.c < 0 || in.c > 8) return fail(&f, pc, "invalid builtin argument count");
                    pop = in.c; push = 1; break;
                case Op::IncLocal: if (!slot_ok(in.a)) return fail(&f, pc, "slot out of range"); break;
                case Op::LoadField:
                    if (!slot_ok(in.a) || in.b < 0) return fail(&f, pc, "invalid operand");
                    push = 1; break;
                case Op::LtLocals:
                    if (!slot_ok(in.a) || !slot_ok(in.b)) return fail(&f, pc, "slot out of range");
                    push = 1; break;
                case Op::Count: return fail(&f, pc, "invalid opcode");
            }
            if (h < pop) return fail(&f, pc, std::string("stack underflow in ") + op_name(in.op));
            const std::int32_t nh = h - pop + push;
            if (nh > kMaxStack) return fail(&f, pc, "stack too deep");
            if (nh > max_h) max_h = nh;
            if (is_jump(in.op)) {
                if (in.a < 0 || static_cast<std::size_t>(in.a) >= n) return fail(&f, pc, "jump target out of range");
                const bool keeps = in.op == Op::JumpIfFalseOrPop || in.op == Op::JumpIfTrueOrPop || in.op == Op::JumpIfNotNullOrPop;
                if (!flow(static_cast<std::size_t>(in.a), keeps ? h : nh)) return fail(&f, pc, flow_error);
            }
            if (falls && !flow(pc + 1, nh)) return fail(&f, pc, flow_error);
        }
        f.max_stack = max_h;
    }
    return true;
}

// ---------------------------------------------------------------- disassembly
void disassemble(const Module& m, std::ostream& out) {
    out << "; Kuro bytecode v" << kVersion << "\n";
    out << "; " << m.functions.size() << " functions, " << m.constants.size() << " constants, " << m.types.size() << " types\n";
    for (std::size_t i = 0; i < m.constants.size(); ++i) {
        const Constant& c = m.constants[i];
        out << "const #" << i << " = ";
        if (c.kind == Constant::Kind::Int) out << c.i;
        else if (c.kind == Constant::Kind::Float) out << c.f << " (Float)";
        else out << '"' << c.s << '"';
        out << "\n";
    }
    for (std::size_t fi = 0; fi < m.functions.size(); ++fi) {
        const Function& f = m.functions[fi];
        out << "\nfn #" << fi << " " << f.name << " (arity " << f.arity << ", locals " << f.num_locals;
        if (f.self_mut) out << ", mutating";
        if (!f.var_slots.empty()) {
            out << ", var";
            for (auto s : f.var_slots) out << " " << s;
        }
        if (!f.capture_slots.empty()) out << ", captures " << f.capture_slots.size();
        out << ")" << (static_cast<std::int32_t>(fi) == m.entry ? "  ; entry" : "") << "\n";
        std::int32_t last_line = -1;
        for (std::size_t pc = 0; pc < f.code.size(); ++pc) {
            const Instr& in = f.code[pc];
            out << "  " << pc << "\t";
            if (f.lines[pc] != last_line) { out << "L" << f.lines[pc]; last_line = f.lines[pc]; }
            out << "\t" << op_name(in.op);
            const int n = op_operand_count(in.op);
            if (n > 0) out << " " << in.a;
            if (n > 1) out << " " << in.b;
            if (n > 2) out << " " << in.c;
            if (in.op == Op::Call && in.a >= 0 && static_cast<std::size_t>(in.a) < m.functions.size())
                out << "\t; " << m.functions[static_cast<std::size_t>(in.a)].name;
            if ((in.op == Op::CallBuiltin && in.a >= 0 && in.a < static_cast<int>(Builtin::Count)))
                out << "\t; " << builtin_name(static_cast<Builtin>(in.a));
            if (in.op == Op::Const && in.a >= 0 && static_cast<std::size_t>(in.a) < m.constants.size()) {
                const Constant& c = m.constants[static_cast<std::size_t>(in.a)];
                if (c.kind == Constant::Kind::String) out << "\t; \"" << c.s.substr(0, 40) << '"';
            }
            out << "\n";
        }
    }
}

} // namespace kuro::bc
