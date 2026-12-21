# SPDX-License-Identifier: Apache-2.0
"""Checked, deliberately small CXC extraction adapter. No C++ fallback parser.

Recognize one closed translation unit, ask CXC for its typed GIMPLE and check
every parsed expression's type in the original C++ scope. Compare the finite
semantics with a separately linked executable. The adapter, CXC frontend and
target remain trusted. Exhaustion is a test, never a Lean proof.
"""
import hashlib
import itertools
import json
import operator
import os
from pathlib import Path
import re
import tempfile

from runner import check_deadline, run

FLAGS = ["-std=c++23", "-O2"]
CPP = {"u8": "unsigned char", "i32": "int", "bool": "bool"}
LIMIT = 2147483647
OPS = {"+": operator.add, "-": operator.sub, "*": operator.mul,
       "/": operator.floordiv, "%": operator.mod, "<<": operator.lshift,
       ">>": operator.rshift, "<": operator.lt, ">": operator.gt,
       "<=": operator.le, ">=": operator.ge, "==": operator.eq, "!=": operator.ne}
PREC = {"||": 1, "&&": 2, "==": 3, "!=": 3, "<": 4, "<=": 4, ">": 4,
        ">=": 4, "<<": 5, ">>": 5, "+": 6, "-": 6, "*": 7, "/": 7, "%": 7}
TOKEN = re.compile(r"[A-Za-z_][A-Za-z_0-9]*|[0-9]+|<<|>>|<=|>=|==|!=|&&|\|\||[(){}\[\],;?:=<>!+*/%\-]")
IDENT = re.compile(r"[a-zA-Z][a-zA-Z_0-9]{0,62}")
RESERVED = {"main", "std", "int", "char", "unsigned", "if", "else", "return",
            "bool", "true", "false", "auto", "static_cast", "namespace", "putchar"}


def digest(value):
    data = json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False)
    return hashlib.sha256(data.encode()).hexdigest()


