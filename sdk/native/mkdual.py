#!/usr/bin/env python3
# mkdual.py - one C source, two builds: ARM when Aurora68 Native is there, 68k otherwise (a68dual.h,
# sdk/native/README.md "One source for both"). MPL-2.0.
#
#   mkdual.py filters.c -o build/ [--arm-only] [--libc] [-I DIR] [-D NAME[=VALUE]] [--include HEADER] [--name NAME]
#             [--no-build]
#
# --arm-only leaves out the 68k copy: for routines that are no use at a 68k's speed (the Mac half is smaller and
# the source need not build for the 68k). Without the ARM core they then do nothing, and NAME_dual_mode() answers
# a68DualNone, so the program can say it needs Aurora68 Native.
#
# --libc gives the ARM half the SDK's C library (libc/: stdio with files through the Mac, malloc, printf to the
# Pi's log, math.h...): the Mac half then answers its asks with a68serve.h, and NAME_dual_on_ask() lets the program
# answer asks of its own.
#
# Reads the routines marked A68_DUAL in filters.c and writes, in the output folder:
#   filters_dual.h   for the Mac program: the routines' prototypes and filters_dual_stop/_mode/_use/_error
#   filters_dual.c   the Mac half, to compile into the program instead of filters.c: it includes filters.c
#                    (renamed to *_68k), carries the ARM image, and calls one or the other
#   filters_arm.c    the ARM half's dispatcher: it includes filters.c too, and checks every Mac pointer
#   filters_armc.h   the ARM half, compiled, linked and packed by mkblob.py (not with --no-build)
# The Mac half needs -I for sdk/native, the output folder and filters.c's folder.
import argparse
import os
import re
import subprocess
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
LIBC = os.path.join(HERE, "libc")
VERSION = open(os.path.join(HERE, "VERSION")).read().strip()

# the scalar types a marked routine may take or give: (32-bit words, signed, kind)
SCALARS = {
    "int8_t": (1, True, "int"), "uint8_t": (1, False, "int"),
    "int16_t": (1, True, "int"), "uint16_t": (1, False, "int"),
    "int32_t": (1, True, "int"), "uint32_t": (1, False, "int"),
    "int64_t": (2, True, "int64"), "uint64_t": (2, False, "int64"),
    "float": (1, False, "float"), "double": (2, False, "double"),
}
FORBIDDEN = {"int", "long", "short", "char", "unsigned", "signed", "size_t", "Boolean", "Size", "Ptr", "Handle"}
QUALS = {"const", "volatile"}
MAGIC = 0x41363844  # 'A68D'


def fail(msg, where=None):
    sys.stderr.write("mkdual.py: " + (where + ": " if where else "") + msg + "\n")
    sys.exit(1)


def strip_comments(text):
    """comments and string/char literals blanked (same length, newlines kept), so line numbers still count"""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(c + re.sub(r"[^\n]", " ", text[i + 1:j]) + c)
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def balanced(text, i):
    """text[i] is '(': the index just after its ')'"""
    depth = 0
    for j in range(i, len(text)):
        if text[j] == "(":
            depth += 1
        elif text[j] == ")":
            depth -= 1
            if depth == 0:
                return j + 1
    return -1


def split_top(text):
    parts, depth, cur = [], 0, ""
    for c in text:
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
        if c == "," and depth == 0:
            parts.append(cur)
            cur = ""
        else:
            cur += c
    if cur.strip():
        parts.append(cur)
    return parts


class Param:
    pass


