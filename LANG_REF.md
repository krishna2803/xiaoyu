# Xiaoyu Language Reference

## A first program

```xiaoyu
import io;

fun main {
  let name = "xiaoyu";
  cwriteln "hello, " name "!";
}
```

```sh
xiaoyu hello.xy      # writes hello.ll
lli hello.ll         # hello, xiaoyu!
```

`main` takes no parameters and returns nothing or an `i32` exit code.

## Lexical structure

- Comments start with `//` and run to the end of the line. There are no block
  comments.
- Identifiers are `[A-Za-z_][A-Za-z0-9_]*`. `elif`, `as` and `_` are
  ordinary identifiers with special meaning in one place each.
- Keywords: `let mut fun return if else loop until break continue match enum
  struct import new free ref opt nil true false` and the primitive type names.

- Decimal integers: `42`, and `1'000'000` with `'` as a digit separator.
- Hex, octal and binary integers: `0x2A`, `0o52`, `0b1010'0001`.
- An integer suffix fixes the type: `7u8`, `42i64`, `1usize`.
- Floats: `1.5`, `1.`, `1e4`, `2.5e-3`, `3f32`, `0.5f64`.
- Characters: `'A'`, `'a'`, `' '`, `'\n'`, `'\''`. A character literal is
  exactly one ASCII character and has type `byte`, unless the context wants
  another integer type (`let code: i32 = 'A';` is `65`).
- Strings: `"hello"`. Strings and characters share the escapes `\n`, `\t`,
  `\r`, `\\`, `\"`, `\'` and `\0`.
- `true`, `false`, and `nil` for an empty reference.

## Types

- `i8`, `i16`, `i32`, `i64`, `isize`: signed integers. `isize` is as wide as
  a pointer on the target.
- `u8`, `u16`, `u32`, `u64`, `usize`: unsigned integers.
- `byte`: an unsigned 8-bit character. It does arithmetic like `u8` but
  prints as a character.
- `f32`, `f64`: floats.
- `bool`: `true` or `false`. It never converts to or from integers
  implicitly.
- `[T; N]`: an array of `N` values of `T`.
- `ref T`: a reference to a `T`. `opt ref T` is a reference that may be
  `nil`.
- `fun(A, B) -> R`: a function value. `fun(A)` returns nothing.
- struct and enum names: user-defined types.

## Variables

```xiaoyu
fun main {
  let answer = 42;           // immutable, type inferred as i32
  let mut count: u64 = 0;    // mutable, annotated
  count += 1;

  let zeroed: [i32; 4];      // no initializer: zero-initialized
  let word: [byte] = "hi";   // array length comes from the initializer: [byte; 3]

  let answer = answer + 1;   // shadowing makes a new variable
  {
    let answer = "inner";    // blocks open a scope
    cwriteln answer;
  }
  cwriteln answer " " count " " zeroed[0] " " word;
}
```

A `let` needs a type, an initializer, or both. Assigning to a variable that
was not declared `mut` is an error.

### How literals get their type

An unsuffixed integer literal takes the integer (or float) type the context
asks for, and defaults to `i32`. An unsuffixed float literal defaults to
`f32`. Otherwise both sides of an operator must have the same type, so mixed
types need an explicit `as`:

```xiaoyu
fun main {
  let big: i64 = 3;
  let total = big * 1'000'000'000;   // the literal becomes an i64
  let ratio = 1 + big;               // works from the left too
  let small: i32 = 2;
  let mixed = big + small as i64;    // different types need `as`
  cwriteln total " " ratio " " mixed;
}
```

Literals that do not fit their type are errors (`let x: u8 = 256;`).
Arithmetic on values wraps around instead of failing, and integer division
truncates toward zero:

```xiaoyu
fun main {
  let small: u8 = 250;
  let big: i32 = 2'147'483'647;
  let low: i8 = -128;
  cwriteln (small + 10);           // 4
  cwriteln (big + 1);              // -2147483648
  cwriteln (low - 1);              // 127
  cwriteln (0u32 - 1);             // 4294967295
  cwriteln (-7 / 2) " " (-7 % 2);  // -3 -1
}
```

## Operator Precedence