class Parser:
    def __init__(self, text, source):
        self.text, self.source = text, source
        self.tokens, self.code, self.path, self.checks, self.parameters = [], [], [], [], []
        self.pos, self.variables = 0, {}
        # No ignored text other than ASCII whitespace. In particular, never
        # accept extra declarations, macro input or a disguised side effect.
        def reject(pos, message):
            line = 1 + text.count("\n", 0, pos)
            column = pos - text.rfind("\n", 0, pos)
            raise ValueError(f"{source}:{line}:{column}: {message}")

        forbidden = re.search(r"\+\+|--|//|/\*|\*/|[^\x00-\x7f]", text)
        if forbidden:
            reject(forbidden.start(), "unsupported source spelling or side effect")
        end = 0
        for match in TOKEN.finditer(text):
            if text[end:match.start()].strip(" \t\r\n") or len(self.tokens) > 256:
                reject(end + len(text[end:match.start()]) - len(text[end:match.start()].lstrip()),
                       "unsupported token or translation unit too large")
            self.tokens.append(match)
            end = match.end()
        if text[end:].strip(" \t\r\n") or not self.tokens:
            reject(end, "unsupported input")

    def peek(self):
        return self.tokens[self.pos][0] if self.pos < len(self.tokens) else None

    def loc(self, at):
        p = self.tokens[at].start() if at < len(self.tokens) else len(self.text)
        end = self.tokens[at].end() if at < len(self.tokens) else p
        return dict(file=self.source, line=1 + self.text.count("\n", 0, p),
                    column=p-self.text.rfind("\n", 0, p), byteStart=p, byteEnd=end)

    def error(self, msg):
        here = self.loc(self.pos)
        raise ValueError(f"{self.source}:{here['line']}:{here['column']}: {msg}")

    def accept(self, tok):
        if self.peek() != tok:
            return False
        self.pos += 1
        return True

    def need(self, tok):
        if not self.accept(tok):
            self.error(f"expected {tok}, got {self.peek()}")

    def name(self):
        name = self.peek() or ""
        if not IDENT.fullmatch(name) or name in RESERVED or "__" in name:
            self.error("unsupported identifier")
        self.pos += 1
        return name

    def number(self):
        s = self.peek() or ""
        if not re.fullmatch(r"0|[1-9][0-9]{0,9}", s) or int(s) > LIMIT:
            self.error("expected a decimal int literal")
        self.pos += 1
        return int(s)

    def cpp_type(self):
        if self.accept("unsigned"):
            self.need("char")
            return "u8"
        if self.accept("int"):
            return "i32"
        self.need("bool")
        return "bool"

    def node(self, at, op, typ, *args, **attrs):
        n = len(self.code)
        self.code.append(dict(id=n, op=op, type=typ, args=list(args), path=self.path.copy(),
                              location=self.loc(at), **attrs))
        return n

    def typ(self, n):
        return self.code[n]["type"]

    def convert(self, at, n, target, explicit=False):
        src = self.typ(n)
        if src == target:
            return n
        if src == "u8" and target == "i32":
            return self.node(at, "promote", target, n)
        if src == "i32" and target == "u8":
            return self.node(at, "narrow", target, n, explicit=explicit, modulus=256)
        self.error(f"unsupported conversion {src} to {target}")

    def check(self, start, n):
        # decltype((x)) can be T& for a local variable. No qualifiers or
        # reference declarations are in this grammar.
        text = self.text[self.tokens[start].start():self.tokens[self.pos-1].end()]
        t = CPP[self.typ(n)]
        self.checks.append(f"static_assert(__is_same(decltype(({text})), {t}) || "
                           f"__is_same(decltype(({text})), {t}&));")
        return n

    def expression(self, minimum=0):
        start, token = self.pos, self.peek()
        if self.accept("("):
            n = self.expression()
            self.need(")")
        elif self.accept("static_cast"):
            self.need("<")
            t = self.cpp_type()
            self.need(">")
            self.need("(")
            n = self.convert(start, self.expression(), t, explicit=True)
            self.need(")")
        elif token in ("true", "false"):
            self.pos += 1
            n = self.node(start, "literal", "bool", value=token == "true")
        elif token in self.variables:
            self.pos += 1
            source = self.variables[token]
            n = self.node(start, "read", self.typ(source), source, name=token)
        else:
            n = self.node(start, "literal", "i32", value=self.number())
        self.check(start, n)
        while self.peek() in PREC and PREC[self.peek()] >= minimum:
            at, op = self.pos, self.peek()
            self.pos += 1
            logical = op in ("&&", "||")
            if logical:
                self.path.append([n, op == "&&"])
            right = self.expression(PREC[op] + 1)
            if logical:
                self.path.pop()
                if self.typ(n) != "bool" or self.typ(right) != "bool":
                    self.error("short circuit needs bool operands")
            else:
                n = self.convert(at, n, "i32")
                right = self.convert(at, right, "i32")
            n = self.node(at, op, "bool" if PREC[op] <= 4 else "i32", n, right)
            self.check(start, n)
        if minimum == 0 and self.accept("?"):
            at = self.pos - 1
            if self.typ(n) != "bool":
                self.error("condition must be bool")
            self.path.append([n, True])
            yes = self.expression()
            self.need(":")
            self.path[-1] = [n, False]
            no = self.expression()
            self.path.pop()
            if self.typ(yes) != self.typ(no):
                # Promotions are pure, but must not read the skipped branch.
                self.path.append([n, True])
                yes = self.convert(at, yes, "i32")
                self.path[-1] = [n, False]
                no = self.convert(at, no, "i32")
                self.path.pop()
            n = self.node(at, "select", self.typ(yes), n, yes, no)
            self.check(start, n)
        return n

    def returned(self, allow_block=False):
        block = allow_block and self.accept("{")
        at = self.pos
        self.need("return")
        n = self.convert(at, self.expression(), "u8")
        self.need(";")
        if block:
            self.need("}")
        return self.node(at, "return", "u8", n)

    def pure(self):
        while self.peek() in ("int", "unsigned", "bool", "auto"):
            at = self.pos
            t = None if self.accept("auto") else self.cpp_type()
            name = self.name()
            if name in self.variables:
                self.error("shadowing is unsupported")
            self.need("=")
            n = self.expression()
            self.need(";")
            t = t or self.typ(n)
            self.variables[name] = self.node(at, "let", t, self.convert(at, n, t), name=name)
        if not self.accept("if"):
            return self.returned()
        at = self.pos-1
        self.need("(")
        cond = self.expression()
        if self.typ(cond) != "bool":
            self.error("condition must be bool")
        self.need(")")
        self.path.append([cond, True])
        yes = self.returned(True)
        self.accept("else")
        self.path[-1] = [cond, False]
        no = self.returned(True)
        self.path.pop()
        return self.node(at, "select", "u8", cond, yes, no)

    def index(self):
        # The only mutable object allowed here has one definition, one
        # access and no intervening statements, aliases or calls.
        at = self.pos
        self.need("int")
        array = self.name()
        self.need("[")
        extent = self.number()
        if not 1 <= extent <= 65536:
            self.error("unsupported array extent")
        for token in ("]", "{", "}", ";", "if", "("):
            self.need(token)
        guard = self.expression()
        self.need(")")
        block = self.accept("{")
        self.need("return")
        access = self.pos
        self.need(array)
        self.need("[")
        self.path.append([guard, True])
        index = self.expression()
        out = self.node(access, "index", "i32", index, name=array, extent=extent,
                        declaration=self.loc(at))
        self.path.pop()
        self.need("]")
        self.need(";")
        if block:
            self.need("}")
        for token in ("return", "0", ";"):
            self.need(token)

        def match(n, op):
            x = self.code[n]
            if x["op"] != op:
                self.error("unsupported index or guard")
            return x["args"]

        def literal(n):
            match(n, "literal")
            if self.typ(n) != "i32":
                self.error("expected int literal")
            return self.code[n]["value"]

        lower, upper = match(guard, "&&")
        if self.code[lower]["op"] == ">=":
            i, zero = match(lower, ">=")
        else:
            zero, i = match(lower, "<=")
        j, hi = match(upper, "<")
        prod, offset = match(index, "+")
        k, var = match(prod, "*")
        if self.code[k]["op"] == "read":
            k, var = var, k
        for n in [i, j, var]:
            match(n, "read")
        self.bound = literal(hi)
        if literal(zero) or not 1 <= self.bound <= 65536 or literal(k) != 2 or literal(offset) != 1:
            self.error("expected 0 <= i && i < N and 2*i+1")
        return out

    def parse(self, symbol):
        self.namespace = ""
        if self.accept("namespace"):
            self.namespace = self.name()
            self.need("{")
        self.start = self.loc(self.pos)
        ret = self.cpp_type()
        self.function = self.name()
        self.qualified = (self.namespace + "::" if self.namespace else "") + self.function
        self.need("(")
        while True:
            at = self.pos
            typ = self.cpp_type()
            name = self.name()
            if name in self.variables or len(self.parameters) == 2:
                self.error("expected one or two distinct arguments")
            self.parameters.append(dict(name=name, type=typ, location=self.loc(at)))
            self.variables[name] = self.node(at, "parameter", typ, name=name)
            if not self.accept(","):
                break
        self.need(")")
        self.need("{")
        self.signature = self.qualified + "(" + ", ".join(CPP[p["type"]] for p in self.parameters) + ")"
        if not isinstance(symbol, str) or self.signature != re.sub(r",\s*", ", ", symbol):
            self.error("symbol does not match " + self.signature)
        if ret == "u8" and all(p["type"] == "u8" for p in self.parameters):
            self.kind, self.result = "u8", self.pure()
        elif ret == "i32" and [p["type"] for p in self.parameters] == ["i32"]:
            self.kind, self.result = "index", self.index()
        else:
            self.error("unsupported signature")
        self.close = self.pos
        self.need("}")
        if self.namespace:
            self.need("}")
        if self.peek() is not None:
            self.error("unexpected declaration or statement")
        return ret

    def checked_source(self):
        close = self.tokens[self.close].start()
        return ("static_assert(__CHAR_BIT__ == 8 && sizeof(int) == 4);\n"
                + self.text[:close] + "\n".join(self.checks) + self.text[close:])