def parse_type(tytext, where, what, allow_typedefs):
    """a type as written: (C text, pointer?, scalar name or None, pointee text)"""
    t = " ".join(tytext.replace("*", " * ").split()).replace(" *", "*").replace("*", " *").replace("* ", "*")
    words = t.split()
    stars = words.count("*")
    base = [w for w in words if w != "*" and w not in QUALS]
    if stars > 1:
        fail("%s: a pointer to a pointer cannot be checked; pass the buffer itself" % what, where)
    if not base:
        fail("%s: no type" % what, where)
    for w in base:
        if stars and base in (["char"], ["unsigned", "char"], ["signed", "char"]):
            break               # a string or bytes: char is a byte on both sides
        if w in FORBIDDEN:
            fail("%s: '%s' is not the same size in both halves; use int32_t, uint16_t, ... (a68dual.h)" % (what, w),
                 where)
    if stars:
        b = " ".join(base)
        if b in SCALARS or b == "void" or b in ("char", "unsigned char", "signed char"):
            pass
        elif len(base) == 2 and base[0] == "struct":
            pass
        elif not allow_typedefs:
            fail("%s: '%s' is a type mkdual.py cannot see; point at a struct, a scalar or void, or name the header "
                 "that defines it with --include" % (what, b), where)
        return t, True, None, b
    b = " ".join(base)
    if b == "void":
        return t, False, "void", None
    if b not in SCALARS:
        fail("%s: '%s' cannot be passed between the halves; use int8_t..uint64_t, float, double or a pointer"
             % (what, b), where)
    return t, False, b, None


def parse(path, allow_typedefs):
    raw = open(path, encoding="latin-1").read()
    text = strip_comments(raw)
    routines = []
    for m in re.finditer(r"\bA68_DUAL\b", text):
        line = text.count("\n", 0, m.start()) + 1
        where = "%s:%d" % (os.path.basename(path), line)
        ls = text.rfind("\n", 0, m.start()) + 1
        if text[ls:m.start()].strip().startswith("#"):
            continue                                    # its #define
        k = text.find("(", m.end())
        if k < 0:
            fail("A68_DUAL without a routine after it", where)
        head = text[m.end():k].split()
        if not head:
            fail("A68_DUAL without a routine after it", where)
        name = head[-1]
        if not re.match(r"^[A-Za-z_]\w*$", name):
            fail("cannot read the routine's name", where)
        e = balanced(text, k)
        if e < 0:
            fail("unbalanced parentheses", where)
        after = text[e:].lstrip()
        if after.startswith(";"):
            continue                                    # a prototype: the definition comes later
        if not after.startswith("{"):
            fail("%s: expected the routine's body after its parameters" % name, where)
        rtext, rptr, rscalar, _ = parse_type(" ".join(head[:-1]), where, name + "'s result", allow_typedefs)
        if rptr:
            fail("%s: a routine cannot return a pointer (the halves' addresses differ); return an offset" % name,
                 where)
        params = []
        ptext = text[k + 1:e - 1].strip()
        if ptext and ptext != "void":
            for raw_p in split_top(ptext):
                p = Param()
                p.len = None
                p.bytes = False
                mm = re.search(r"\bA68_(LEN|BYTES)\s*\(", raw_p)
                if mm:
                    pe = balanced(raw_p, mm.end() - 1)
                    p.len = raw_p[mm.end():pe - 1].strip()
                    p.bytes = mm.group(1) == "BYTES"
                    if raw_p[pe:].strip():
                        fail("%s: A68_LEN/A68_BYTES must come last in a parameter" % name, where)
                    raw_p = raw_p[:mm.start()]
                nm = re.search(r"([A-Za-z_]\w*)\s*$", raw_p)
                if not nm:
                    fail("%s: a parameter without a name" % name, where)
                p.name = nm.group(1)
                if p.name.startswith("a68d_"):
                    fail("%s: names starting a68d_ are mkdual.py's own" % name, where)
                p.text, p.ptr, p.scalar, p.pointee = parse_type(raw_p[:nm.start()], where,
                                                                "%s's parameter %s" % (name, p.name), allow_typedefs)
                if p.scalar == "void":
                    fail("%s: parameter %s is void" % (name, p.name), where)
                if p.ptr and p.len is None:
                    fail("%s: say how much %s points at: A68_LEN(count) or A68_BYTES(bytes) after it"
                         % (name, p.name), where)
                if not p.ptr and p.len is not None:
                    fail("%s: %s is not a pointer, so it takes no A68_LEN" % (name, p.name), where)
                params.append(p)
        words = 0
        for p in params:
            p.word = words
            words += 1 if p.ptr else SCALARS[p.scalar][0]
        if words > 6:
            fail("%s: %d words of parameters; at most 6 (a pointer or a 32-bit value is one, a 64-bit value or a "
                 "double two). Put them in a struct and pass its pointer" % (name, words), where)
        names = [p.name for p in params]
        for p in params:
            if p.ptr:
                for ident in re.findall(r"\b[A-Za-z_]\w*\b", p.len):
                    if ident in names and next(q for q in params if q.name == ident).ptr:
                        fail("%s: %s's length uses the pointer %s" % (name, p.name, ident), where)
        if any(r["name"] == name for r in routines):
            fail("%s is marked twice" % name, where)
        routines.append({"name": name, "ret": rscalar, "rtext": rtext, "params": params, "words": words,
                         "where": where})
    if not routines:
        fail("no routine is marked A68_DUAL", os.path.basename(path))
    return routines