| Operators | Notes |
|-----------|-------|
| `a.b` `a[i]` `f(x, y)` | member access, indexing, call |
| `f x y` | juxtaposition call (see Functions) |
| `-x` `!x` `~x` `&x` `*x` | negation, logical not, bitwise not, reference, dereference |
| `x as T` | conversion |
| `*` `/` `%` | integer division truncates; `%` works on floats |
| `+` `-` | |
| `<<` `>>` | `>>` is arithmetic for signed types |
| `<` `>` `<=` `>=` | |
| `==` `!=` | also for `bool`, enums, references and functions |
| `&` | bitwise and; also on `bool` |
| `^` | |
| `\|` | |
| `&&` | short-circuit, `bool` only |
| `\|\|` | short-circuit, `bool` only |
| `c ? a : b` | right associative |
| `=` `+=` `-=` `*=` `/=` `%=` `&=` `\|=` `^=` `<<=` `>>=` | right associative |

`` ` `` is lexed and parsed but reserved: using it is an error.

Some operators from C-like languages do not exist:

- no `++` or `--`; write `x += 1` and `x -= 1`. `x++` and `--x` are
  reported as errors, while `x - -1` (with a space) is ordinary subtraction
- no `**` power operator
- no `&&=` or `||=`
- no comma operator and no `sizeof`
- no unary `+`

## Control flow

```xiaoyu
fun classify(n: i32) -> ref byte {
  if n < 0 {
    return "negative";
  } elif n == 0 {
    return "zero";
  } else {
    return "positive";
  }
}

fun main {
  let mut i = 0;
  loop until i == 3 {              // checked before every iteration
    cwriteln i " is " classify(i - 1);
    i += 1;
  }

  let mut n = 0;
  loop {                           // runs until `break`
    n += 1;
    if n % 2 == 1 {
      continue;
    }
    if n > 6 {
      break;
    }
    cwrite n " ";
  }
  cwriteln();

  cwriteln (n > 5 ? "big" : "small");
}
```

- Conditions must be `bool` and no other type
- `loop until c { ... }` behaves like `while !c`

### match

`match` works on integers (including `byte`) and enums. Arms are a pattern
followed by a block: an integer literal, a character literal, an enum variant,
or `_`, which matches anything. A match on an enum without `_` must name every
variant.

```xiaoyu
fun day_name(day: i32) -> ref byte {
  match day {
    1 { return "mon"; }
    7 { return "sun"; }
    _ { return "another day"; }
  }
}

fun kind(c: byte) -> ref byte {
  match c {
    ' ' { return "space"; }
    '\n' { return "newline"; }
    _ { return "something else"; }
  }
}

fun main {
  cwriteln day_name(1) ", " day_name(4);
  cwriteln kind(' ') ", " kind('x');
}
```

## Functions

```xiaoyu
fun add(a: i32, b: i32) -> i32 {
  return a + b;
}

fun greet {                          // no parameters, no result
  cwriteln "hi";
}

fun clamp(mut value: i32, low: i32, high: i32) -> i32 {
  if value < low {                   // `mut` lets a parameter be reassigned
    value = low;
  }
  if value > high {
    value = high;
  }
  return value;
}

fun factorial(n: u64) -> u64 {
  return n <= 1 ? 1 : n * factorial(n - 1);
}