def statements(ir):
    """Build obligations with the same short-circuit guards as the evaluator."""
    expr, goals, clauses = [], [], []
    indexed = ir["kind"] == "index"
    infix = {"==": "=", "!=": "≠", "<=": "≤", ">=": "≥", "&&": "∧", "||": "∨"}
    for node in ir["instructions"]:
        op = node["op"]
        args = [expr[i] for i in node["args"]]

        def require(kind, predicate):
            guards = [(expr[n] if on else f"¬ {expr[n]}") for n, on in node["path"]]
            clause = "(" + " → ".join([*guards, predicate]) + ")"
            clauses.append(clause)
            goals.append(dict(kind=kind, instruction=node["id"], location=node["location"],
                              proposition=clause))

        if op == "parameter":
            term = "i" if indexed else "ab"[node["id"]]
        elif op == "literal":
            term = str(node["value"])
        elif op in ("let", "read", "return", "promote"):
            term = args[0]
        elif op == "select":
            term = f"(if {args[0]} then {args[1]} else {args[2]})"
        elif op == "index":
            term = args[0]
            require("bounds", f"0 ≤ {term} ∧ {term} < {node['extent']}")
        elif op == "narrow":
            if not node["explicit"]:
                require("lossless", f"{args[0]} < 256")
            term = f"({args[0]} % 256)"
        else:
            a, b = args
            if op in ("<<", ">>"):
                require("shift", f"{b} < 32")
                term = f"({a} {'*' if op == '<<' else '/'} (2 ^ {b}))"
            else:
                term = f"({a} {infix.get(op, op)} {b})"
            if op == "-":
                require("nonnegative", f"{b} ≤ {a}")
            if op in ("/", "%"):
                require("nonzero", f"{b} ≠ 0")
            if op in ("+", "*", "<<"):
                require("overflow", f"{term} ≤ {LIMIT}")
        if len(term) > 4096:
            raise ValueError("expanded expression too large")
        expr.append(term)
    result = expr[ir["result"]]
    if not indexed:
        expected = "min (a + b) 255" if ir["spec"] == "sat_add_u8" else None
        require("spec" if expected else "range",
                f"{result} = {expected}" if expected else f"{result} < 256")
    inputs = "i" if indexed else "a b" if len(ir["parameters"]) == 2 else "a"
    intro = f"∀ {inputs} : {'Int' if indexed else 'Nat'}, "
    if not indexed:
        intro += "".join(f"{arg} < 256 → " for arg in inputs.split())
    ir.update(obligations=goals, leanExpression=result, leanStatement=intro+" ∧ ".join(clauses))
    if len(ir["leanStatement"]) > 32768:
        raise ValueError("obligation too large")