def decl(text, name):
    """a type and a name as C is usually written: uint8_t *p, uint32_t n"""
    return text + name if text.endswith("*") else text + " " + name


def proto(r, name=None):
    ps = ", ".join(decl(p.text, p.name) for p in r["params"]) or "void"
    return "%s %s(%s)" % (r["rtext"], name or r["name"], ps)


def signature(routines):
    s = ";".join("%d:%s" % (i + 1, proto(r)) for i, r in enumerate(routines))
    return zlib.crc32(s.encode()) & 0xffffffff


def gen_arm(base, src, routines, sig, includes, arm_only=False, libc=False):
    o = []
    o.append("/* %s_arm.c - made by sdk/native/mkdual.py from %s: do not edit. The ARM half's dispatcher. */\n"
             % (base, src))
    o.append('#include "a68arm.h"\n#include "a68dual.h"\n')
    if libc:
        o.append('#include "a68libc.h"\n')
    for h in includes:
        o.append('#include "%s"\n' % h)
    o.append('#include "%s"\n\n' % src)
    o.append("/* a Mac pointer as an ARM one, if all of it is the Mac's RAM in one piece; else this call goes to the 68k */\n")
    o.append("static void *a68d_ptr(const A68Env *env, const char *fn, const char *arg, uint32_t addr, uint64_t len)\n{\n")
    o.append("\tvoid *p;\n\tif (!addr)\n\t\treturn 0;\n")
    o.append("\tp = len <= 0xffffffffu ? a68_mac(env, addr, len ? (uint32_t)len : 1) : 0;\n")
    o.append("\tif (!p) {\n\t\tenv->log(\"[NATIVE] %%s: %%s at %%x (%%u bytes) is not the Mac's RAM in one piece: %s\\n\",\n"
             % ("not done" if arm_only else "the 68k does this call"))
    o.append("\t\t         fn, arg, addr, (uint32_t)(len > 0xffffffffu ? 0xffffffffu : len));\n")
    o.append("\t\t__builtin_trap();\n\t}\n\treturn p;\n}\n\n")
    o.append("A68_MAIN(a68d_env, a68d_sel, a68d_a)\n{\n")
    if libc:
        o.append("\ta68libc_enter(a68d_env);\t/* the C library's asks and log */\n")
    o.append("\tswitch (a68d_sel) {\n")
    o.append("\tcase 0:\n\t\treturn ((uint64_t)0x%08xu << 32) | 0x%08xu;\n" % (MAGIC, sig))
    for i, r in enumerate(routines):
        o.append("\tcase %d: {\t\t/* %s */\n" % (i + 1, proto(r)))
        for p in r["params"]:
            if p.ptr:
                continue
            w = p.word
            k = SCALARS[p.scalar]
            if k[2] == "int":
                cast = "(int32_t)" if k[1] else ""
                o.append("\t\t%s %s = (%s)%sa68d_a[%d];\n" % (p.text, p.name, p.scalar, cast, w))
            elif k[2] == "int64":
                o.append("\t\t%s %s = (%s)(((uint64_t)a68d_a[%d] << 32) | a68d_a[%d]);\n" % (p.text, p.name, p.scalar, w, w + 1))
            elif k[2] == "float":
                o.append("\t\tunion { uint32_t u; float f; } a68d_u_%s = { a68d_a[%d] };\n" % (p.name, w))
                o.append("\t\t%s %s = a68d_u_%s.f;\n" % (p.text, p.name, p.name))
            else:
                o.append("\t\tunion { uint64_t u; double d; } a68d_u_%s = { ((uint64_t)a68d_a[%d] << 32) | a68d_a[%d] };\n"
                         % (p.name, w, w + 1))
                o.append("\t\t%s %s = a68d_u_%s.d;\n" % (p.text, p.name, p.name))
        for p in r["params"]:
            if not p.ptr:
                continue
            size = "1" if (p.bytes or p.pointee == "void") else "sizeof(%s)" % p.pointee
            o.append("\t\t%s = (%s)a68d_ptr(a68d_env, \"%s\", \"%s\", a68d_a[%d], (uint64_t)(%s) * %s);\n"
                     % (decl(p.text, p.name), p.text, r["name"], p.name, p.word, p.len, size))
        call = "%s(%s)" % (r["name"], ", ".join(p.name for p in r["params"]))
        rk = SCALARS.get(r["ret"])
        if r["ret"] == "void":
            o.append("\t\t%s;\n\t\treturn 0;\n" % call)
        elif rk[2] == "int":
            o.append("\t\treturn (uint32_t)%s;\n" % call)
        elif rk[2] == "int64":
            o.append("\t\treturn (uint64_t)%s;\n" % call)
        elif rk[2] == "float":
            o.append("\t\tunion { float f; uint32_t u; } a68d_r = { %s };\n\t\treturn a68d_r.u;\n" % call)
        else:
            o.append("\t\tunion { double d; uint64_t u; } a68d_r = { %s };\n\t\treturn a68d_r.u;\n" % call)
        o.append("\t}\n")
    o.append("\t}\n\treturn A68_BAD_SELECTOR;\n}\n")
    return "".join(o)


