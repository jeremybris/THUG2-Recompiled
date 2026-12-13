# local patch, Linux: writes OUT from the names in DEF (the game code's exports.def). The executable calls a recompiled
# function's body by name (__imp__sub_XXXXXXXX); the code that has it is built and opened at run time, so each name
# here is a hidden function that looks its body up in the opened library on the first call.
file(STRINGS ${DEF} lines REGEX "^    __imp__")
set(text "#include \"cpu/x86_ops.h\"\nnamespace dispatch {\nX86Func* GameSymbol(const char* name);\n}\n")
string(APPEND text "#define X86_IMPORT(n) \\\n")
string(APPEND text "    extern \"C\" __attribute__((weak, visibility(\"hidden\"))) void n(X86Context& ctx, uint8_t* base) { \\\n")
string(APPEND text "        static X86Func* const f = dispatch::GameSymbol(#n); \\\n        f(ctx, base); \\\n    }\n")
list(TRANSFORM lines STRIP)
list(TRANSFORM lines PREPEND "X86_IMPORT(")
list(TRANSFORM lines APPEND ")")
list(JOIN lines "\n" body)
file(WRITE ${OUT} "${text}${body}\n")