def failure(ir, values, node, kind, reason, expected, actual):
    return dict(inputs={p["name"]: x for p, x in zip(ir["parameters"], values)}, kind=kind,
                reason=reason, location=node["location"], instruction=node["id"],
                expected=expected, actual=actual)


def evaluate(ir):
    """Evaluate exactly the reachable path; never evaluate an undefined operation."""
    code = ir["instructions"]
    indexed = ir["kind"] == "index"
    count = len(ir["parameters"])
    domain = range(ir["bound"]) if indexed else range(256)
    data, reached = bytearray(), [0] * len(code)
    problem = None
    for values in itertools.product(domain, repeat=count):
        if reached[0] % 256 == 0:
            check_deadline()
        results = [None] * len(code)
        for n in code:
            if n["path"] and any(results[j] != active for j, active in n["path"]):
                continue
            pos, op, args = n["id"], n["op"], n["args"]
            reached[pos] += 1
            a = results[args[0]] if args else None
            b = results[args[1]] if len(args) > 1 else None
            if op == "parameter":
                x = values[pos]
            elif op == "literal":
                x = n["value"]
            elif op in ("return", "read", "let", "promote"):
                x = a
            elif op == "select":
                x = results[args[1] if a else args[2]]
            elif op == "narrow":
                if not n["explicit"] and a > 255:
                    return None, reached, failure(ir, values, n, "domain", "lossy implicit narrowing", "0..255", a)
                x = a % 256
            elif op == "index":
                if not 0 <= a < n["extent"]:
                    return None, reached, failure(ir, values, n, "bounds", "index outside array", f"< {n['extent']}", a)
                x = a
            elif op == "&&":
                x = a and b
            elif op == "||":
                x = a or b
            else:
                if op in ("/", "%") and b == 0:
                    return None, reached, failure(ir, values, n, "domain", "zero divisor", "nonzero", b)
                if op in ("<<", ">>") and not 0 <= b < 32:
                    return None, reached, failure(ir, values, n, "domain", "invalid shift count", "0..31", b)
                x = OPS[op](a, b)
                if x < 0 or x > LIMIT:
                    return None, reached, failure(ir, values, n, "domain", "outside supported int range", f"0..{LIMIT}", x)
            results[pos] = x
        if not indexed:
            result = results[ir["result"]]
            data.append(result)
            if ir["spec"] == "sat_add_u8" and problem is None:
                oracle = min(values[0] + values[1], 255)
                if result != oracle:
                    problem = failure(ir, values, code[ir["result"]], "spec",
                                      "not saturating addition", oracle, result)
    return bytes(data), reached, problem