def struct_decls(routines):
    seen = []
    for r in routines:
        for p in r["params"]:
            if p.ptr and p.pointee.startswith("struct ") and p.pointee not in seen:
                seen.append(p.pointee)
    return "".join("%s;\n" % s for s in seen)


def gen_header(base, src, routines, includes, arm_only=False, libc=False):
    g = re.sub(r"\W", "_", base).upper() + "_DUAL_H"
    o = ["/* %s_dual.h - made by sdk/native/mkdual.py%s from %s: do not edit.\n" % (base, " --arm-only" if arm_only else "", src),
         (" * The routines run on the Pi's ARM core only: without Aurora68 Native they do nothing (check\n"
          " * %s_dual_mode() first). Compile %s_dual.c into the program, not %s. */\n" % (base, base, src)) if arm_only else
         (" * The routines run on the Pi's ARM core when Aurora68 Native is there, else on the 68k; compile\n"
          " * %s_dual.c into the program instead of %s. */\n" % (base, src)),
         "#ifndef %s\n#define %s\n#include \"a68dual.h\"\n" % (g, g)]
    for h in includes:
        o.append('#include "%s"\n' % h)
    o.append(struct_decls(routines))
    o.append("\n")
    for r in routines:
        o.append("%s;\n" % proto(r))
    if arm_only:
        o.append("\n/* a68DualArm (2) when the routines run on the ARM core, a68DualNone (3) when they cannot (no Aurora68\n")
        o.append("   Native, native calls turned off, the image refused): they then do nothing and return 0 */\n")
    else:
        o.append("\n/* a68DualArm (2) when the routines run on the ARM core, a68Dual68k (1) when on the 68k; the first call\n")
        o.append("   decides, loading the ARM half if it can */\n")
    o.append("short %s_dual_mode(void);\n" % base)
    o.append("/* a68DualAuto (the default) or a68Dual68k: the next call decides again */\n")
    o.append("void %s_dual_use(short how);\n" % base)
    o.append("/* the last A68Native error (a68native.h: a68nErrNone when there is no Aurora68 Native), 0 if none */\n")
    o.append("short %s_dual_error(void);\n" % base)
    if libc:
        o.append("/* answers the ARM half's own asks (a68_ask(a68_env(), code, ...)), the codes not the C library's; fn gets the\n")
        o.append("   code and the five arguments and returns the answer */\n")
        o.append("void %s_dual_on_ask(unsigned long (*fn)(unsigned long code, const unsigned long *args));\n" % base)
    o.append("/* frees the ARM half on the Pi%s: call it before the program quits */\n"
             % (", and the files and memory its C library had" if libc else ""))
    o.append("void %s_dual_stop(void);\n" % base)
    o.append("\n#endif\n")
    return "".join(o)


