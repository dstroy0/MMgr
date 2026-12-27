# No C library in src/ {#qa_nolibc}

The check holds the code of `src/` to no symbol of a C library. It builds `src/` with each host
toolchain, and it reads the IR, the objects, the linked image and the disassembly of each build.
`test/` can call the C library as an oracle or to debug, and the check does not read `test/`.

## Run it

```sh
python test/harness.py nolibc                                   # every toolchain, environment and build
python test/harness.py nolibc --toolchain clang --build O2-lto  # one toolchain, one build
python test/harness.py nolibc --environment word16              # one environment
```

The run goes into `build/nolibc-<stamp>/<toolchain>/<environment>/<build>/<variant>/`. The file
`findings.tsv` in each folder lists each symbol that a stage found, the file that names it, the
verdict, and the functions that hold it. The verdict is `own`, `allowed`, or `libc`. The ir stage
reads the functions from the IR, and the object stage reads them from the relocations.

At its end, the run prints each symbol of a C library that it found, by toolchain and build. Each
row gives the stages that name the symbol and the functions that hold it. The rows go into
`summary.tsv` in the run, and the harness prints them again for an earlier run:

```sh
python test/harness.py nolibc --report build/nolibc-<stamp>
```

## What it holds

| Stage   | What it reads                                                                                                                            | What fails it                                                                                                |
| ------- | ---------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------ |
| ir      | The functions that the IR calls. clang and clang-cl give LLVM IR, gcc gives its optimized GIMPLE. msvc gives no IR that a tool can read. | A call to a function that `src/` does not define and that the allowlist does not name.                       |
| object  | Each undefined symbol of each object, from `llvm-nm`, which reads ELF and COFF.                                                          | A symbol that no object of `src/` defines and that the allowlist does not name.                              |
| link    | One image of all the objects, with no default library and no entry point.                                                                | A symbol that stays undefined, a link that fails, or an image that does not read back.                       |
| cycle   | The call graph of the objects, from their relocations, the tables of entries too.                                                        | A definition of the string shim whose code reaches its own name again.                                       |
| code    | Each direct call and jump in the disassembly of each ELF image, from `llvm-objdump`.                                                     | A target that the image does not define, or a name of the C library outside the string shim.                 |
| archive | The link of a freestanding program with `src/` as one `.a`, for each ELF LTO build. The C library is behind the archive.                 | A member of `libc.a` in the link, a link that fails, or a call to a function that the image does not define. |

A name of the C library is one that the string shim defines, or one that `libc.so.6` or `libm.so.6`
of the host exports. An ELF image also fails the link stage where it needs a shared library, or
where it leaves a weak symbol for one.

The code stage reads the instructions themselves, so it holds what the code generator and the linker
wrote. A COFF image keeps no table of its symbols, and so the code stage does not read one.

## The shim macros

A macro has no code until a program uses it. `test/verify/nolibc/shim_program.c` uses each macro of
the three shim headers, one macro in each function. Each image links that file, and each stage reads
it as it reads `src/`. It builds at `-O2`, as `src/` does.

## The string shim

A compiler writes calls to `memset`, `memcpy`, `memmove` and `memcmp` that no source names. It
writes them for a copy of a struct, for the zero members of a literal, and for some loops.
`src/config/mmgr_string_shim.c` defines the four names over `memor`, and the string names that other
code calls. Every image of the check links it. A program with no C library links the target
`mmgr_string_shim_<env>`.

The target is opt in, and `mmgr_<env>` does not link it. A suite that checks MMgr against the C
library keeps the names of the C library.

A call to one of these names links, since `src/` defines it. So the link stage cannot see a
definition that calls itself, and the cycle stage looks for that. No other code of `src/` calls
these names, and the ir, object and code stages hold that too.

## Link MMgr as an archive into a freestanding program

A linker opens a member of an archive only for a name that no object defines yet. So a program that has
the string shim ahead of `libc.a` takes no name of the shim from `libc.a`. With LTO, the shim also needs a place in
the symbol table of the link:

1. Compile `src/` with LTO, and `mmgr_string_shim.c` with no LTO.
2. Write the archive with `llvm-ar` for clang, or with `gcc-ar` for gcc. Each one puts the names of the
   LTO objects into the index of the archive.
3. Put `memcpy` into the symbol table with `-Wl,-u,memcpy`.
4. Link with `-nostdlib`, and put `-lgcc` last where the processor needs the helpers of the compiler.

```sh
clang -O2 -flto=thin -fuse-ld=lld -static -nostdlib -Wl,-u,memcpy program.o libmmgr.a -o program
gcc -O2 -flto -static -nostdlib -Wl,-u,memcpy program.o libmmgr.a -lgcc -o program
```