def rows(ir):
    """Return the checked byte table, first argument outermost."""
    if not ir["ok"] or ir["kind"] != "u8":
        raise ValueError("requires a checked u8 extraction")
    if ir["digest"] != digest({k: v for k, v in ir.items() if k != "digest"}):
        raise ValueError("requires an intact checked u8 extraction")
    data, _, problem = evaluate(ir)
    if problem or hashlib.sha256(data).hexdigest() != ir["differential"]["sha256"]:
        raise ValueError("differential rows no longer match")
    return data


def harness(parser):
    decl = f"unsigned char {parser.function}(" + ", ".join("unsigned char" for _ in parser.parameters) + ");"
    if parser.namespace:
        decl = f"namespace {parser.namespace} {{ {decl} }}"
    count = 256 ** len(parser.parameters)
    args = "n / 256, n % 256" if count > 256 else "n"
    return f"""{decl}
extern "C" int putchar(int);
int main() {{
    const char hex[] = "0123456789abcdef";
    for (int n = 0; n < {count}; ++n) {{
        unsigned char result = ::{parser.qualified}({args});
        if (putchar(hex[result / 16]) < 0 || putchar(hex[result % 16]) < 0) return 1;
    }}
}}
"""


def checked(command, cwd):
    result = run(command, cwd, timeout=30)
    if result.returncode:
        raise ValueError(f"extraction tool failed ({result.returncode}): {result.stderr[:1500]}")
    return result.stdout


def compile_model(parser, ir, cxc, directory):
    command = [str(cxc), *FLAGS]
    (directory / "source.cpp").write_bytes(parser.text.encode("ascii"))
    (directory / "types.cpp").write_bytes(parser.checked_source().encode("ascii"))
    checked([*command, "-fsyntax-only", "types.cpp"], directory)
    checked([*command, "-fdump-tree-gimple-lineno=typed.ir", "-c", "source.cpp", "-o", "source.o"], directory)
    dump = (directory / "typed.ir").read_text(encoding="utf-8")
    declaration = f"{CPP[ir['resultType']]} {parser.qualified} (" + ", ".join(
        CPP[p["type"]] + " " + p["name"] for p in parser.parameters) + ")"
    if not dump.startswith(declaration+"\n") or not re.search(r"\[source.cpp:\d+:\d+\]", dump):
        raise ValueError("CXC typed declaration or source positions do not match")
    if ir["kind"] == "index":
        access = parser.code[parser.result]
        if f"int {access['name']}[{access['extent']}];" not in dump:
            raise ValueError("CXC array extent does not match")
    return dict(format="gcc-gimple-lineno", declaration=declaration,
                expressionChecks=len(parser.checks), sha256=hashlib.sha256(dump.encode()).hexdigest(),
                body=dump)