CALL_PLAIN = """\tst = A68NativeCallv(%(b)s_h, sel, args, n, hi, lo, 0);
"""
CALL_LIBC = """\t{
\t\tA68NBlock b;
\t\tst = A68NativeStart(&b, %(b)s_h, sel, args, n);
\t\twhile (st == a68nAsks)
\t\t\tst = A68NativeResume(&b, %(b)s_answer(b.resultLo, b.arg));
\t\t*hi = b.resultHi;
\t\t*lo = b.resultLo;
\t}
"""
SERVE_LIBC = """static A68Serve %(b)s_srv;
static unsigned long (*%(b)s_onask)(unsigned long code, const unsigned long *args);

/* the ARM half asks: its C library's files and memory (a68serve.h), else the program's own asks */
static unsigned long %(b)s_answer(unsigned long code, const unsigned long *args)
{
\tshort mine;
\tunsigned long r = A68ServeAsk(&%(b)s_srv, code, args, &mine);
\tif (!mine && %(b)s_onask)
\t\tr = %(b)s_onask(code, args);
\treturn r;
}

void %(b)s_dual_on_ask(unsigned long (*fn)(unsigned long code, const unsigned long *args))
{
\t%(b)s_onask = fn;
}

"""


def gen_mac(base, src, routines, sig, arm_only=False, libc=False):
    b = base
    if arm_only:
        o = ["/* %s_dual.c - made by sdk/native/mkdual.py --arm-only from %s: do not edit.\n" % (b, src),
             " * The Mac half: the ARM half as a C array, and for each routine a function that calls it on the ARM core.\n",
             " * There is no 68k copy: without the ARM core the routines do nothing and return 0. */\n",
             '#include "a68native.h"\n#include "%s_dual.h"\n#include "%s_armc.h"\n' % (b, b)]
        if libc:
            o.append('#include "a68serve.h"\n')
    else:
        o = ["/* %s_dual.c - made by sdk/native/mkdual.py from %s: do not edit.\n" % (b, src),
             " * The Mac half: %s compiled for the 68k (its routines renamed *_68k), the ARM half as a C array, and\n" % src,
             " * for each routine a function that calls the ARM core when it can and the 68k when it cannot. */\n",
             '#include "a68native.h"\n#include "%s_dual.h"\n#include "%s_armc.h"\n' % (b, b)]
        if libc:
            o.append('#include "a68serve.h"\n')
        o.append("\n")
        for r in routines:
            o.append("#define %s %s_68k\n" % (r["name"], r["name"]))
        o.append('#include "%s"\n' % src)
        for r in routines:
            o.append("#undef %s\n" % r["name"])
    other = "a68DualNone" if arm_only else "a68Dual68k"
    o.append("""
static A68NHandle %(b)s_h;
static short %(b)s_mode, %(b)s_want, %(b)s_err;
static unsigned char %(b)s_faults[%(n)d];    /* each routine's faults in a row: at 8 %(faultnote)s */

%(servecode)sstatic void %(b)s_start(void)
{
\tunsigned long hi = 0, lo = 0;
\tshort err = a68nErrNone;
\t%(b)s_mode = %(other)s;
\tif (%(b)s_want == a68Dual68k)
\t\treturn;
\tif (A68NativeAvailable()) {
\t\terr = A68NativeLoad(%(b)s_armc, (long)sizeof %(b)s_armc, &%(b)s_h);
\t\tif (err == a68nOK) {
\t\t\terr = A68NativeCallv(%(b)s_h, 0, 0, 0, &hi, &lo, 0);
\t\t\tif (err == a68nOK && (hi != 0x%(magic)08xUL || lo != 0x%(sig)08xUL))
\t\t\t\terr = a68nErrImage;      /* not the ARM half of this %(src)s */
\t\t\tif (err != a68nOK) {
\t\t\t\tA68NativeFree(%(b)s_h);
\t\t\t\t%(b)s_h = 0;
\t\t\t}
\t\t}
\t}
\t%(b)s_err = err;
\tif (err == a68nOK)
\t\t%(b)s_mode = a68DualArm;
}

/* 1 if the ARM core did it; 0 if the 68k must. A crash or a time-out (the Pi's log says which) sends only that
   call to the 68k, unless that routine has failed 8 times in a row (then it stays on the 68k); anything else
   (native calls turned off, the image gone) sends every call there from then on. */
static short %(b)s_call(unsigned long sel, const unsigned long *args, short n, unsigned long *hi, unsigned long *lo)
{
\tshort st;
\tif (!%(b)s_mode)
\t\t%(b)s_start();
\tif (%(b)s_mode != a68DualArm || %(b)s_faults[sel] >= 8)
\t\treturn 0;
%(callcode)s\tif (st == a68nOK) {
\t\t%(b)s_faults[sel] = 0;
\t\treturn 1;
\t}
\t%(b)s_err = st;
\tif (st == a68nErrFault || st == a68nErrTimeout) {
\t\t%(b)s_faults[sel]++;
\t} else {
\t\tA68NativeFree(%(b)s_h);
\t\t%(b)s_h = 0;
\t\t%(b)s_mode = %(other)s;
\t}
\treturn 0;
}

short %(b)s_dual_mode(void)
{
\tif (!%(b)s_mode)
\t\t%(b)s_start();
\treturn %(b)s_mode;
}

void %(b)s_dual_stop(void)
{
\tif (%(b)s_h)
\t\tA68NativeFree(%(b)s_h);
%(stopcode)s\t%(b)s_h = 0;
\t%(b)s_mode = 0;
\tmemset(%(b)s_faults, 0, sizeof %(b)s_faults);
}

void %(b)s_dual_use(short how)
{
\t%(b)s_dual_stop();
\t%(b)s_want = how;
}

short %(b)s_dual_error(void)
{
\treturn %(b)s_err;
}
""" % {"b": b, "magic": MAGIC, "sig": sig, "src": src, "n": len(routines) + 1, "other": other,
       "faultnote": "it is not tried again" if arm_only else "it stays on the 68k",
       "callcode": (CALL_LIBC if libc else CALL_PLAIN) % {"b": b},
       "stopcode": "\tA68ServeEnd(&%s_srv);\n" % b if libc else "",
       "servecode": SERVE_LIBC % {"b": b} if libc else ""})
    for i, r in enumerate(routines):
        o.append("\n%s\n{\n" % proto(r))
        ps = r["params"]
        need_u = any(not p.ptr and SCALARS[p.scalar][2] in ("float", "double") for p in ps)
        o.append("\tunsigned long a68d_a[%d]%s, a68d_hi = 0, a68d_lo = 0;\n" % (max(1, r["words"]), "" if r["words"] else " = { 0 }"))
        rk = SCALARS.get(r["ret"])
        if rk and rk[2] == "float":
            o.append("\tunion { unsigned long u; float f; } a68d_r;\n")
        if rk and rk[2] == "double":
            o.append("\tunion { unsigned long w[2]; double d; } a68d_r;\n")
        if need_u:
            o.append("\tunion { float f; double d; unsigned long w[2]; } a68d_u;\n")
        for p in ps:
            w = p.word
            if p.ptr:
                o.append("\ta68d_a[%d] = (unsigned long)%s;\n" % (w, p.name))
                continue
            k = SCALARS[p.scalar]
            if k[2] == "int":
                o.append("\ta68d_a[%d] = (unsigned long)%s%s;\n" % (w, "(long)" if k[1] else "", p.name))
            elif k[2] == "int64":
                o.append("\ta68d_a[%d] = (unsigned long)((uint64_t)%s >> 32);\n\ta68d_a[%d] = (unsigned long)(uint64_t)%s;\n"
                         % (w, p.name, w + 1, p.name))
            elif k[2] == "float":
                o.append("\ta68d_u.f = %s;\n\ta68d_a[%d] = a68d_u.w[0];\n" % (p.name, w))
            else:
                o.append("\ta68d_u.d = %s;\n\ta68d_a[%d] = a68d_u.w[0];\n\ta68d_a[%d] = a68d_u.w[1];\n" % (p.name, w, w + 1))
        args = ", ".join(p.name for p in ps)
        cond = "%s_call(%d, a68d_a, %d, &a68d_hi, &a68d_lo)" % (b, i + 1, r["words"])
        call68 = "%s_68k(%s)" % (r["name"], args)
        if arm_only:                            # no 68k copy: nothing done, 0 returned
            call68 = "0" if rk and rk[2] in ("int", "int64") else "0.0f" if rk and rk[2] == "float" else \
                     "0.0" if rk else None
            if r["ret"] == "void":
                o.append("\t(void)%s;\n\t(void)a68d_hi;\n\t(void)a68d_lo;\n}\n" % cond)
                continue
        if r["ret"] == "void":
            o.append("\tif (%s)\n\t\treturn;\n\t%s;\n" % (cond, call68))
        else:
            if rk[2] == "int":
                res = "(%s)%sa68d_lo" % (r["ret"], "(long)" if rk[1] else "")
            elif rk[2] == "int64":
                res = "(%s)(((uint64_t)a68d_hi << 32) | a68d_lo)" % r["ret"]
            elif rk[2] == "float":
                res = None
                o.append("\tif (%s) {\n\t\ta68d_r.u = a68d_lo;\n\t\treturn a68d_r.f;\n\t}\n\treturn %s;\n" % (cond, call68))
            else:
                res = None
                o.append("\tif (%s) {\n\t\ta68d_r.w[0] = a68d_hi;\n\t\ta68d_r.w[1] = a68d_lo;\n\t\treturn a68d_r.d;\n\t}\n\treturn %s;\n"
                         % (cond, call68))
            if res:
                o.append("\tif (%s)\n\t\treturn %s;\n\treturn %s;\n" % (cond, res, call68))
        o.append("\t(void)a68d_hi;\n\t(void)a68d_lo;\n}\n" if r["ret"] == "void" else "}\n")
    return "".join(o)


