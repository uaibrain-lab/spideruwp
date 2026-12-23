#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Turn guest registers into C++ locals in XenonRecomp's output, where that is
provably the same.

  python scripts/localise_registers.py <work>/ppc <work>/ppc-local

XenonRecomp keeps every register in the PPCContext structure, so each value goes
through memory. Its own "as local" options assume that every function is whole
and follows the calling convention; code split at odd places (or compiled with
link-time register allocation) then silently loses values. This pass reads the
generated (and already patched) code instead and works out what each function
really takes from and gives to its neighbours:

  livein(F)  registers F reads before writing them (a prologue that only saves
             the caller's value on the stack does not count);
  out(F)     registers F may leave changed;
  demand(F)  those of out(F) that some caller reads after calling F.

Every register below becomes a local. Around a call, livein(callee) is written
to the context first and out(callee) that is still needed is read back after;
F loads livein(F) at entry and stores demand(F) at each return. In code that
follows the convention all of these are empty and nothing is emitted.

Argument and result registers (r1-r10, r13, f1-f13, v1-v13), the seldom used CR fields, LR,
MSR and FPSCR stay in the context.

Calls also go straight to the function's body instead of the weak name a host
may replace, except for the functions the host does replace (PPC_FUNC(sub_...)
in tools/): the compiler can then inline them. The output is game code: never commit it."""
import re
import shutil
import sys
from collections import defaultdict
from pathlib import Path

NAMES = ([f"r{n}" for n in (0, 11, 12)] + ["f0", "v0"] + [f"v{n}" for n in range(32, 64)] +
         [f"cr{n}" for n in (0, 6)] + ["ctr", "xer"])
VOLATILE_COUNT = len(NAMES)
NAMES += ([f"r{n}" for n in range(14, 32)] + [f"f{n}" for n in range(14, 32)] +
          [f"v{n}" for n in range(14, 32)] + [f"v{n}" for n in range(64, 128)])
BIT = {name: 1 << i for i, name in enumerate(NAMES)}
VOLATILE = (1 << VOLATILE_COUNT) - 1
KEPT = ((1 << len(NAMES)) - 1) & ~VOLATILE


def names(mask):
    out = []
    while mask:
        low = mask & -mask
        out.append(NAMES[low.bit_length() - 1])
        mask ^= low
    return out


def ctype(name):
    if name.startswith("cr"):
        return "PPCCRRegister"
    if name == "xer":
        return "PPCXERRegister"
    return "PPCVRegister" if name[0] == "v" else "PPCRegister"


REG = re.compile(r"ctx\.(r\d+|f\d+|v\d+|cr\d|ctr|xer)\b(?:\.(\w+))?")
ASSIGN = re.compile(r"ctx\.(\w+)(\.\w+)?(\[\w+\])? (\|?=) (?!=)")
STORE_V = re.compile(r"simde_mm_store_(?:si128|ps)\((?:\(simde__m128i\*\))?ctx\.(v\d+)\.\w+, ")
VMX = re.compile(r"wos_vmx::(\w+)\(ctx\.(v\d+)")
SET_CR6 = re.compile(r"wos_vmx::set_cr6\(ctx\.(cr\d)")
CR_DEF = re.compile(r"ctx\.(cr\d)\.(?:compare|setFromMask)\b")
CALL = re.compile(r"(\w+)\(ctx, base\);$")
GOTO = re.compile(r"goto (loc_[0-9A-F]+);")
SAVE = re.compile(r"PPC_STORE_U64\(ctx\.r1\.u32 \+ (-?\d+), ctx\.([rf]\d+)\.u64\);$")
SAVE_V = re.compile(r"simde_mm_store_si128\(\(simde__m128i\*\)\(base \+ \(\((?:ctx\.r(?:0|1|11|12)\.u32(?: \+ )?)+\) & ~0xF\)\), "
                    r"simde_mm_shuffle_epi8\(simde_mm_load_si128\(\(simde__m128i\*\)ctx\.(v\d+)\.u8\)")
BLEND = re.compile(r"simde_mm_store_ps\(ctx\.(v\d+)\.f32, simde_mm_blend_ps\(simde_mm_load_ps\(ctx\.\1\.f32\), "
                   r"simde_mm_permute_ps\(simde_mm_load_ps\(ctx\.(?!\1\.)v\d+\.f32\), \d+\), (\d+)\)\);")
RESTORE = re.compile(r"ctx\.([rf]\d+)\.u64 = PPC_LOAD_U64\(ctx\.r1\.u32 \+ (-?\d+)\);$")
FRAME = re.compile(r"ea = (-\d+) \+ ctx\.r1\.u32;$")
HELPER = re.compile(r"__(save|rest)(gprlr|fpr|vmx)_(\d+)$")
IMPL = re.compile(r"^PPC_FUNC_IMPL\(__imp__(\w+)\) \{$")

SELF_XOR = re.compile(r"(?:simde_mm_xor_si128\(simde_mm_load_si128\(\(simde__m128i\*\)ctx\.(v\d+)\.u8\), "
                      r"simde_mm_load_si128\(\(simde__m128i\*\)ctx\.\1\.u8\)\)|"
                      r"= ctx\.(r\d+)\.(?:u64 \^|s64 -) ctx\.\2\.[us]64;)")

_memo = {}


def effect(line):
    """(registers read, registers fully written, registers touched) of a statement."""
    got = _memo.get(line)
    if got is not None:
        return got
    use = write = partly = 0
    skip = set()
    m = ASSIGN.match(line)
    if m:
        name = m.group(1)
        if name == "xer":
            if m.group(2) == ".ca":
                write |= BIT["xer"]
            skip.add(m.start())
        elif name in BIT:
            # Word by word is always all four words, one line after the other.
            words = m.group(3) and m.group(2) in (".u32", ".s32", ".f32")
            if m.group(4) == "|=" or (m.group(3) and not words):
                partly |= BIT[name]
            else:
                write |= BIT[name]
                skip.add(m.start())
    elif line.startswith("--ctx.ctr"):
        partly |= BIT["ctr"]
    else:
        m = STORE_V.match(line)
        if m:
            if m.group(1) in BIT:
                write |= BIT[m.group(1)]
            skip.add(line.index("ctx."))
        m = CR_DEF.match(line)
        if m:
            if m.group(1) in BIT:
                write |= BIT[m.group(1)]
            skip.add(0)
        m = VMX.match(line)
        if m:
            if m.group(1) == "vpkd3d128":  # packs into part of its target
                partly |= BIT.get(m.group(2), 0)
            else:
                write |= BIT.get(m.group(2), 0)
                skip.add(line.index("ctx."))
        m = SET_CR6.search(line)
        if m:
            write |= BIT.get(m.group(1), 0)
            skip.add(m.start(1) - 4)
    m = SELF_XOR.search(line)
    if m:  # the usual way to make a zero
        return _memo.setdefault(line, (0, write, write | partly))
    read_after_write = write if SET_CR6.search(line) else 0
    for m in REG.finditer(line):
        if m.start() in skip or m.group(1) not in BIT:
            continue
        if m.group(1) == "xer" and m.group(2) != "ca":
            continue  # a compare copies the summary overflow bit, which nothing sets
        use |= BIT[m.group(1)] & ~read_after_write
    got = (use | partly, write, write | partly)
    if len(_memo) < 2_000_000:
        _memo[line] = got
    return got


def helper_range(kind, first):
    prefix, last = {"gprlr": ("r", 31), "fpr": ("f", 31), "vmx": ("v", 31 if first < 32 else 127)}[kind]
    mask = 0
    for n in range(first, last + 1):
        mask |= BIT[f"{prefix}{n}"]
    return mask


class Function:
    """One generated body as a list of blocks; a call or a return ends a block."""
    __slots__ = ("name", "unit", "first", "last", "lines", "blocks", "calls", "saves", "genuine", "writes",
                 "saved", "livein", "demand", "callers", "helpers", "restores", "live_after", "at", "maybe",
                 "dead", "blends")

    def __init__(self, name, unit, first, last, lines):
        self.name, self.unit, self.first, self.last, self.lines = name, unit, first, last, lines
        self.genuine = self.livein = self.demand = 0
        self.callers = []
        self.live_after = {}
        self.parse()

    def parse(self):
        lines = self.lines
        text = [l.strip() for l in lines]
        labels = {t[:-1]: i for i, t in enumerate(text) if t.startswith("loc_") and t.endswith(":")}
        n = len(text)
        starts, flow = {0}, {}   # flow[i] = successors of statement i, if not just i + 1
        calls = {}
        i = 0
        while i < n:
            t = text[i]
            if not t or t.startswith("//"):
                pass
            elif t.startswith("loc_") and t.endswith(":"):
                starts.add(i)
            elif t.startswith("switch ("):
                targets, k = [], i + 1
                while lines[k] != "\t}":
                    if text[k].startswith("case "):
                        targets.append(k + 1)
                        starts.add(k + 1)
                    k += 1
                flow[i] = targets
                starts.add(i + 1)
            elif t.startswith("if (") and t.endswith("{"):
                k = i + 1
                while lines[k] != "\t}":
                    k += 1
                flow[i] = [i + 1, k]
                starts.update((i + 1, k))
            else:
                m = GOTO.search(t)
                conditional = t.startswith("if (")
                if m:
                    target = labels[m.group(1)]
                    flow[i] = [target, i + 1] if conditional else [target]
                    starts.add(i + 1)
                elif t == "return;" or (conditional and t.endswith("return;")):
                    flow[i] = [-1, i + 1] if conditional else [-1]
                    starts.add(i + 1)
                else:
                    c = CALL.search(t)
                    if c or t.startswith("PPC_CALL_INDIRECT_FUNC("):
                        assert not conditional, t
                        calls[i] = c.group(1) if c else None
                        starts.update((i, i + 1))
            i += 1
        order = sorted(s for s in starts if s < n)
        index = {s: k for k, s in enumerate(order)}
        ends = order[1:] + [n]

        # What may have been written before each block (this function's own writes).
        succ, touched = [], []
        for s, e in zip(order, ends):
            f = flow.get(e - 1)
            if f is None:
                f = [e if e < n else -1]
            succ.append([index[x] if 0 <= x < n else -1 for x in f])
            w = 0
            for t in text[s:e]:
                if "ctx." in t and not t.startswith("//"):
                    w |= effect(t)[2]
            touched.append(w)
        for i, callee in calls.items():
            m = HELPER.match(callee or "")
            if m and m.group(1) == "rest":
                touched[index[i]] |= helper_range(m.group(2), int(m.group(3)))
        # Jump tables read as code follow some indirect jumps: nothing reaches them.
        reached, work = {0}, [0]
        while work:
            for x in succ[work.pop()]:
                if x >= 0 and x not in reached:
                    reached.add(x)
                    work.append(x)
        touched = [w if b in reached else 0 for b, w in enumerate(touched)]
        self.dead = {i for i in calls if index[i] not in reached}
        maybe, work = [0] * len(order), sorted(reached)
        while work:
            b = work.pop()
            after = maybe[b] | touched[b]
            for x in succ[b]:
                if x >= 0 and after & ~maybe[x]:
                    maybe[x] |= after
                    work.append(x)

        frame = 0
        for t in text:
            m = FRAME.match(t)
            if m:
                frame = -int(m.group(1))
                break
        self.saves = {}      # statement -> register it saves for the caller
        self.saved = 0
        self.blends = {}     # statement -> register it only fills in
        slots = defaultdict(set)
        for b, (s, e) in enumerate(zip(order, ends)):
            now = maybe[b]
            for i in range(s, e):
                t = text[i]
                if "ctx." not in t or t.startswith("//"):
                    continue
                m = SAVE.match(t)
                reg, slot = (m.group(2), int(m.group(1))) if m else (None, None)
                if not m:
                    m = SAVE_V.match(t)
                    reg = m.group(1) if m else None
                if reg in BIT and BIT[reg] & KEPT & ~now:
                    self.saves[i] = BIT[reg]
                    self.saved |= BIT[reg]
                    if slot is not None:
                        slots[reg].update((slot, slot + frame, slot - frame))
                # Inserting into lanes of a register nobody has set: its other lanes mean nothing.
                m = BLEND.match(t)
                if m and m.group(1) in BIT and (BIT[m.group(1)] & VOLATILE & ~now or self.fills(text, i, e)):
                    self.blends[i] = BIT[m.group(1)]
                now |= effect(t)[2]
        self.helpers = {}
        for i, callee in calls.items():
            m = HELPER.match(callee or "")
            if not m:
                continue
            mask = helper_range(m.group(2), int(m.group(3)))
            self.helpers[i] = (m.group(1), mask)
            if m.group(1) == "save":
                self.saved |= mask & ~maybe[index[i]]
        self.restores = set()
        for i, t in enumerate(text):
            m = RESTORE.match(t)
            if m and int(m.group(2)) in slots.get(m.group(1), ()):
                self.restores.add(i)

        self.writes = 0
        for w in touched:
            self.writes |= w
        self.calls = calls
        self.at = (order, ends, text)
        self.maybe = maybe
        self.build(succ)

    @staticmethod
    def fills(text, i, end):
        """Does a run of inserts starting at i set all four lanes before any is read?"""
        m = BLEND.match(text[i])
        name, lanes = m.group(1), int(m.group(2))
        for t in text[i + 1:end]:
            if lanes == 15:
                break
            m = BLEND.match(t)
            if m and m.group(1) == name:
                lanes |= int(m.group(2))
            elif re.search(rf"ctx\.{name}\b", t):
                break
        return lanes == 15

    def build(self, succ=None):
        order, ends, text = self.at
        if succ is None:
            succ = [b[2] for b in self.blocks]
        self.blocks = []
        for b, (s, e) in enumerate(zip(order, ends)):
            call = s if s in self.calls else None
            use = write = 0
            if call is None:
                for i in range(s, e):
                    t = text[i]
                    if "ctx." not in t or t.startswith("//"):
                        continue
                    u, w, _ = effect(t)
                    if i in self.saves and not self.saves[i] & self.genuine:
                        u &= ~self.saves[i]
                    u &= ~self.blends.get(i, 0)
                    use |= u & ~write
                    write |= w
            else:
                u, w, _ = effect(text[s])
                use, write = u, w
            self.blocks.append((use, write, succ[b], call))

    def is_tail(self, i):
        """A jump through CTR (no return address was set for it)."""
        text = self.at[2]
        k = i - 1
        while k >= 0 and (not text[k] or text[k].startswith("//")):
            k -= 1
        return not (k >= 0 and text[k].startswith("ctx.lr = "))


class Program:
    def __init__(self):
        self.functions = {}
        self.strange = defaultdict(int)
        self.hooked = set()
        for path in (Path(__file__).resolve().parent.parent / "tools").rglob("*.cpp"):
            self.hooked.update(re.findall(r"PPC_FUNC\((sub_[0-9A-F]+)\)",
                                          path.read_text(encoding="utf-8", errors="replace")))

    def out(self):
        """Registers each function may leave changed, through the calls it makes."""
        out = {name: f.writes & ~f.saved for name, f in self.functions.items()}
        users = defaultdict(set)
        for name, f in self.functions.items():
            for i, callee in f.calls.items():
                if callee in self.functions and i not in f.dead:
                    users[callee].add(name)
        work = set(out)
        while work:
            name = work.pop()
            for user in users[name]:
                more = out[name] & ~self.functions[user].saved & ~out[user]
                if more:
                    out[user] |= more
                    work.add(user)
        self.outs, self.users = out, users

    def call_effect(self, f, i, after):
        """(live before, passed in, read back) for the call at statement i."""
        callee = f.calls[i]
        if i in f.helpers:
            kind, mask = f.helpers[i]
            if kind == "save":
                wanted = mask & f.genuine
                if not wanted:  # the call goes away, r11/r12 are not needed for it
                    return after, 0, 0
                base = BIT["r12"]
                return after | mask | base, mask | base, 0
            wanted = mask & after
            if not wanted:
                return after, 0, 0
            base = BIT["r12"]
            return (after & ~mask) | base, base, wanted
        if callee is None:
            passed = 0
            if f.is_tail(i):
                passed = f.maybe[self.block_of(f, i)] & f.writes
            back = after & VOLATILE
            return after | passed, passed | back, back
        g = self.functions.get(callee)
        if g is None:  # an import: the host touches arguments and results only
            return after, 0, 0
        back = after & self.outs[callee]
        return g.livein | (after & ~back), g.livein, back

    @staticmethod
    def block_of(f, i):
        import bisect
        return bisect.bisect_left(f.at[0], i)

    def liveness(self, f):
        """Recomputes livein(f); returns the demands it puts on its callees."""
        blocks = f.blocks
        n = len(blocks)
        live = [0] * n
        preds = [[] for _ in range(n)]
        for b, (_, _, succ, _) in enumerate(blocks):
            for x in succ:
                if x >= 0:
                    preds[x].append(b)
        work, queued = list(range(n)), [True] * n
        after_of = [0] * n
        while work:
            b = work.pop()
            queued[b] = False
            use, write, succ, call = blocks[b]
            after = 0
            for x in succ:
                after |= f.demand if x < 0 else live[x]
            after_of[b] = after
            before = after if call is None else self.call_effect(f, call, after)[0]
            before = use | (before & ~write)
            if before != live[b]:
                live[b] = before
                for p in preds[b]:
                    if not queued[p]:
                        queued[p] = True
                        work.append(p)
        f.live_after = {blocks[b][3]: after_of[b] for b in range(n) if blocks[b][3] is not None}
        # A register put back from its save slot and then used: the save counts.
        genuine = live[0] & f.saved
        order, ends, text = f.at
        for i in f.restores:
            b = self.block_of(f, i + 1) - 1
            now = after_of[b]
            for k in range(ends[b] - 1, i, -1):
                t = text[k]
                if "ctx." in t and not t.startswith("//"):
                    u, w, _ = effect(t)
                    now = u | (now & ~w)
            genuine |= now & effect(text[i])[1]
        for i, (kind, mask) in f.helpers.items():
            if kind == "rest":
                genuine |= f.live_after[i] & mask & f.saved
        return live[0], genuine

    def solve(self):
        self.out()
        work, queued = list(self.functions), set(self.functions)
        rounds = 0
        while work:
            name = work.pop()
            queued.discard(name)
            f = self.functions[name]
            rounds += 1
            while True:
                livein, genuine = self.liveness(f)
                if not genuine & ~f.genuine:
                    break
                f.genuine |= genuine
                f.build()
            again = set()
            if livein & ~f.livein:
                f.livein |= livein
                again |= self.users[name]
            for i, callee in f.calls.items():
                g = self.functions.get(callee)
                if g is None or i in f.helpers:
                    continue
                want = f.live_after[i] & self.outs[callee]
                if want & ~g.demand:
                    g.demand |= want
                    again.add(callee)
            for x in again - queued:
                queued.add(x)
                work.append(x)
        return rounds

    def emit(self, f, declared):
        order, ends, text = f.at
        lines = f.lines
        used = f.livein | f.demand
        out = []

        def local(line):
            return REG.sub(lambda m: m.group(0)[4:] if m.group(1) in BIT else m.group(0), line)

        def give(mask):
            return [f"ctx.{r} = {r};" for r in names(mask)]

        def take(mask):
            return [f"{r} = ctx.{r};" for r in names(mask)]

        back_out = give(f.demand)
        for i, line in enumerate(lines):
            t = text[i]
            if not t or t.startswith("//"):
                continue  # half the size of the output
            indent = line[:len(line) - len(line.lstrip("\t"))]
            if i in f.calls:
                _, passed, back = self.call_effect(f, i, f.live_after[i])
                used |= passed | back
                if i in f.helpers and not passed and not back:
                    self.strange["save/restore calls dropped"] += 1
                    continue
                if passed or back:
                    self.strange["calls with registers passed"] += 1
                    if f.calls[i] is None and back:
                        self.strange["indirect calls read back (check)"] += 1
                out += [indent + s for s in give(passed)]
                line = local(line)
                if f.calls[i] in self.functions and f.calls[i] not in self.hooked:
                    line = line.replace(f.calls[i] + "(", "__imp__" + f.calls[i] + "(")
                    declared.add(f.calls[i])
                out.append(line)
                out += [indent + s for s in take(back)]
                used |= effect(t)[0]
                continue
            if back_out and t == "return;":
                out += [indent + s for s in back_out] + [line]
                continue
            if back_out and t.startswith("if (") and t.endswith("return;"):
                out.append(local(line)[:-len("return;")] + "{ " + " ".join(back_out) + " return; }")
                used |= effect(t)[0]
                continue
            if "ctx." in t:
                if i in f.saves and not f.saves[i] & f.genuine:
                    self.strange["saves dropped"] += 1
                    continue
                u, _, w = effect(t)
                used |= u | w
                if "ctx.xer" in t:
                    used |= BIT["xer"]
                line = local(line)
            out.append(line)
        if back_out and out and out[-1].strip() != "return;":
            out += ["\t" + s for s in back_out]
        head = [out[0]] if out else []  # PPC_FUNC_PROLOGUE
        by_type = defaultdict(list)
        for r in names(used):
            by_type[ctype(r)].append(r)
        for kind, regs in by_type.items():
            head.append(f"\t{kind} " + ", ".join(r + "{}" for r in regs) + ";")
        head += ["\t" + s for s in take(f.livein)]
        return head + out[1:]


def main():
    source, target = Path(sys.argv[1]), Path(sys.argv[2])
    target.mkdir(exist_ok=True)
    program = Program()
    units = {}
    for unit in sorted(source.glob("ppc_recomp.*.cpp"), key=lambda p: int(p.name.split(".")[1])):
        lines = unit.read_text(encoding="utf-8", errors="replace").split("\n")
        found, i = [], 0
        while i < len(lines):
            m = IMPL.match(lines[i])
            if m:
                end = lines.index("}", i)
                name = m.group(1)
                if not HELPER.match(name):
                    f = Function(name, unit.name, i + 1, end, lines[i + 1:end])
                    program.functions[name] = f
                    found.append(f)
                i = end
            i += 1
        units[unit.name] = (lines, found)
    print(f"{len(program.functions)} functions read", flush=True)
    rounds = program.solve()
    fs = program.functions.values()
    print(f"solved in {rounds} steps; take registers from callers: {sum(1 for f in fs if f.livein)} "
          f"({sum(1 for f in fs if f.livein & KEPT)} of the kept ones), give some back: "
          f"{sum(1 for f in fs if f.demand)} ({sum(1 for f in fs if f.demand & KEPT)})", flush=True)
    for name, (lines, found) in units.items():
        out, at, declared = [], 0, set()
        for f in found:
            out += lines[at:f.first]
            out += program.emit(f, declared)
            at = f.last
        out += lines[at:]
        first = next(i for i, line in enumerate(out) if line.startswith("__attribute__"))
        out[first:first] = [f'extern "C" PPC_FUNC(__imp__{n});' for n in sorted(declared)] + [""]
        text = "\n".join(out)
        path = target / name
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            path.write_text(text, encoding="utf-8", newline="\n")
    for other in source.iterdir():
        if other.is_file() and not re.match(r"ppc_recomp\.\d+\.cpp$", other.name):
            shutil.copy2(other, target / other.name)
    for what, count in sorted(program.strange.items()):
        print(f"  {what}: {count}")
    counts = defaultdict(int)
    for f in fs:
        for r in names(f.livein):
            counts[r] += 1
    print("  taken from callers:", ", ".join(f"{r} {c}" for r, c in sorted(counts.items(), key=lambda x: -x[1])[:24]))


if __name__ == "__main__":
    main()