The code generator writes its call to `memcpy` after LTO chose what to keep. Without step 3, the linker
takes the shim out of the archive only then. The shim calls `memor`, and LTO can put `memor` in line and
drop its functions first. gcc then stops the link with an undefined `mmgr_memor_cpy`.

**lld 20 can link such a program with no error.** It gives the dropped function the address 0, and the
first call to `memcpy` jumps there. With step 3, the linker takes the shim before LTO runs. The whole
shim is one object, so the one name keeps each function that the shim calls.

The CMake target `mmgr_string_shim_<env>` gives `-u memcpy` to each program that links it, on each
system but Windows and macOS. A build with its own link line gives the option itself.

### Prove it on your own image

- Link with `-nostdlib`. One name of the C library then stops the link.
- Where the vendor's toolchain links the C library itself, write a link map with `-Wl,-Map,program.map`.
  No section of the image can come from `libc.a`, `libg.a` or `libm.a`.
- Compile each source with no LTO, and compare its `nm -u` with the names that the C library exports.
- Read the calls in `llvm-objdump -d`. Each one must go to a function of the image, and none to the
  address 0.

ProtoCore links MMgr into its board images as an archive with LTO. It includes `mmgr_string_shim.c` in a
source of its own and marks the names `used` and `externally_visible`, which also puts them into the symbol
table. Its CI reads the link map of each image, and one byte of the C library fails it.

A prebuilt vendor library can call more names than the shim has. The program must define those names itself.

## The build rules that keep the C library out

| Rule                                              | Where                       | Why                                                                                              |
| ------------------------------------------------- | --------------------------- | ------------------------------------------------------------------------------------------------ |
| A module that names no `OPTIMIZE` builds at `-O2` | `mmgr_add_module`           | clang at `-O0` writes the zero fill of each `EMBED_CALL` literal as a call to `memset`           |
| `/GS-` for the frontend of cl                     | `mmgr_flags`                | `/GS` needs the stack cookie and its check from the C runtime                                    |
| `-fno-stack-protector` for gcc and clang          | `mmgr_flags`                | The stack protector calls `__stack_chk_fail` of the C library, and the gcc of Ubuntu turns it on |
| `-mno-outline-atomics` for AArch64                | `mmgr_flags`                | An outline atomic calls libgcc, which calls `__getauxval` of the C library                       |
| No LTO for the string shim                        | `src/config/CMakeLists.txt` | LTO drops a definition that the code generator calls after LTO                                   |
| `-u memcpy` for a program that links the shim     | `src/config/CMakeLists.txt` | LTO drops the functions that the shim calls, where the linker takes the shim after LTO           |

The check compiles each module with the `OPTIMIZE` that its `CMakeLists.txt` names, and `-O2`
where it names none, as the real build does. A build with `MMGR_MODULE_OPTIMIZE` off, as the
coverage build is, takes its own level and links the C library.

A build that does not use the CMake targets of this repository gives these flags itself. With
`-mno-outline-atomics`, an atomic is a load and store loop. A build that names a processor with LSE
atomics, as `-march=armv8.1-a` does, gives the LSE instructions in line.

The IR holds no call of the C library. A call to `memset`, `memcpy`, `memmove` or `memcmp` fails
the ir stage, even where the string shim defines the name. So does a mem intrinsic whose length
the IR computes, and an intrinsic of `<math.h>` that lowers to a call. A mem intrinsic of a
constant length lowers to stores or to a call, as the level decides, and the object stage reads
which.

## The known answers

Each toolchain builds its known answers in each of its builds, ahead of the checks of `src/`. A
toolchain and a build whose known answers come out wrong give no verdict that counts, and the run
fails.

| File                             | What it holds                             | The right answer                                                        |
| -------------------------------- | ----------------------------------------- | ----------------------------------------------------------------------- |
| `test/verify/nolibc/kat_clean.c` | Arithmetic on its arguments alone         | Every stage passes, and the image links                                 |
| `test/verify/nolibc/kat_libc.c`  | A call to `strtol`                        | The ir, object and link stages each name `strtol`                       |
| `test/verify/nolibc/kat_code.c`  | A definition of `strtol` and a call to it | The image links, and the code stage names `strtol`. ELF alone builds it |

`strtol` has no builtin form, and so each compiler writes a call to it at each level. An LTO build
writes no LTO object where its link fails, and so its link alone judges `kat_libc.c`.

The archive stage has a known answer of its own in each build. It links `archive_program.c` a second
time with no string shim, and that link must open a member of `libc.a`.

## LTO

An LTO build moves the code generator to the link. There, it can lower a copy across two sources
to a call of the C library. No object of one source shows that call. So an LTO build reads what
the link-time code generator gives:

| Toolchain       | IR                                                                                 | Object                                      |
| --------------- | ---------------------------------------------------------------------------------- | ------------------------------------------- |
| clang, clang-cl | The bitcode before code generation, from `/lldsavetemps`, or `--save-temps` on ELF | The object of the LTO, from the same option |
| gcc             | The GIMPLE of the ltrans unit, from `-fdump-tree-optimized`                        | The ltrans object, from `-save-temps`       |
| msvc            | None: `/GL` writes no form that a tool can read                                    | None: the link alone judges it              |

The link of an LTO build exports each external symbol that `src/` defines. An LTO link removes a
function that nothing calls, and an image with no function holds no symbol of a C library. So an
image that exports less than its definition file names fails the link stage. An ELF image takes a
list of dynamic symbols in place of the definition file.

## The matrix

| Axis        | Values                                                                                                              |
| ----------- | ------------------------------------------------------------------------------------------------------------------- |
| Toolchain   | On Windows: clang, gcc, clang-cl, msvc. On Linux: clang, gcc, gcc-aarch64                                           |
| Environment | host, word32, word16, idx16, from `MMGR_ENVIRONMENTS` in the top `CMakeLists.txt`                                   |
| Build       | Three optimization levels and two LTO builds for each toolchain, and ThinLTO for clang on Linux                     |
| Variant     | `off`, the default build. `on`, with `MMGR_ENABLE_EXTRAM` and `MMGR_ENABLE_DMA` set, and a ring with two lock words |

The `checks` environment is not in the matrix. It puts `test/support/mmgr_host_traps.h` into
`src/`, and that header calls `fprintf` and `abort` to report a failed expectation.

The `off` variant links one image for each forma of `impensa_ancorae_acus`, because a build
chooses one forma source of five.

## The allowlist

Each toolchain has one allowlist, `test/verify/nolibc/<toolchain>.tsv`. A row has a symbol, a
kind and a reason. Two spaces or a tab separate the cells.

| Kind    | What it is                                                                    | What the link does                          |
| ------- | ----------------------------------------------------------------------------- | ------------------------------------------- |
| host    | A function that the program defines, as `embed_turnstile.h` says              | A stub defines it                           |
| marker  | Data that the program defines, as `_fltused` for the MSVC ABI                 | A stub defines it                           |
| runtime | A helper of the compiler's own runtime library, as `___chkstk_ms` of libgcc   | The row of the toolchain links that library |
| linker  | A symbol that the linker defines, as `__ImageBase` or `_GLOBAL_OFFSET_TABLE_` | Nothing                                     |

No row names a function of the C library. A row of that kind removes the check that the row is
for.

## Add a toolchain

1. Put the compiler, a linker, `llvm-nm`, `llvm-objdump` and `llvm-readobj` on the `PATH`. On Linux, the check
   also looks in `/usr/lib/llvm-<N>/bin`.
2. Add a `Toolchain` row to `ELF_TOOLCHAINS` or `COFF_TOOLCHAINS` in `test/verify/nolibc.py`.
3. Add `test/verify/nolibc/<name>.tsv`. Copy the host rows of a toolchain with the same ABI.
4. Run `python test/harness.py nolibc --toolchain <name>`.
5. Read each `libc` verdict. Fix the source, or add a row where the symbol is of a kind above.

A row has these fields:

| Field     | What it holds                                                                               |
| --------- | ------------------------------------------------------------------------------------------- |
| `name`    | The name of the row, and the name of its allowlist                                          |
| `cc`      | The compiler to call                                                                        |
| `style`   | `gnu` for the flags of gcc and clang, `msvc` for the flags of cl and clang-cl               |
| `ir`      | `llvm`, `gimple`, or `None` where the toolchain gives no IR that a tool can read            |
| `builds`  | Each `Build`: a label, the compile flags, and for an LTO build the flags that the link adds |
| `flags`   | The flags of each compile                                                                   |
| `linker`  | The argv that links a DLL or an ELF image with no default library and no entry point        |
| `runtime` | The libraries of the compiler's runtime, after the objects                                  |

This row adds a clang that targets the GNU ABI of MinGW. It links with lld, and it reads its IR
as the clang row does. `--entry=` with no name gives the image no entry point. `--Xlink` gives
`/lldsavetemps` to the COFF linker, which keeps the bitcode and the object of the LTO:

```python
Toolchain("clang-mingw", "clang", "gnu", "llvm",
          [Build("O2", ["-O2", "--target=x86_64-w64-mingw32"]),
           Build("O2-lto", ["-O2", "-flto", "--target=x86_64-w64-mingw32"],
                 ["-flto", "-Wl,--Xlink=/lldsavetemps"])],
          [], ["clang", "--target=x86_64-w64-mingw32", "-fuse-ld=lld", "-shared", "-nostdlib",
               "-Wl,--no-undefined", "-Wl,--entry="], []),
```

Its allowlist is a copy of `gcc.tsv`, since the two share the ABI.
