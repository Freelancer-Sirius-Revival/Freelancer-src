# Cross-DLL interfaces and calling conventions

This page states the rules for interfaces that one module calls in another, and how to work out
the argument count and calling convention of such a call in the original. It is for
contributors who declare or convert these interfaces.

The Freelancer client uses about 30 modules. They call each other through DACOM interfaces,
which use virtual function tables like COM. Check the declarations in
`src/include/` for method names, argument counts, calling conventions and vtable ownership.

Use the [module address ranges](dll_inventory.md#address-ranges-of-the-original-modules) to
identify which original DLL contains a function.

## Shared interface declarations

- Declare each shared type once in `src/include/<Module>/`. All projects use that include path
  through `Directory.Build.props`. See `src/include/DACOM/DACOM.h` and `src/include/ReadFile/ReadFile.h`.
  Include the same header on both sides of the call. A duplicate declaration with a different
  method order can dispatch to the wrong function.
- Preserve the order of the virtual methods. Keep `SlotNN` until you can identify a method.
  Follow the [comment conventions](code_style.md#comments) for original function addresses.
- Replace numeric slot calls such as `Vtable[5]` with named methods. Convert the whole interface
  together so that any remaining raw callers agree with the declaration.
- Export only the interfaces, descriptor structures and IIDs that other modules need. Keep
  private types in the module's source directory.
- Functions without state need no component. Export them and link the import library, as
  `src/include/X86Math/X86Math.h` does.
- DACOM interface methods use `DACOM_API` (`__stdcall`). Do not add a virtual destructor.
  Use current types such as `std::string` and `wchar_t`, so the [exported names](dll_inventory.md#plugins-and-mods-built-for-the-original)
  can differ from VC6's.

## Interface IDs and factory names

Use the constants from `src/include/DACOM/IIDs.h`, which `DACOM.h` includes, as in
`Object->QueryInterface(IID_IFileSystem, &Out)`. A constant's name is its string with `IID_` in
place of the `1.11_` prefix.

Add a new IID only with the exact string that the original uses (in `.rdata`, or pushed before `QueryInterface`), because a wrong string compiles and makes `QueryInterface` fail at runtime.

In comments an IID is written as a string.

Factory registration names (`"VMeshLibrary"`, `"DirectX9"`) are a different set of strings. They are not collected in one header; `src/include/Render/FactoryNames.h` (`Render::Factory`) holds only ximage's `"BigImage"`.

## Argument counts and calling conventions

Check the original caller and callee together. Different slots on one interface can use different calling conventions.

- **`RET imm16` gives the number of bytes the callee pops.** `__thiscall` (object in `ECX`) also pops its arguments in the callee. The number of arguments is `imm/4` with `__thiscall` and `imm/4 - 1` when the object is an explicit argument on the stack. Check the call site to see how the caller passes the object.
- **A balanced stack does not prove that a call is right.** `__stdcall(a, b)` and `__thiscall(a, b)` pop the same 8 bytes, because the receiver in `ECX` does not count. If the original reloads `ECX` right before `CALL [vtable+N]` and reads it nowhere else, the call is `__thiscall`. MSVC makes an indirect `__thiscall` call through a virtual function declared `__thiscall`, not through a function pointer. Helpers written in assembly are not needed.
- **A slot declared `DACOM_API` instead of `__thiscall`** makes callers push `this` on the stack on top of the arguments, four bytes of extra stack per call. Nothing reports it as long as both sides are `void*`.
- **Check the declared type.** A local called `Engine` may hold an `IScriptEngine`, not an `IEngine`. In a mass conversion, check the declared type and the argument count of every call.
- **Null checks on a slot stay raw.** `Vtable[N] == nullptr` tests whether the slot is set, which a typed call cannot express.
- **Which class a sub-object belongs to** follows from the constructor of the enclosing class (`LEA ECX,[this+N]; CALL <ctor>`) and from the RTTI COL at `vftable[-4]`. The address of a method does not show the class, because `/OPT:ICF` merges identical bodies of different classes.
- **Output parameters and the hidden return pointer** change the argument count. A returned structure adds a hidden argument. A handle passed "by address" (`DestroyVB`) must not be replaced by a value.
- **`ADD ECX,4` is the address of a sub-object, not a field load.** Do not confuse `LEA` or `ADD` with `MOV` when you work out a nested object.