def compare(parser, ir, cxc, directory, data):
    # The caller has consumed every token of the source and rejected calls,
    # directives, loops and side effects. Never execute an undefined row.
    if data is None:
        return dict(status="blocked", compared=0)
    program = directory / ("oracle.exe" if os.name == "nt" else "oracle")
    (directory / "oracle.cpp").write_bytes(harness(parser).encode("ascii"))
    checked([str(cxc), *FLAGS, "source.o", "oracle.cpp", "-o", program.name], directory)
    output = checked([str(program)], directory)
    if len(output) != len(data)*2 or not re.fullmatch("[0-9a-f]+", output):
        raise ValueError("invalid output from differential executable")
    actual = bytes.fromhex(output)
    if actual != data:
        i = next(i for i, (x,y) in enumerate(zip(actual, data)) if x != y)
        args = (i,) if len(parser.parameters) == 1 else divmod(i, 256)
        ir["counterexample"] = failure(ir, args, parser.code[parser.result], "differential",
                                        "CXC disagrees with extracted IR", data[i], actual[i])
    return dict(status="passed" if actual == data else "failed", compared=len(actual),
                sha256=hashlib.sha256(actual).hexdigest())


def extract(root: Path, binding: dict, cxc: Path, work: Path) -> dict:
    root, cxc = root.resolve(strict=True), cxc.resolve(strict=True)
    if binding.get("defines") or binding.get("includes"):
        raise ValueError("macros and include directories are outside the extraction subset")
    source = Path(binding["source"])
    path = (root / source).resolve(strict=True)
    if source.is_absolute() or not path.is_relative_to(root) or not path.is_file() or path.stat().st_size > 16384:
        raise ValueError("expected a small package-relative source file")
    snapshot = path.read_bytes()
    parser = Parser(snapshot.decode("ascii"), source.as_posix())
    result_type = parser.parse(binding["symbol"])
    spec = binding.get("spec", parser.kind)
    if spec != parser.kind and not (spec == "sat_add_u8" and parser.kind == "u8" and len(parser.parameters) == 2):
        raise ValueError("unsupported specification or incompatible signature")
    ir = dict(format="cx-formal-ir/1", kind=parser.kind, spec=spec, signature=parser.signature,
              parameters=parser.parameters, resultType=result_type, result=parser.result,
              instructions=parser.code, location=parser.start, sourceSha256=hashlib.sha256(snapshot).hexdigest(),
              compilerSha256=hashlib.sha256(cxc.read_bytes()).hexdigest(), flags=FLAGS.copy(),
              types={"u8": dict(bits=8, signed=False), "i32": dict(bits=32, signed=True),
                     "bool": dict(bits=1, signed=False)},
              trusted=["restricted C++ recognizer", "CXC hosted frontend and target", "IR adapter"],
              maximumEvidence="bound")
    if parser.kind == "index":
        ir.update(bound=parser.bound, scope="guarded-index-access")
    else:
        ir["scope"] = "pure-function"
    statements(ir)
    work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=work.resolve(), prefix="extract-") as td:
        directory = Path(td)
        driver = json.loads(checked([str(cxc), "--version", "--json"], directory))
        if driver.get("schema") != "cxc.driver.v1" or driver.get("backend") != "gcc":
            raise ValueError("expected a hosted CXC driver")
        ir["compiler"] = dict(engine=driver["gnuDriver"],
                              triple=checked([str(cxc), "-dumpmachine"], directory).strip())
        ir["compilerIR"] = compile_model(parser, ir, cxc, directory)
        data, visits, problem = evaluate(ir)
        ir["counterexample"] = problem
        ir["coverage"] = dict(inputs=parser.bound if parser.kind == "index" else 256**len(parser.parameters),
                              evaluated=visits[0], visits=visits, instructions=len(parser.code),
                              reachable=sum(bool(n) for n in visits))
        if parser.kind == "index":
            options = ["--strict", "--portable", "-fsyntax-only", "source.cpp"]
            result = run([str(cxc), *FLAGS, *options], directory, timeout=30)
            if result.returncode and "[CX3003]" not in result.stderr:
                raise ValueError("CXC Strict failed: " + result.stderr[:1500])
            ir["strict"] = dict(accepted=result.returncode == 0, flags=options[:-1],
                                diagnostic="CX3003" if result.returncode else None,
                                diagnosticText=result.stderr.replace("source.cpp", source.as_posix())[:1500])
            ir["ok"] = not problem and not result.returncode
        else:
            ir["differential"] = compare(parser, ir, cxc, directory, data)
            ir["ok"] = ir["counterexample"] is None and ir["differential"]["status"] == "passed"
    if path.read_bytes() != snapshot:
        raise ValueError("source changed during extraction")
    ir["digest"] = digest(ir)
    return ir