def run(cmd):
    r = subprocess.run(cmd)
    if r.returncode:
        fail("this failed: " + " ".join(cmd))


def main():
    ap = argparse.ArgumentParser(description="one C source, two builds: ARM when Aurora68 Native is there, else 68k "
                                 "(--arm-only: the ARM core or nothing)")
    ap.add_argument("source")
    ap.add_argument("-o", "--out", required=True, help="the folder for the generated files")
    ap.add_argument("--name", help="the base name (default: the source's)")
    ap.add_argument("-I", dest="incdirs", action="append", default=[], help="an include folder for the ARM build")
    ap.add_argument("-D", dest="defines", action="append", default=[], help="a macro for the ARM build")
    ap.add_argument("--include", action="append", default=[],
                    help="a header the routines' parameter types come from (lets them point at typedef'd types)")
    ap.add_argument("--no-build", action="store_true", help="only write the C files")
    ap.add_argument("--arm-only", action="store_true",
                    help="no 68k copy: the routines run on the ARM core or not at all (NAME_dual_mode() says which)")
    ap.add_argument("--libc", action="store_true",
                    help="the SDK's C library for the ARM half (libc/: stdio through the Mac, malloc, printf to the Pi's log)")
    ap.add_argument("--version", action="version", version="Aurora68 Native SDK " + VERSION)
    ap.add_argument("--cc", default=os.environ.get("ARMCC", "aarch64-linux-gnu-gcc"))
    ap.add_argument("--ld", default=os.environ.get("ARMLD", "aarch64-linux-gnu-ld"))
    a = ap.parse_args()

    src = os.path.basename(a.source)
    base = a.name or os.path.splitext(src)[0]
    if not re.match(r"^[A-Za-z_]\w*$", base):
        fail("'%s' cannot be a C name: give --name" % base)
    routines = parse(a.source, bool(a.include))
    sig = signature(routines)
    os.makedirs(a.out, exist_ok=True)
    files = {
        base + "_arm.c": gen_arm(base, src, routines, sig, a.include, a.arm_only, a.libc),
        base + "_dual.h": gen_header(base, src, routines, a.include, a.arm_only, a.libc),
        base + "_dual.c": gen_mac(base, src, routines, sig, a.arm_only, a.libc),
    }
    for fn, text in files.items():
        p = os.path.join(a.out, fn)
        if not os.path.exists(p) or open(p).read() != text:
            open(p, "w").write(text)
    if not a.no_build:
        o = lambda f: os.path.join(a.out, f)
        srcdir = os.path.dirname(os.path.abspath(a.source))
        flags = ["-mbig-endian", "-march=armv8-a", "-O2", "-std=gnu99", "-ffreestanding", "-fno-pic", "-fno-pie",
                 "-mcmodel=small", "-mno-outline-atomics", "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                 "-fno-unwind-tables", "-fno-math-errno", "-Wall", "-Wno-unused-parameter", "-Wno-unused-function",
                 "-I" + HERE, "-I" + srcdir, "-I" + a.out]
        if a.libc:
            flags.append("-I" + os.path.join(LIBC, "include"))
        flags += ["-I" + d for d in a.incdirs] + ["-D" + d for d in a.defines]
        objs = [o(base + "_arm.o"), o("a68arm_rt.o")]
        run([a.cc] + flags + ["-c", "-o", o(base + "_arm.o"), o(base + "_arm.c")])
        lib = ["-fno-builtin", "-fno-tree-loop-distribute-patterns"]
        run([a.cc] + flags + lib + ["-c", "-o", o("a68arm_rt.o"), os.path.join(HERE, "a68arm_rt.c")])
        if a.libc:
            for f in ("a68libc.c", "a68math.c", "a68setjmp.S"):
                obj = o(os.path.splitext(f)[0] + ".o")
                run([a.cc] + flags + lib + ["-c", "-o", obj, os.path.join(LIBC, f)])
                objs.append(obj)
        run([a.ld, "-EB", "-T", os.path.join(HERE, "a68arm.ld"), "--emit-relocs", "--no-warn-rwx-segments",
             "-o", o(base + "_arm.elf")] + objs)
        run([sys.executable, os.path.join(HERE, "mkblob.py"), o(base + "_arm.elf"), "-o", o(base + "_arm.armc"),
             "--c", base + "_armc", o(base + "_armc.h")])
    print("mkdual.py: %s: %d routine%s (%s)%s; compile %s_dual.c into the Mac program instead of %s"
          % (src, len(routines), "" if len(routines) == 1 else "s", ", ".join(r["name"] for r in routines),
             (", ARM only" if a.arm_only else "") + (", with the C library" if a.libc else ""), os.path.join(a.out, base), src))


if __name__ == "__main__":
    main()
