# ADR 018 · Accepted for the Native Generic and Module Core

Extends [ADR 015](015-inference.md), whose one signature for each ordinary function still holds. Rules are in [modules](../language/modules.md).

## Modules

**One directory, one file for each module.** A name is an identifier, so it cannot contain a separator or a dot, and no path is ever assembled from source text beyond `name.ery`. Search paths, packages and versions would add choices that the source does not show.

**Private by default, qualified use.** A reader of a call sees which module it goes to, and adding a function to a module cannot change the meaning of another.

**Acyclic, imported before use.** The language already requires declaration before use, which excludes recursion and lets one pass decide everything. Modules extend the same order. A module is complete when another reads it, so inference stays inside one module and a change to a caller never changes a callee's signature.

**Nominal types carry their module.** A type is identified by its declaration. Structural equality would make two unrelated records interchangeable.

**The driver alone reads files.** The compiler takes sources in memory and parses their import lines itself. The driver asks it for those lines and supplies the files, so there is one reader of the syntax and one reader of the disk. A file that is a link, is spelled differently in the directory or is already another module is refused, so that one program names the same files on every supported host.

## Generic functions

**Opt in.** An unannotated parameter of an ordinary function is decided once for the program, and changing that would change accepted programs. `generic` asks for the other meaning.

**Monomorphization by reading again.** An instance is the source of the generic read with the argument types in place. No second representation of a generic body exists, so there is nothing to keep in step with the language, and every check of an ordinary function applies unchanged. The cost is that an unused generic is not checked and an error in a body is reported with the instance that found it.

**Arguments are decided at the call.** Solving a caller's and a generic's variables together would make acceptance depend on the order of instances. Requiring decided arguments keeps each instance a function of its key.

**A body calls only decided functions.** Otherwise a call inside an instance could decide the type of an earlier function, and which instance happened first would matter.

**An instance precedes its caller.** A reading that meets a call without an instance is undone, the instance is made and the reading starts again. Calls therefore still go to earlier functions only, which is what the validator, the interpreter and the backends rely on. Each instance costs at most one extra reading of its caller.

**Bounded.** At most 1,024 instances and 32 nested. The types a program can spell are finite, so the bound is about work, not termination.

## EryIR 8

Indices are 32 bits, the large tables are sized to the program and each function records its module, whether it is public and whether it is an instance. The validator proves what crosses modules from the program alone: the import table points only backwards, a call of another module's function needs an import and `pub`, and a name of a module is one type, one function or the instances of one generic, which differ in their types. It checks nothing that only the frontend could know, such as whether a signature exposes a private type, which affects no execution.

A backend sees ordinary functions, numbered, with typed parameters. Nothing in EryIR depends on the C backend, so an emitter of machine code would take the same input.

## Storage

The program is one allocation of the size of what was built. The parser grows its tables and the validator sizes its workspaces to the program, so a small file no longer pays for the largest program. Limits bound each table and each function.

## Not decided

Packages and a search path, re-export, unqualified imports, generic types, explicit type arguments, constraints on type parameters, compile-time evaluation and caching instances between builds.