fun main {
  greet();
  cwriteln add(2, 3) " " (add 2 3) " " clamp(50, 0, 10) " " factorial(10);
}
```

Functions can be declared in any order, so recursion and mutual recursion
just work. A function with a result type must return on every path.

### Calls: parentheses and juxtaposition

`f(a, b)` and `f a b` both call `f`. Juxtaposition arguments are simple
expressions: names, literals, member access, indexing, paren calls, and
anything in parentheses. Everything else binds looser than the call:

```xiaoyu
fun main {
  let mut a = 2;
  let b = 3;
  cwriteln "sum = " (a + b);   // parenthesize operators inside arguments
  let r = &a;
  cwriteln "via ref " (*r);    // `cwriteln "via ref " *r` would multiply
}
```

Whitespace decides what `(` means after an expression: `f(x)` is a call and
`f (x)` passes `(x)` as a juxtaposition argument. Both call `f`, but only
the second form lets you write `cwriteln "a" (x + 1)`.

## Arrays

```xiaoyu
fun sum(values: ref i32, count: i32) -> i32 {
  let mut total = 0;
  let mut i = 0;
  loop until i == count {
    total += values[i];
    i += 1;
  }
  return total;
}

fun main {
  let mut primes = [2, 3, 5, 7];
  primes[0] = 1;
  let copy = primes;                       // arrays are values: this copies
  let grid: [[i32; 3]; 2] = [[1, 2, 3], [4, 5, 6]];
  cwriteln sum(&primes, 4) " " copy[3] " " grid[1][2];
}
```

`&primes` is a `ref [i32; 4]`, which converts to `ref i32` (a reference to
the first element) when that is what is expected. Indexing works on arrays,
references to arrays, and plain references. A constant index past the end of
a fixed array is a compile-time error; other indices are not checked.

## Strings and byte arrays

A string literal is a NULL-terminated `ref byte`. It can also initialize a
`[byte; N]`, which is then a mutable copy padded with zeros.

```xiaoyu
fun length(text: ref byte) -> i32 {
  let mut n = 0;
  loop until text[n] == 0 {
    n += 1;
  }
  return n;
}

fun main {
  let mut word: [byte; 16] = "xiaoyu";
  word[0] = 'X';
  cwriteln word " has " length(&word) " bytes, starts with " word[0];
}
```

## Structs

```xiaoyu
struct point {
  x: i32;
  y: i32;
}

struct segment {
  start: point;
  end: point;
}

fun length_squared(s: segment) -> i32 {
  let dx = s.end.x - s.start.x;
  let dy = s.end.y - s.start.y;
  return dx * dx + dy * dy;
}

fun main {
  let mut s = mut segment { mut point { 0, 0 }, mut point { 3, 4 } };
  s.end.y = 8;
  cwriteln length_squared(s);
}
```

A struct literal is `mut Name { field, field, ... }` with one value per field,
in declaration order. Structs are values: passing or assigning one copies it.
A struct cannot contain itself by value; use `opt ref` for recursive links.

## References

```xiaoyu
struct counter {
  value: i32;
}

fun swap(a: ref i32, b: ref i32) {
  let t = *a;
  *a = *b;
  *b = t;
}

fun bump(c: ref counter) {
  c.value += 1;                 // fields are reached through the reference
}

fun main {
  let mut x = 1;
  let mut y = 2;
  swap(&x, &y);

  let mut c = mut counter { 0 };
  bump(&c);

  let missing: opt ref i32 = nil;
  cwriteln x " " y " " c.value " " (missing == nil);
}
```

- `&place` makes a `ref T`. The place must be mutable: a `let mut`
  variable, or something reached through a reference.
- `*r` reads or writes the referenced value. `r.field` and `r[i]`
  dereference automatically.
- `ref T` converts to `opt ref T` implicitly. Going back needs `as ref T`.
- `nil` is only allowed where an `opt ref` is expected.

## Dynamic memory

```xiaoyu
struct node {
  value: i32;
  next: opt ref node;
}

fun main {
  let mut list: opt ref node = nil;
  let mut i = 1;
  loop until i > 3 {
    list = new node { i, list };          // allocate and initialize
    i += 1;
  }

  let mut cursor = list;
  loop until cursor == nil {
    cwrite cursor.value " ";
    let next = cursor.next;
    free cursor;
    cursor = next;
  }
  cwriteln();

  let n = 5;
  let squares = new [i64; n];             // n zeroed elements, as `ref i64`
  squares[4] = 16;
  let cell = new i32;                     // one zeroed value
  cwriteln squares[4] " " (*cell);
  free squares;
  free cell;
}
```

`new T` and `new [T; n]` return zeroed memory. `new S { ... }` initializes a
struct. Memory is released with `free`; nothing is freed automatically.

## Lambdas and function types

```xiaoyu
fun apply(f: fun(i32) -> i32, value: i32) -> i32 {
  return f(value);
}

fun double(x: i32) -> i32 {
  return x * 2;
}

fun main {
  let square = fun (x: i32) -> i32 { return x * x; };
  let say = fun () { cwriteln "called"; };
  say();

  let table: [fun(i32) -> i32; 2] = [square, double];
  cwriteln apply(square, 4) " " apply(double, 4) " " table[0](5);
  cwriteln apply(fun (x: i32) -> i32 { return x - 1; }, 10);
}
```

A lambda is `fun (params) [-> T] { body }` used as an expression. Lambdas do
not capture: using a local variable of the enclosing function inside a lambda
is an error. Named functions are values of the same `fun(...)` types.

## Enums

```xiaoyu
enum color { red; green; blue }

fun describe(c: color) -> ref byte {
  match c {
    red { return "warm"; }
    green { return "natural"; }
    blue { return "cool"; }
  }
}

fun main {
  let c = color.blue;
  cwriteln describe(c) " " (c == color.blue) " " (c as i32);
  cwriteln describe(1 as color);
}
```

Variants are written `enum_name.variant` in expressions and as bare names in
`match` arms. They are numbered from zero.

## Conversions

`as` converts between numeric types (truncating, extending or rounding toward
zero), from `bool` or an enum to an integer, from an integer to an enum, and
between reference types.

```xiaoyu
fun main {
  let f: f64 = 3.99;
  let c = 'A';
  cwriteln (f as i32) " " (300 as u8) " " (-1 as u32) " " (true as i32) " " (c as i32);
}
```

## Console I/O

`cwrite` prints its arguments with no separators. `cwriteln` also prints a
newline. Both are also available as `io.cwrite` and `io.cwriteln` after
`import io;`.

Each argument is printed according to its type:

- integers print in decimal
- `byte` values and character literals print as characters
- `f32` and `f64` print like C's `%g`, with 6 significant digits
- `bool` prints `true` or `false`
- enums print their variant number
- `ref byte` and `[byte; N]` print as NUL-terminated strings

`cread` reads whitespace-separated values into mutable variables, each by its
type, and returns how many it read (`-1` at end of input). A `byte` reads one
non-space character and a `[byte; N]` reads one word.

```xiaoyu
fun main {
  let mut name: [byte; 32];
  let mut age: i32;
  cwrite "name and age: ";
  if cread name age == 2 {
    cwriteln "hello " name ", next year you will be " (age + 1);
  }
}
```

## Compiling and running

```sh
xiaoyu [--lex | --parse | --opt | -S [--llvm-asm] [--no-regalloc]] [-O0 | --passes=a,b] [--target <triple>] [-o <file>] <file.xy>
xiaoyu [--opt | -S [--llvm-asm] [--no-regalloc]] [-O0 | --passes=a,b] [-o <file>] <file.ll>
```

- With no flags, `xiaoyu` checks the program and writes LLVM IR to
  `<file>.ll` in the current directory.
- `-S` goes one step further and writes RISC-V (rv64) assembly to
  `<file>.s`. This uses xiaoyu's own backend, not LLVM's, and the target
  defaults to `riscv64-unknown-linux-gnu`. A `.ll` file can be given
  instead of a `.xy` file to skip the front end.
- `--opt` reads the IR back in, runs xiaoyu's optimisation passes over it
  and writes the result to `<file>.opt.ll`. Works on `.ll` files too.
- `-O0` turns the passes off, for both `--opt` and `-S`.
- `--no-regalloc` (with `-S`) keeps every value on the stack.
- `--passes=a,b` runs only the passes you list, in that order:
  `mem2reg`, `constfold`, `cse`, `dse` and `dce`.
- `--llvm-asm` (with `-S`) also writes LLVM's assembly for the same IR to
  `<file>.llvm.s`.
- `-o <file>` writes the output somewhere else. `-o -` prints it to stdout.
- `--target <triple>` generates IR for another target. The triple, the data
  layout, the width of `isize`/`usize` and struct layouts follow that target.
  The default is the machine running `xiaoyu`. `-S` only accepts riscv64.
- `--lex` stops after lexing and prints the token table.
- `--parse` stops after parsing and prints the token table.
- Errors are printed as `file:line:col: error: message` and the exit status
  is 1. Every error in a stage is reported before stopping.

Running the result:

```sh
xiaoyu program.xy
lli program.ll                       # run the IR directly
clang program.ll -o program          # or build a native executable
./program

xiaoyu -S program.xy                 # program.s
clang --target=riscv64-linux-gnu -static program.s -o program -lm
qemu-riscv64 ./program
```

`-static` puts glibc inside the binary so QEMU doesn't need a riscv64
dynamic loader, and `-lm` links libm for `fmod` (`%` on floats).
On Arch the link line also needs `--sysroot=/usr/riscv64-linux-gnu`.

The generated code calls `printf`, `scanf`, `malloc`, `calloc` and `free`
from the C library (and `fmod` for `%` on floats), so those names cannot be
used for functions.

## Not supported yet

- File I/O, modules other than `io`, and global variables
- Capturing lambdas
- 128-bit integers (`i128` / `u128` suffixes are lexed but rejected)
- A dedicated string type; strings are `ref byte` or `[byte; N]`
- Unicode characters in character literals
