// Built-in functions and methods. The checker types them; each backend implements them.
// IDs are part of the bytecode format: append new entries, never reorder.
#pragma once

namespace kuro {

enum class Builtin : int {
    // free functions
    Print = 0, Len, Str, ToInt, ToFloat, ParseInt, ParseFloat,
    Sqrt, Floor, Ceil, Round, Sin, Cos, Pow, Abs, Min, Max,
    Assert, Panic, Exit, Input, ReadFile, WriteFile, Args, Clock, Env,
    // String methods
    StrLen, StrContains, StrStartsWith, StrEndsWith, StrFind, StrSlice, StrSplit, StrTrim,
    StrUpper, StrLower, StrReplace, StrChars, StrRepeat,
    // Array methods (mutating ones are marked in builtin_mutates)
    ArrLen, ArrPush, ArrPop, ArrInsert, ArrRemove, ArrClear, ArrContains, ArrIndexOf,
    ArrSlice, ArrReversed, ArrSort, ArrJoin, ArrFirst, ArrLast, ArrMap, ArrFilter,
    // Map methods
    MapLen, MapGet, MapContains, MapRemove, MapKeys, MapValues,
    // appended in 0.2
    Eprint,
    Count
};

inline bool builtin_mutates(Builtin b) {
    switch (b) {
        case Builtin::ArrPush: case Builtin::ArrPop: case Builtin::ArrInsert: case Builtin::ArrRemove:
        case Builtin::ArrClear: case Builtin::ArrSort: case Builtin::MapRemove:
            return true;
        default: return false;
    }
}

const char* builtin_name(Builtin b);

} // namespace kuro
