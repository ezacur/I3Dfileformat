# I3D file format — specification, draft v0

| field | value |
|---|---|
| **Status** | draft, 2026-10-14 (changes: [below](#changes)) |
| **Scope** | ONE image stack per file (one `@I3D`). A container for several stacks, `.mi3d`, is in [section 14](#14-the-container-mi3d-decided-2026-10-24). |
| **Producer** | MATLAB (`write_I3D`, fed by `DICOMstackCollect` or any `@I3D`) |
| **Consumers** | the C++ library, wrapped for Python and JS |

```
I = readI3D('serie.i3d');   I.X;   I.data;   I.thumbnail -> null
```

Implemented and tested (tests/, [section 12](#12-tests)):

| language | files |
|---|---|
| C++ | `cpp/i3d.hpp` + `i3d.cpp` (the reader), `i3d_write.cpp` (THE writer of the canonical form), `i3d_c.h` (C API, the stable boundary for the wrappers): `build/i3d.dll`; `mi3d.hpp` + `mi3d.cpp` (the container: write, append, remove, compact) and `mi3d_c.h`: `build/mi3d.dll`; `i3d_edit.hpp` + `i3d_edit.cpp` (the header edited without touching data: each `info.*` to the visible or the hidden part, or out, by a profile; `i3d_anonymize` / `mi3d_anonymize`); `i3dinfo.exe`, `i3dtool.exe` |
| MATLAB | no MEX, no thunk: `matlab/` holds `i3d.dll` and `mi3d.dll` and their prototypes `i3d_proto.m` and `mi3d_proto.m`; `write_I3D.m`, `read_I3D.m`, `write_MI3D.m` and `read_MI3D.m` load them themselves with `loadlibrary` (once) and call them with `calllib`. `buildI3Dlibrary.m` unloads both, rebuilds them (`cpp\build.bat`) and puts the new ones there |
| Python | `tests/read_i3d.py` (an independent REFERENCE reader) and `tests/i3d_ctypes.py` (a thin ctypes wrapper of the DLL) |
| C# | `csharp/I3D`: `I3DFile` over `i3d.dll` and `MI3DFile` over `mi3d.dll` (a member read in place with `I3DFile.OpenWindow`), P/Invoke, .NET 8; tests in `csharp/I3D.Tests` |
| explorer | `csharp/I3DExplorer`: a Windows viewer of `.i3d` / `.mi3d` over `I3DFile` / `MI3DFile`: a table of the studies, the tree and an unused tree, slice and time, window/level with presets, a 3-D navigator of the stacks' boxes in patient space coloured by plane (AX COR SAG sa hla vla lvot) with a mannequin, info split into the visible and the hidden `info.*`, floating thumbnails, reference lines and a linked cursor |
| Windows Explorer | `preview/I3DShell.dll`: the thumbnails (`IThumbnailProvider`) and the preview pane (`IPreviewHandler`: a mosaic of the members, the slice with slice and time bars and window/level, the visible `info.*` and, on request, the hidden ones) of `.i3d` and `.mi3d`, read from the stream Windows gives through an `i3d::Source`; registered per user |
| ParaView | `paraview/I3DReader.py`: a reader plugin over `i3d.dll` / `mi3d.dll` (ctypes): `.i3d` as `vtkImageData` (uniform grids, orthogonal transform, to 1/1000 of the spacing) or `vtkStructuredGrid` (exact), `T` as time steps, `info.*` as field data; `.mi3d` as a multiblock, one block per member |
| anonymizer | `csharp/I3DAnonymizer`: the attributes of a set of `.i3d` / `.mi3d` in a table, each to the visible part, the hidden part or out (a profile, `profiles/dicom_e11.profile` the DICOM PS3.15 E.1-1 one), with a window or in batches |
| command line | `i3dinfo.exe`; `i3dtool.exe` (pack, append, remove, compact, extract, dump, verify, rewrite, anonymize, audit); `convert_to_MI3D.exe` (`matlab/build_convert.m`, MATLAB Compiler): a folder of DICOM to one `.mi3d` per patient and study |
| bundled | verbatim, in `third_party/`: zlib 1.3.2, CharLS 2.4.5, lodepng 20261006, a subset of DCMTK 3.7.0 (each with its `ORIGIN.txt`) |

Items marked **[OPEN]** are not decided yet; they are all listed in [section 11](#11-open-items-in-one-place).

**What each reader needs** (2026-11-30, the audit DF130): the C++ core (`i3d.dll`, `i3dtool`, `i3dinfo`) carries everything inside (zlib, CharLS, lodepng, DCMTK). MATLAB, C# and ParaView read through `i3d.dll` / `mi3d.dll`. The Python reference reader `tests/read_i3d.py` needs numpy for everything, zlib (standard library) for `<zlib>` and the hidden parts, **imagecodecs** for `<jpegls>` (the canonical form of 8/16-bit integers and logical) and for the PNG thumbnail — which is decoded only if imagecodecs is there: a file without it still reads, without its thumbnail (`I['thumbnail_error']`) —, and pydicom for `<dicom>`. A reader with only the standard library and numpy reads the `<zlib>` blocks (unshuffling a `shuffle` one is a reshape and a transpose) but not the integers of 8 and 16 bits in canonical form.
**MEASURED** means there is a test or bench in this repository that shows it.

---

## 1. File layout

```
+------------------------------+
| header: ASCII text, lines    |   human readable, editable by hand
| ...                          |
| ---                          |   terminator line
+------------------------------+
| binary section               |   raw bytes, addressed by offsets
+------------------------------+
```

- Extension: `.i3d`
- The first line is the magic **`I3D01`**: `I3D` and the version `01`, with no space and no point (decided 2026-11-30, the audit DF102), optionally followed by whitespace and a comment:
  ```
  I3D01  # DICOMstackCollect, series 12 'cine 4ch'
  ```
  Readers ALSO accept the magic of before, a bare `I3D` (2026-11-03 to 2026-11-30), with the same meaning: an `I3D` file is an `I3D01` file without the additions of 2026-11-30 (`crc0`, `shuffle`, `logical`, `<folded>`), which it does not use. Anything else after `I3D` is `badMagic`: `I3D 0.1`, `I3D02`, `I3D 2`, `I3Dx`. The format grows by keys that old readers ignore ([section 2](#2-header-grammar)); a change that has to be incompatible gets another version (`I3D02`), and today's readers refuse it instead of misreading it. A reader older than 2026-11-30 refuses `I3D01` (`badMagic`): the files written since then need the readers of 2026-11-30.
- The file STARTS with exactly those bytes, `I3D01` (or `I3D`) followed by a space, a tab, CR or LF (or `I3Db01` / `I3Db`, [1.1](#11-the-hidden-variant-i3db)): nothing before them, not a space, not a BOM (decided 2026-10-23). The first bytes are the signature an application recognises the format by; a file that hides them behind a space would not be recognised. ` I3D` is `badMagic`. Whoever identifies the format by its bytes looks at the first 3, `I3D`, and the 4th: `0` (`I3D01`), `b` (I3Db), or a blank (the `I3D` of before).
- The header ends at the first line that is exactly `---` (three hyphens, nothing else but an optional CR). The binary section starts at the byte that follows that line's LF. A file whose values are all literals or external references may have an empty binary section.
- **ALL OFFSETS ARE RELATIVE TO THE START OF THE BINARY SECTION**, not to the start of the file. This is what lets the header be edited by hand (fix a string, add a comment) without breaking a single offset — and what makes the hidden variant ([1.1](#11-the-hidden-variant-i3db)) a rewrite of the start of the file only: "only the start" means that **the bytes of the binary section do not change** — the same bytes, at the same offsets from the start of the binary section. They still have to be COPIED to the new file when the header changes length (a file is not an array that can grow at the front), so a rewrite of a 1 GB file writes 1 GB; what is saved is decoding and encoding, not input/output (2026-11-30, the audit DF103). MEASURED: a file with a hand-added comment line reads exactly as the original.
- Line endings: LF. Readers must also accept CRLF.
- **Character set: UTF-8**, without BOM (decided 2026-10-13). Keys, encodings, types and numbers are ASCII; strings (values, paths, comments) may carry any character except control characters — DICOM text such as `"Muñoz^José"` or `"Resonancia cardíaca"` is written as it is. A header that is not valid UTF-8 (a Latin-1 file written by hand, stray bytes) is `badHeader`, and so is a control character anywhere in it (U+0000–U+001F but the tab, and U+007F; the CR of a CRLF is a line ending), since 2026-11-30 (the audit FM117: the C++ reader accepted a NUL inside a string, and `i3d_info_text` returned it cut). **A header edited by hand must be saved as UTF-8** (GUIDE.md says how). MEASURED end to end: a Latin-1 DICOM series (`ISO_IR 100`) in a folder `año` → `write_I3D` (plain and hidden, Lazy) → `read_I3D` gives back exactly what `dicominfo` gave, and the Python and C++ readers agree.

### 1.1 The hidden variant (I3Db)

To keep the header from the casual reader, a file may store it COMPRESSED and OBFUSCATED instead of in plain text. **It is NOT protection**: everything needed to read it is in this section. It only raises the bar above a text editor. The pixels are untouched.

```
+--------------------------------------------------+
| "I3Db01"               6 bytes                   |  magic (the text form
| L                      uint64 little-endian      |  starts "I3D01"): the 4th
| hidden header          L bytes                   |  byte tells them apart
+--------------------------------------------------+
| binary section         byte for byte the same    |
+--------------------------------------------------+
```

- The hidden header is the plain-text header (its UTF-8 bytes, from its `I3D` line to the line before `---`, lines ending in LF), compressed as one zlib stream (RFC 1950) `z` of EXACTLY L bytes (no bytes after the end of the stream); the stream REVERSED, `r(i) = z(L-1-i)`; and then, byte by byte,
  ```
  k(i)      = ( ( i * 0x5C2D8F1B + 0x49334462 ) mod 2^32  >>  8 )  AND 0xFF      0x49334462 = "I3Db"
  hidden(i) = ( NOT r(i) ) XOR k(i)            i = 0 .. L-1
  ```
  (32-bit unsigned arithmetic; NOT is the bit flip of the byte.) A reader undoes it — `r(i) = NOT( hidden(i) XOR k(i) )`, `z` is `r` reversed —, inflates, and parses the text exactly as [section 2](#2-header-grammar) says. The `<hidden>` block of [1.2](#12-a-hidden-part-of-the-header-folded-decided-2026-10-23) is obfuscated the same way with constants of its own. (Until 2026-10-24: no reversal, and the multiplier 2654435761 — Knuth's, known at sight in a disassembly.)
- The magic is `I3Db01` since 2026-11-30 (the audit DF102), and the binary section starts at byte `14 + L`. A reader also accepts the `I3Db` of before: `"I3Db" | L | hidden`, binary at `12 + L`. (An `I3Db` of before whose L begins with the bytes `30 31`, `'0' '1'`, looks like an `I3Db01`: a reader that cannot read it as `I3Db01` tries it as the `I3Db` of before.) The hidden text starts with its `I3D01` line (or `I3D`).
- The inflated size is NOT stored: the zlib stream knows where it ends, and its Adler-32 checks what it inflates to. A reader inflates in chunks, and refuses an absurd size: the C++ core and the Python reference refuse L or an inflated header over **16 MiB** (16 777 216 bytes; `badHeader`, "inflates to more than 16 MiB"), and anything that inflates to more than 1032 times L (what deflate can reach). WHY 16 MiB (decided 2026-12-01, the audit DF109): deflate reaches about 1030:1, so without a limit a file of a few kB is a header of many MB, and opening it costs about **4 MB of memory per MB inflated** (MEASURED: 128 MB inflated, 544 MB at the peak); with 16 MiB that is about 70 MB at most, from any file. A real header, with its per-plane lists, is a few MB. (Before: 64 MiB since 2026-11-30, the audit FM109, FM125; 1 GiB before that, with which a valid file of 1 MB made the reader use 4.5 GB to open it.) The inflated size is still not stored: the limit makes N unnecessary.
- The binary section starts right after the hidden header, at byte `14 + L` (`12 + L` in an `I3Db` of before). Offsets stay relative to it, so hiding or showing a header rewrites only the start of the file. MEASURED: `i3d_rewrite(hidden, f, 0)` and `i3d_rewrite(text, f, 1)` give, byte for byte, what the writer gives in each form (`tests/check_roundtrip.m`).

### 1.2 A hidden PART of the header: `<folded>` (decided 2026-10-23)

Some entries can be kept out of the readable header while the rest stays in plain text, editable by hand. `write_I3D` does it BY DEFAULT: everything needed to read data stays visible, and of the `info.*` only some ([section 9](#9-the-canonical-form-what-a-writer-must-produce), example in [section 10](#10-a-complete-example)). Like I3Db, **it is NOT protection, and NOT anonymization**: the folded part is not visible at a glance, and that is all — anyone who reads this section gets it back in a fraction of a millisecond, and `i3dtool dump` prints it. To take identifiers out of a file, remove them (an anonymization profile with `remove`, `i3dtool anonymize`).

**The name: `<folded>`** (decided 2026-11-30, the audit DF107: `hidden` made people believe it protected something). The descriptor of the key `header` is `<folded @a:b>`; **`<hidden @a:b>`, the name of before, still reads exactly the same**, and a writer writes `<folded>`. Below, "the `<hidden>` block" and "the `<folded>` block" are the same thing. (The constants of the obfuscation keep their names, `"hidd"`: changing them would make the files of before unreadable.)

```
I3D  # write_I3D 2026-10-23
X[512] = 0.0 : 0.8984 : 459.0824
...
header = <hidden @3935131:3936020>  # the rest of the header
---
binary section: ... the <hidden> block, 890 bytes ...
```

- The key `header` takes the descriptor `<folded @where>` (or `<hidden @where>`) and nothing else: no type, no `{shape}`, no path, no `shuffle`. `crc` is optional (the CRC-32 of the inflated bytes), and so is `crc0` (of its bytes in the file, [section 4](#4-descriptors)); `write_I3D` writes neither.
- Its bytes are encoded in the spirit of the hidden header of I3Db ([1.1](#11-the-hidden-variant-i3db)), but with a step more and constants of its own (decided 2026-10-24): one zlib stream `z` of the text, of L bytes; the stream REVERSED, `r(i) = z(L-1-i)`; and then, with i counted from the first byte of the block,
  ```
  k(i)      = ( ( i * 0x7A3F5C29 + 0x68696464 ) mod 2^32  >>  8 )  AND 0xFF      0x68696464 = "hidd"
  hidden(i) = ( NOT r(i) ) XOR k(i)
  ```
  A reader undoes it: `r(i) = NOT( hidden(i) XOR k(i) )`, `z` is `r` reversed, and inflates. WHY THE REVERSAL: the fixed start of a zlib stream (`78 DA`) is no longer the start of every block, and it lands at a different i — so a different k — in each file, since blocks differ in length. (I3Db: the same procedure with `0x5C2D8F1B` and `0x49334462` = `"I3Db"`: the two do not share the sequence k.) The stream takes exactly the bytes of the block.
- The text is header lines, UTF-8, LF: entries, their continuation lines and comments. It has no `I3D` line and no `---`, and it cannot hold another `header` entry (one level). Its length L and what it inflates to have the limits of [1.1](#11-the-hidden-variant-i3db): **16 MiB** (since 2026-12-01, the audit DF109).
- A reader reads those lines **as if they were written in the place of the `header` entry**. The rules of the header apply to all the lines together: a key repeated between the visible and the hidden part is `badHeader`, and so on. The hidden lines may hold anything, `data` included: offsets stay relative to the binary section.
- The block can be anywhere in the binary section. The canonical form puts it FIRST (`@0:n-1`), followed by a gap of 0 to 31 bytes (zeros) before the next block. WHY THE GAP: if the hidden lines hold offsets of the blocks after it (data), those offsets depend on the size of the block, which depends on them; the writer estimates the start D of the next block, encodes, and accepts when the block fits (n ≤ D) leaving less than 32 bytes, otherwise it estimates again from n. Bytes of the binary section that no descriptor points to are ignored by a reader, as those of a block dropped by hand ([5.1](#51-data-is-assigned-in-blocks)).
- It combines with I3Db. **What a reader shows as the header (`i3d_header`, `i3dinfo --header`, `i3d_rewrite(f, g, 0)`) is the header AS WRITTEN, with the `header = <hidden ...>` line, not its content.** So someone who can dump an I3Db file still does not see the hidden part. A reader's entries (`i3d_entry`) do include the hidden ones: it needs them.
- `<folded>` or `<hidden>` anywhere else (a data block, the thumbnail) is `badDescriptor`.
- A reader older than this section does not know the key `header` and ignores it ([2](#2-header-grammar)): it loses the hidden lines — a coverage error if they held data, silence if they held `info.*`. There are no such readers outside this repository.

MEASURED: `tests/check_invalid.py` (hidden part in text and in I3Db, first or last in the binary, with and without crc; and bad crc, two `header` entries, `header` inside `<hidden>`, `header( )`, another encoding, a type, past the end, a byte too many, `<hidden>` as data; the dump), `tests/check_roundtrip.m` (`'Visible',{}` on every case: all `info.*` hidden, three readers, `showI3Dfile` byte for byte).

---

## 2. Header grammar

**Four kinds of brackets, one meaning each:**

| bracket | meaning | example |
|---|---|---|
| `[ ... ]` | FOR HUMANS. An annotation; the reader skips it. | `X[255]` |
| `( ... )` | WHERE: which part of an array the entry assigns. | `data(:,:,1:10,1)` |
| `< ... >` | HOW: how to obtain the bytes (a descriptor, [4](#4-descriptors)). | `<zlib int16 @0:1830219>` |
| `{ ... }` | SHAPE of an array, inside a descriptor ([4](#4-descriptors)). | `<png uint8 {128 97 1 25} @...>` |

```
line        := blank | comment | entry | continuation
comment     := '#' anything-to-end-of-line
entry       := key [ '[' anything ']' ] [ '(' sub { ',' sub } ')' ] '=' value
sub         := ':' | n | a ':' b | a ':' | ':' b        (n a b: decimal digits only, >= 1)
continuation:= one or more spaces/tabs, then more of the PREVIOUS entry's value
```

- `#` starts a comment anywhere outside a quoted string. Comments are never normative: a reader ignores them. The writer puts them at the END of the line they are about (the rotation the matrix represents, the size of data, the steps of a non-uniform grid, ...).
- Blank lines are ignored.
- key: `[A-Za-z0-9_.]+`, case-sensitive; or a variable, `$[A-Za-z0-9_]+$` (below). **At most 1024 characters**, and a header has at most 2^22 entries (decided 2026-11-30, the audit FM110, FM122: a reader checks each key against the others and an anonymization profile applies its `/regex/` to the keys; with no limit, a file of 200 kB took 27 s to open). More is `badHeader`.
- **AN UNKNOWN KEY IS IGNORED** by a reader (so that a later version can add keys without breaking v0 readers). Decided 2026-12-01 (the audit DF104): it stays so, and there is NO mechanism of "critical" keys — a key that changed the meaning of data would be ignored by an older reader; so the keys added since are optional and change nothing of what a reader returns (`registration.*`, [3.3](#33-registration-decided-2026-12-01)).
- `[ ... ]` after a key is an annotation, like a comment glued to the key. The writer puts the number of elements of every grid there — `X[255]` — so that the size is visible at a glance. It is NOT NORMATIVE: the reader skips it, and the size is the value's own count. A `[n]` left stale by a hand edit lies to the human reader and nobody notices; the writer always regenerates it.
- `( subs )` after a key MEANS ASSIGNMENT OF THAT PART OF THE ARRAY, as `key(subs) = value` in MATLAB:
  ```
  data(:,:,1:10,1) = <zlib ...>     assigns planes 1..10 of instant 1
  ```
  `:` is "the whole dimension"; its extent is defined elsewhere (for data, by the grids). Open ranges `a:` and `:b` run to the last / from the first. No steps and no `end`. Missing subscripts follow [5.2](#52-subscripts-of-a-block) for data; for any other key, an entry without `( )` assigns the whole value (and grids take no `( )`).
  A subscript is never empty: `data()` and `data(:,:,1,)` are `badSubscript` (an empty one is not `:`), and so is a sign (`1:-1`, `+2`).
  In v0, `( )` is defined for `data` only. On another key that v0 KNOWS (`X Y Z T transform fill thumbnail`, `registration.target`, `registration.transformation`, `info.*`, `$VAR$`) it is `badHeader`. On an UNKNOWN key it is ignored, like the key itself (decided 2026-10-23): so a v0 reader opens a file of a later version that adds arrays assigned in blocks — `labels(:,:,:,1) = <...>`, [section 8](#8-what-of-i3d-is-not-in-v0). MEASURED (`tests/check_invalid.py`).
- An array may be assigned in several entries (data usually is); the entries must cover it **EXACTLY ONCE**: an element assigned twice, or never, makes the file invalid. There is no "last one wins". A key without `( )` appears once.
- **VARIABLES.** An entry whose key is `$NAME$` defines a variable; its value is a quoted string. Inside a `"path"` of a descriptor, and inside every string of an `info.*` (decided 2026-11-05), `$NAME$` is replaced by it:
  ```
  $DICOMDIR$ = "D:/DICOMS/MR 001/DICOM/000062D6"
  data(:,:,1) = <dicom uint16 "$DICOMDIR$/AA77D253/00000001">
  ```
  A reader MUST let the caller give variables at open time that OVERRIDE the file's (C: `i3d_open_vars`; MATLAB: `read_I3D(f,'Variables',{'DICOMDIR',p})`): the referenced files can move without editing the `.i3d`. MEASURED. An undefined variable is an error when the block that uses it is requested.
  **A literal `$` in a path is written `$$`** (decided 2026-10-23): `\\srv\C$\x.dcm` is `"//srv/C$$/x.dcm"`. A `$` with no partner is `badVariable`. The VALUE of a variable is inserted as it is — a `$` in it is literal, and it is not searched for variables again — so `$DICOMDIR$ = "//srv/C$"` needs no escape. `write_I3D` escapes the paths it writes. MEASURED (`tests/check_dicom_fixtures.py`).
  **Writing the `$` of an `info.*` text** (decided 2026-12-01, the audit DF120): `i3d_add_info_text` / `i3d_add_info_rows_text` (and their `mi3d_` twins, the C# `Quote`) take the text AS IT IS and double every `$` themselves: `US$ 5` is written `"US$$ 5"` and read `US$ 5` (until then the caller had to double it, and a `$` left single was written without error and read as an error). A text that DOES carry variables — `$DICOMDIR$/a.dcm` — goes through `i3d_add_info_template` / `i3d_add_info_rows_template`, written untouched: every `$` there must be `$$` or open a closed `$NAME$` (letters, digits, `_`), otherwise `badInput` and nothing is written. `write_I3D` uses the template only for `info.planes.Filename`.
- Key order is free for a READER, which resolves dependencies itself (X Y Z T before data). A WRITER uses the canonical order ([section 9](#9-the-canonical-form-what-a-writer-must-produce)).
- A value is either a LITERAL or a DESCRIPTOR `<...>` ([section 4](#4-descriptors)). Any key may take a descriptor; the v0 readers read descriptors in data and the thumbnail only.

### Literals

| kind | form | example |
|---|---|---|
| number | a decimal literal, as accepted by C `strtod` (no hex floats) | `2.0`, `-180.1`, `0.703125`, `1e-07`, `inf`, `-inf`, `nan`; integers `384` |
| list | numbers separated by whitespace | `0.0 8.0 16.0 24.000000000000004` |
| range | `start : step : end` | `0.0 : 1.40625 : 357.1875` |
| string | double-quoted, escapes `\"` and `\\` (any other `\` is literal); any UTF-8 character except control characters | `"cine 4ch"`, `"Muñoz^José"` |
| string list | strings separated by whitespace (continuation lines allowed) | `"1.3.12.2...16" "1.3.12.2...14"` |
| word | a bare token, no spaces | `int16`, `zlib` |

### Floating values: shortest round-trip form

**Floating values are written in their SHORTEST ROUND-TRIP FORM**: the shortest decimal string that parses back to the same IEEE double (what Python `repr`, JS `Number.toString` and C++17 `std::to_chars` produce), with ONE cosmetic rule on top:

- an integer-valued double gets `.0`: `0.0` `2.0` `-180.0` `357.0`
- zero included: +0 is `0.0`, and −0 is `-0.0` (a different double; the sign bit is kept)
- a form that already carries an exponent, `inf` or `nan` is left alone: `1e+20`, `inf`, `nan`

So: `0.0`, `2.0`, `0.1`, `0.703125`, `0.7071067811865476` — never `2.000000000000000`, and never a bare `2` or `0` for a double. MEASURED (`tests/check_num2str.m`): 240 003 values written by MATLAB, all exact and all shortest according to Python. A NaN loses sign and payload in text (**[OPEN]** 11).

**INTEGER quantities** — counts, sizes, subscripts, byte offsets and lengths, and any value of an integer-typed array (`fill` for int16 data, say) — are integers and are written without `.0`: `X[255]`, `@0:1830219`, `data(:,:,1:10,1)`, `fill = 0`. So the `.0` doubles as a type hint for whoever reads the header: `0` is an integer zero, `0.0` a floating one. A reader accepts `2` where a double is expected.

Readers MUST parse with a correctly rounded conversion (`strtod` / `std::from_chars` / Python `float` / JS `Number` all are; the C++ core uses `std::from_chars`). This is what makes the text both readable and exact.

**The numbers of an `info.*`** follow the same rule by what they ARE (decided 2026-11-30, the audit MI122): an attribute that DICOM defines as an integer (VR IS, US, SS, UL, SL, SV, UV: `SeriesNumber`, `InstanceNumber`, `AcquisitionNumber`, `EchoNumbers`, `Rows`, `Columns`...) is written without `.0`, `info.SeriesNumber = 7`; a real one (DS, FL, FD: `TriggerTime`, `SliceThickness`, `RepetitionTime`, `PixelSpacing`...) always with `.0`, even when round, `info.TriggerTime = 40.0`; one with no VR (a private attribute without a dictionary, a value of the writer's own) as a real. The same in an `info.X` and in the rows of `info.series.*` / `info.planes.*` ([section 7](#7-thumbnail-and-info)). The writer's C API says it per call: `i3d_add_info_numbers` / `i3d_add_info_rows_numbers` write reals, `i3d_add_info_integers` / `i3d_add_info_rows_integers` integers (and reals, all of the list, if one value is not an integer). Readers do not change: `7` reads where a double is expected.

### The header checksum: `headercrc` (decided 2026-11-30)

The data blocks and the thumbnail carry their crc, and the I3Db header and a `<folded>` part are inside a zlib stream (its Adler-32 sees any change), but the text of the header — grids, `transform`, the visible `info.*` — had no check: one bit changed in a digit gave another valid number, and the file read with another geometry (the audit FM115: 10.9 % of the one-bit changes of a header). So the header carries its checksum (Ernesto's decision), on the LAST line before `---`:

```
headercrc = 1f0c9a7e
```

- **What it covers**: the lines of the header after the magic line, NORMALIZED: without a trailing CR, without comments (a `#` outside quotes, as readers split them), and without ANY whitespace outside a quoted string (spaces, tabs); the lines left empty do not count, nor the `headercrc` line itself; the others joined with LF, in UTF-8. What is inside quotes is not touched (a blank in `"Muñoz José"` is data). So `X[10] = 0 : 1 : 9` and `X[10]=0:1:9` give the same crc; adding a comment or a blank line, re-indenting, or saving with CRLF does not change it; changing a value does. The crc is CRC-32 (the one of the blocks, section 4), 8 lower-case hexadecimal digits (a reader accepts upper case).
- **Writers** write it always, and compute it again whenever they rewrite a header: `i3d_write` / `write_I3D`, `i3d_rewrite`, anonymize and edit, `mi3d_*`, the MI3D Editor, `i3dtool`. In an I3Db it is a line of the unfolded header (which zlib already protects); a `<folded>` part is not covered by it (zlib is), its `header = <folded @a:b ...>` line is. A `.mi3d` carries one in the header of the container, with the same rule, after its reserve line ([14.1](#141-layout-and-header)), and every member its own.
- **Readers**: without `headercrc`, the file reads as always. If it does not match (or is not 8 hexadecimal digits), **the file is read all the same, with a WARNING**: it is not an error, the header changed after it was written (by hand, or by a disk). The C API says it with `i3d_header_crc( f )` (1 matches, 0 none, −1 does not match) and `i3d_header_crc_message( f )` (`mi3d_header_crc` for a container); `read_I3D` / `read_MI3D` give the warning `read_I3D:headerCRC`; the Python reference reader a `warnings.warn` and `I['header_crc']`; C# `I3DFile.HeaderCrc` / `HeaderCrcMessage`. The message says what to do: if the header was edited by hand on purpose, **`i3dtool reseal FILE`** (rewrites only the header with a new `headercrc`), or delete the line.
- **`i3dtool verify`** checks it: a `headercrc` that does not match is a FAIL (verify is the tool to check); without one, `ok ... (header not covered)`.
- It needs no new version: an old reader ignores it as an unknown key. MEASURED (2026-11-30): every bit of the header of a sealed file flipped one at a time (5 584 bits): 3 037 give an error, 2 075 change nothing that is read, 472 change grids, `transform` or `info.*` and ALL of them give the warning; none is silent. `tests/check_invalid.py` (10 cases, both readers), `tests/check_roundtrip.m` (every written file carries it and it matches; the files edited by hand read with the warning).

---

## 3. Geometry

### 3.1 Grids: `X` `Y` `Z` `T` (all four required)

- Each is strictly increasing. `numel(X)`, `numel(Y)`, `numel(Z)`, `numel(T)` ARE the sizes ni, nj, nk, nt of the volume: there is no separate size key. The `[n]` annotation only shows it ([section 2](#2-header-grammar)).
- A single value is a valid grid: `Z[1] = 0.0`
- A grid has AT MOST 2^24 (16 777 216) values (decided 2026-10-23). No axis of a real volume comes near it, and without a limit a file of a hundred bytes (`X = 0.0 : 1e-12 : 1.0`) makes a reader allocate gigabytes before anything else can be checked. More is `badGrid`.
- A RANGE `a : s : b` means EXACTLY
  ```
  n      = round( (b - a)/s ) + 1
  v(k)   = a + k*s          k = 0 .. n-1
  ```
  where `k*s` and the addition are two separate IEEE-754 double operations, round-to-nearest. **NO FUSED MULTIPLY-ADD**: a C/C++ reader must not let the compiler contract it (the C++ core computes `k*s` into a `volatile`). The file is INVALID unless `a + (n-1)*s == b` bit for bit. `s > 0`.
  (MATLAB's own `a:s:b` is NOT guaranteed to produce these bits; the writer checks against the formula above, not against colon.)

### 3.2 `transform`

The first three rows of the 4×4 affine A: 12 numbers, row by row. The fourth row is implicitly `0 0 0 1` (a writer must refuse an A whose fourth row is anything else). A reader also accepts two short forms (NOT canonical: a writer always writes the 12 numbers, [section 9](#9-the-canonical-form-what-a-writer-must-produce)):

| header | meaning |
|---|---|
| (no `transform` entry) | `A = eye(4)` |
| `transform = tx ty tz` | a pure translation: `A = [eye(3) t ; 0 0 0 1]` |

```
world = A * [ X(i) ; Y(j) ; Z(k) ; 1 ]        i,j,k 1-based
```

A is a general affine: rotation, scale, shear, negative determinant are all allowed. The writer starts the first row on the same line as `=` and ALIGNS EACH COLUMN ON THE DECIMAL POINT, so that

```
transform = 0.7071067811865476   0.0   -0.7071067811865475   -180.1
            0.0                  1.0    0.0                   -95.3
            0.7071067811865475   0.0    0.7071067811865476     41.0
```

reads as a matrix. Alignment is for humans: a reader just splits on whitespace. BELOW the matrix, in full-line comments (since 2026-10-23; until then at the end of the first two rows), the writer describes A (`# rot 45 deg about [0 -1 0]`, `(orthonormal to 6.4e-09)`, `+ reflection`, `+ scale` ...) and, in a second line, the same rotation as three turns about the FIXED axes — `turn -76.0761 deg about x, then 8.8475 about y, then 58.1851 about z (fixed axes)`, that is `Rz(c)·Ry(b)·Rx(a)` with right-handed rotation matrices (the same as MATLAB's `maketransform('rxyz',[a b c])`, MEASURED) —, written only when the writer has CHECKED that the angles rebuild it, and left out when the first row already says it (a single turn). The translation is not described: it is the last column.

- **X, Y, Z and the translation of `transform` are in MILLIMETRES** (decided 2026-11-30, the audit DF118). The world frame is whatever the writer's was; from DICOMstack it is the DICOM patient frame (LPS). It is not declared in the file.
- **T is just an array of numbers**: finite and strictly increasing (the rule of every grid, 3.1), and that is all the format says about it (decided 2026-11-30, the audit DF118). What it means — instant indices, milliseconds, heartbeats, days — is for the application that reads the file: the applications that use `.i3d` do not depend on it. (Ernesto, 2026-11-30, also thought of allowing repeated values in T; today's readers refuse them, as in any grid: **[OPEN]** 2.) What the writers of this repository put in T: T: DICOMstack puts `0:nt-1` (instant indices) in the `@I3D`; since 2026-11-27 `write_I3D` (and so `write_MI3D` and `convert_to_MI3D`) writes instead, for a stack of more than one instant, **the TriggerTime of each instant in ms** (the median over the slices of `DICOMstack.times`), when every plane has one and they increase; otherwise the indices, as before. The TriggerTime of every plane goes to `planes.TriggerTime` [nK nT]. Files written before keep the indices. **[OPEN]** 2 (units are still not declared).

### 3.3 Registration (decided 2026-12-01)

Two OPTIONAL keys say that the image was co-registered to something else (the audit DF104):

```
registration.target         = "study 2026-11-30 of the same patient"
registration.transformation = 1.0   0.0                   0.0                  10.5
                              0.0   0.8660254037844387   -0.5                  -2.0
                              0.0   0.5                   0.8660254037844387    3.25
# rot 30 deg about [1 0 0]
```

- `registration.target`: a quoted string, free text of the user: what the image is registered TO (another study of the same patient, an atlas...). `$VARIABLES$` are not substituted in it. The anonymizer does not touch it (it is not an `info.*`): if it can name the patient, it is the user's to remove.
- `registration.transformation`: the affine that takes this image to the target, with EXACTLY the form and rules of `transform` ([3.2](#32-transform)): 12 numbers (the first three rows), the fourth row implicitly `0 0 0 1`, in mm, columns aligned on the decimal point and the same comments of rotation below it. The short forms of `transform` (none, 3 numbers) are NOT allowed here: a writer refuses anything but a 4×4 of finite numbers with the fourth row `0 0 0 1`; a reader gives `badHeader` for another count of numbers, a number that is not finite, a value that is not one quoted string (the target) or a `( )`.
- A key that is not there is NULL: the reader returns it empty / absent, and the application uses its default; **an absent transformation is the identity**.
- The same two keys may be in the header of a `.mi3d` container ([14.1](#141-layout-and-header)): a registration of the whole container. The chain is

  ```
  world_target = Reg_mi3d · Reg_i3d · A · [ X(i) ; Y(j) ; Z(k) ; 1 ]
  ```

  with A the `transform` of the member, Reg_i3d its `registration.transformation` and Reg_mi3d that of the container (absent ones: the identity).
- **Readers do NOT apply it**: `read_I3D` returns `R.registration` with `.target` and/or `.transformation` (4×4), only the fields whose key is in the file, and no `R.registration` at all without them; `read_MI3D` gives the container's as its third output; the C API has `i3d_registration_has` (1 target, 2 transformation, 3 both), `i3d_registration_target`, `i3d_registration_transformation` (and `mi3d_registration_*` for the container); C# `I3DFile.RegistrationTarget` / `RegistrationTransformation` (null when absent), and `MI3DFile` the same; the Python reference `I['registration']` (and `read_mi3d(f)['registration']`); `i3dinfo` prints them.
- **Writers**: `i3d_set_registration_target` / `i3d_set_registration_transformation` (`mi3d_set_registration_*` for a member, `mi3d_set_container_registration_*` for the container); `write_I3D` writes them when R has `R.registration`, `write_MI3D(..., 'Registration', G)` for the container. Everything that rewrites a header keeps them: `i3d_edit`, the anonymizer, MI3DEditor, `i3dtool reseal`, and append, remove, compact, relabel, edit and reorder of a `.mi3d` (`extract` copies a member byte for byte, with its own). They are text of the header: the `headercrc` covers them.
- No new version: an older reader ignores them as unknown keys, which is right since they change nothing of what it returns.

---

## 4. Descriptors

A descriptor, between `< >`, says HOW to obtain the bytes of a value:

```
< encoding  type  [{shape}]  [@where]  ["path"]  [key value ...] >
```

(in this line, `[ ]` marks an optional part, as usual in a grammar)

| part | meaning |
|---|---|
| `type` | `int8 uint8 int16 uint16 int32 uint32 int64 uint64 single double logical` (MATLAB names). `logical` (decided 2026-11-30, the audit DF112): bytes uint8 that are 0 or 1 (another byte is `badBlock`), stored as a uint8 (in `<jpegls>` canonically), and a reader gives it back as logical (MATLAB `logical`, numpy `bool`; C and C# get the bytes). With another type, it promotes as uint8 ([5.4](#54-the-type-of-idata)). |
| `{shape}` | `{n1 n2 ...}`, the size of the array, column-major (first index fastest). REQUIRED where nothing else gives the shape (the thumbnail). In a data block the shape is its subscript `( )`, so it is not written; if it is, it must match. |
| `@where` | where the bytes are in the binary section (offsets relative to its start, [section 1](#1-file-layout)). Decimal integers — see below. |
| `"path"` | an external file. `$VARIABLES$` are substituted ([section 2](#2-header-grammar)); a relative result is relative to the directory of the `.i3d`; `/` and `\` are both accepted. |
| `key val` | options — see below. |

**`@where` forms:**

| form | meaning |
|---|---|
| `@a:b` | bytes a..b, BOTH INCLUDED, as `a:b` in MATLAB: b is the LAST byte of the block, length b−a+1. The form the writer uses: `@0:119`, then `@120:239` |
| `@a:EOF` | from a to the end of the file |
| `@a+n` | n bytes from a |
| `@a+Inf` | from a to the end of the file (same as `@a:EOF`) |
| `@a` | from a, length not given (raw only: it follows from the shape) |

`EOF` / `Inf` let a file be written by hand, or a header emitted BEFORE the length of the last compressed block is known. MEASURED: all four forms read the same. Only `@a:b` is canonical ([section 9](#9-the-canonical-form-what-a-writer-must-produce)).

**Options:**

| option | meaning |
|---|---|
| `frames a:b` | dicom only (frame numbers, 1-based, 1 ≤ a ≤ b), [5.3](#53-bytes-of-a-block). On another encoding, or `0`, or a sign: `badDescriptor` |
| `crc XXXXXXXX` | the CRC-32 of the block's DECODED bytes (below). Any block that has data — `<dicom>` included —, not `<missing>`. Optional for a reader; ALWAYS present in the canonical form ([section 9](#9-the-canonical-form-what-a-writer-must-produce)) |
| `crc0 XXXXXXXX` | (decided 2026-11-30, the audit DF106) the CRC-32 of the block's bytes AS THEY ARE IN THE FILE, before decoding (the compressed bytes of a `<zlib>` / `<jpegls>`, the PNG of a `<png>`, the bytes of a `<raw>`, the block of a `<folded>`). It checks a copy (a disk, a transfer) without the codecs, and it is checked BEFORE decoding. Optional, like `crc`; the C++ writer writes it on every block and on the thumbnail (option `Crc0`, 1 by default). Not on a `<dicom>` (its bytes are another file) nor on a `<missing>`: `badDescriptor`. `<raw uint16 @252:41217 crc0 12341234 crc 70a0e158>` |
| `shuffle` | (decided 2026-11-30, the audit DF111) `<zlib>` only: the bytes of the block were SHUFFLED by element before the zlib — first byte 0 of every element, then byte 1, and so on: byte b of element i is at `b·n + i` (n elements of s bytes). A reader inflates and puts each byte back. It changes the bytes, so a reader that does not know it must FAIL: for a reader older than 2026-11-30 it is an unknown token, `badDescriptor`. On another encoding, `badDescriptor` |

### Encodings in v0

Which encoding a WRITER uses is not free: the canonical form fixes it by type ([section 9](#9-the-canonical-form-what-a-writer-must-produce)) — jpegls for 8/16-bit integers, zlib for the rest, dicom with Lazy, png for thumbnails. A READER decodes all of the ones below.

#### `<raw type @where>`
Little-endian, uncompressed. In a data block the length follows from the block's shape and may be omitted; if present it must match. Readers accept it; it is NOT canonical.

#### `<zlib type @where [shuffle]>`
A zlib stream (RFC 1950, with its Adler-32 check) that inflates to the little-endian bytes of the block — shuffled by element with `shuffle` (above). The length given is the COMPRESSED one, and must be given (or `EOF` / `Inf`); the stream takes EXACTLY those bytes: bytes after its end are `badBlock` (since 2026-11-30, the audit FM117; until then they were ignored). A block may inflate to more than 4 GiB (the readers inflate in pieces; until 2026-11-30, FM124, the C++ reader refused it although its writer wrote it). zlib and not raw deflate or gzip: Python's `zlib`, Java's `Deflater`, the browser's `DecompressionStream('deflate')` and the zlib C library all speak it natively.

#### `<jpegls type @where>`
A lossless JPEG-LS (ISO/IEC 14495-1, NEAR = 0) codestream of ONE single-component image holding WHOLE i,j planes: `data(:,:,kr,tr[,cr])`, any range of k, t and components (decided 2026-10-14; until then, one plane per block).

- Width = ni, height = nj × (the number of planes in the block): the planes stacked one under the other, in the order k, t, c (k fastest). The x of JPEG-LS is the i of `@I3D`, so the decoded samples ARE the block's bytes in column-major order `i j k t c` — no reordering. A block of one plane is exactly the old one-plane block.
- The image is AT MOST 65535 × 65535: a block that needs more is `badData`, and a writer splits it. WHY: a taller image needs the JPEG-LS oversize-dimension extension (an LSE segment), which CharLS 2.4.5 writes and reads but the CharLS of the browser (`@cornerstonejs/codec-charls`) and of Python's imagecodecs do not — MEASURED 2026-10-14: a 64 × 76800 image came back as 64 × 11264 (the height modulo 2^16) in the browser, and imagecodecs refused it. A file one reader opens and the others cannot is worse than one more block.
- type is uint8, int8, uint16, int16 or logical, and the frame's bits per sample are those of the type (8 or 16; 8 for logical).
- JPEG-LS knows only unsigned samples: a SIGNED type is stored offset by 2^(bits−1) — an XOR of the top bit, exact both ways.
- MEASURED (`bench/real_jpegls_results.txt`): 1.2 to 1.8 times smaller than zlib on real CT/MR, and the MATLAB writer 5–16× faster than with zlib.

#### `<dicom type "path" [frames a:b]>`
The pixel data of a DICOM file, decoded by the reader (DCMTK in the C++ core). Byte order and transfer syntax come FROM THE FILE.

- **The path is `"$DICOMDIR$/<relative path>"`, and the file is INSIDE `$DICOMDIR$`** (decided 2026-11-30, the audit DF127 and FM118). The Lazy mode needs `$DICOMDIR$`: it is the root of the references, and every referenced `.dcm` is under it (or under its subfolders), never in a parent or a sibling folder. A reader refuses, with `outsidePath` (when the block is requested, like any error of a block), a `<dicom>` whose path does not start with `$DICOMDIR$/` (or `$DICOMDIR$\`), or whose part after it has a `..`, a `:` (a drive, an alternate stream), a device name (`CON`, `NUL`, `COM1`...) or starts with `/`; and one whose `$DICOMDIR$` comes from the FILE and is a network path or a device (it starts with `//`, alone or once the path is substituted: `$DICOMDIR$ = "/"` with `$DICOMDIR$/server/x`; since 2026-12-28, ZC106). A `$DICOMDIR$` given by the caller at open time (`i3d_open_vars`, `read_I3D(f,'Variables',{'DICOMDIR',p})`) is the caller's: any folder, a network share included. WHY: the path is decided by the file, and a file received from elsewhere made the reader open any file of the disk, a device, or a network resource. A relative `$DICOMDIR$` is relative to the folder of the `.i3d` (of the container, for a member). A caller that trusts the file can lift the rule (`i3d_allow_any_path( f , 1 )` in C, `allow_any_path` in C++, `read_i3d( f , any_path=True )` in Python).

- **What is returned, exactly:** one plane per frame, Columns × Rows with the column fastest (the i of `@I3D`: DICOMstack permutes dicomread's Rows × Columns); the STORED values — the BitsStored bits that end at HighBit, masked, and sign-extended when PixelRepresentation = 1 —, WITHOUT the DICOM's own Rescale ([section 6](#6-stored-values-no-rescale-no-window)).
- type must be the file's (BitsAllocated 8/16/32 with PixelRepresentation); it is written so that the type of the volume is known WITHOUT opening every referenced `.dcm`. (32 bits: since 2026-11-30 the C++ core reads them; before, the audit FM120, it said 'pixel data shorter than 1 frames'.)
- The reader compares Rows, Columns, the type and the frames with the block BEFORE decompressing anything (2026-11-30, the audit FM127: a `.dcm` of 2 kB with false Rows/Columns made it allocate gigabytes).
- SamplesPerPixel must be 1 in v0 (**[OPEN]** 13).
- Without `frames`, a single-frame file covers one plane and a multi-frame file as many planes as it has frames.
- A writer should reference only LOSSLESS transfer syntaxes: a lossy one decodes to different pixels in different decoders.
- MEASURED (`tests/check_dicom.m`, 61 files covering the transfer syntaxes, bits and signs of `d:\DICOMS`): where dicomread is right, the C++ reader gives exactly the same; where they differ, the C++ reader is right (`tests/probe_jpll.m`).
- The bundled DCMTK does not decode JPEG 2000 (**[OPEN]** 13).
- `crc0` is not allowed (the block has no bytes in the file).
- Its `crc` (decided 2026-10-14) is the CRC-32 of the pixels the block DECODES TO, so it checks the referenced `.dcm` where it matters: a file that changed, that was replaced, or that another DICOM decoder reads differently (dicomread's sign and JPEG-lossless faults, [section 9.1](#91-write_i3d-matlab)) gives `badCRC`. MEASURED (`tests/check_dicom_fixtures.py`).

#### `<missing>`
data only: this part of the volume could not be read. See [5.5](#55-coverage-and-what-a-reader-does-with-a-hole).

#### `<png uint8 {rows cols} @where>` , `<png uint8 {rows cols 1 frames} @where>` , `<png uint8 {rows cols 3 frames} @where>`
thumbnail only: ONE PNG image, 8-bit GREY (colour type 0, bit depth 8), of `rows` rows and `cols·frames` columns, the frames side by side. Its pixel at row y, column X goes to element `y + rows·X` of the array in column-major order — which is exactly the MATLAB array `{rows cols 1 frames}`: in MATLAB, `reshape(v, rows, [])` writes it and `reshape(img, [rows cols 1 frames])` reads it. With `{rows cols 3 frames}` (decided 2026-11-04: a colour image's thumbnail) it is ONE 8-bit RGB PNG (colour type 2, bit depth 8) of the same size: its pixel at row y, column X = f·cols + x, channel ch goes to element `y + rows·(x + cols·(ch + 3·f))` — the MATLAB array `{rows cols 3 frames}`, channel in dim 3. Any other PNG (a colour type that does not match `{shape}`, 16 bits, palette, alpha, a size that does not match `{shape}`) is `badBlock`: a reader must not convert it silently. The C++ core decodes it with the bundled lodepng; the Python reference reader with imagecodecs. MEASURED.

#### `<gif ...>`
thumbnail only, reserved: NOT decoded by the v0 readers (they report it instead of failing the file).

### Rules common to all encodings

- `crc XXXXXXXX`: 8 hex digits, the CRC-32 of zlib (`crc32()`, the IEEE polynomial, as Python's `zlib.crc32` and Java's `java.util.zip.CRC32`) of the block's **DECODED** bytes — exactly the bytes the block contributes: its sub-array in its own type, little-endian, column-major `i j k t c` ([5.3](#53-bytes-of-a-block)); for a signed jpegls, after undoing the offset; for a `<dicom>`, the stored values as section 4 defines them; for the thumbnail, its array in column-major order (a `<png>`: its pixels, not the PNG). A reader that finds a mismatch raises `badCRC` for that block. MEASURED.
  WHY THE DECODED BYTES, and not the bytes in the file (as until 2026-10-14): what has to be right is the DATA. A decoder that gets it wrong — the old CharLS inside DCMTK, dicomread's sign extension, a near-lossless JPEG-LS — passes a crc of the file bytes and fails this one; the same crc holds whatever the encoding, so a block re-encoded (zlib → jpegls) keeps it; and a `<dicom>` block, which has no bytes in the file, can carry one. The price: a reader decodes before it can check, so corrupted input reaches the decoder (which must be robust: the C++ core did not crash in 10 000 fuzzed files), and a file cannot be checked without its codecs. A zlib block also has its own Adler-32 of the inflated bytes.
- `<missing>` takes no `crc` (it has no data): `badDescriptor`.
- An unknown encoding is an error WHEN THAT VALUE IS REQUESTED, not when the file is opened: a reader that cannot decode the thumbnail can still return the volume. MEASURED (a build without zlib opened zlib files and failed only on their data).
- Byte order of the binary section is little-endian, always. **[OPEN]** 5.

---

## 5. Data

### 5.1 data is assigned in blocks

There is no declaration entry. data is the array `@I3D` holds, `data(i,j,k,t,c...)`, and each entry assigns one rectangular block of it:

```
data(:,:,:,1)       = <zlib single @0:3660439>  # 255 x 208 x 12 x 25, single
data(:,:,1:10,2:25) = <zlib single @3660440:80084192>
data(:,:,11,2:25)   = <zlib single @80084193:84107947>
data(:,:,12,2:25)   = <missing>
```

(Canonical form, [section 9](#9-the-canonical-form-what-a-writer-must-produce): complete subscripts, no open ranges. A reader also accepts the short forms of [5.2](#52-subscripts-of-a-block): `data` for `data(:,:,:,1)`, `2:` for `2:25`.) The first instant goes alone so that a viewer that only wants it reads one block — a typical split for a cine.

**To drop a block by hand, change its line to `<missing>`.** The binary is not touched: its bytes stay, orphaned and harmless, and every other offset is still right. (There is no sentinel between blocks: bytes like `---\n` can occur inside any block, so a reader could not trust one anyway.)

### 5.2 Subscripts of a block

- **A BLOCK IS ANY RECTANGULAR SUB-ARRAY**: every position takes any sub of [section 2](#2-header-grammar) (`7`, `3:10`, `2:`, `:3`, `:`). Slabs of planes, one sagittal plane `data(10,:,:,1)`, tiles `data(1:256,1:256,:,:)` ... all are blocks.
  EXCEPTIONS: `<dicom>` and `<jpegls>` blocks are made of WHOLE i,j planes ([section 4](#4-descriptors)), and a `<jpegls>` block holds at most 65535 rows (nj × planes).
- **POSITIONS 1–4** are i j k t. Their extents are `numel(X Y Z T)`.
- **MISSING TRAILING SUBSCRIPTS** (a reader accepts them; a canonical file never has them, [section 9](#9-the-canonical-form-what-a-writer-must-produce)): i, j or k missing means `:`; t missing means 1; a component missing means 1. So

  | written | means | |
  |---|---|---|
  | `data` | `data(:,:,:,1)` | the first instant (grey) |
  | `data(:,:,2)` | `data(:,:,2,1)` | plane k=2 of the first instant |
  | `data(:,:,:,2:)` | | all the other instants (grey: no 5th subscript) |

  This is NOT MATLAB's rule — MATLAB folds trailing dimensions into a linear index, so `A(:,:,2)` on a 4-D A means something else. Here there is no folding, ever.
- **POSITIONS 5 ON** are the component dims (dims 5, 6 ... of `@I3D`):

  | written | means |
  |---|---|
  | no 5th subscript | one component (grey) |
  | `data(:,:,:,:,1) = ...` | component 1 (the R plane of an RGB, say) |
  | `data(:,:,7,:,1:3) = ...` | all three components of plane 7 |
  | `data(:,:,:,:,1:3,1:3)` | a 3×3 tensor per voxel |

  The extent of each component dim is the largest index any entry uses in it, so the number of components is never declared; the coverage rule guarantees none is left unassigned.

### 5.3 Bytes of a block

The block `data(ir,jr,kr,tr,cr)` holds that sub-array in COLUMN-MAJOR order `i j k t c...`, i the fastest index — components in planes, as in `@I3D`, exactly what MATLAB writes with `fwrite( data(ir,jr,kr,tr,cr) )`. There is NO other order: an `order` option (it existed until 2026-10-13) is an unknown descriptor token, `badDescriptor`. One layout means one placing loop in every reader, and nothing a writer can get subtly wrong.

A `<dicom>` block covers one or more whole i,j planes. A single-frame `.dcm` covers exactly one (k,t). With `frames a:b` the frames are assigned, in order, to the (k,t) planes of the block, k fastest.

> Reader note: placing a block is ONE generic operation — copy an N-d box into an N-d array — whatever its subscripts are.

### 5.4 The type of `I.data`

It is not declared: it is the **LOSSLESS PROMOTION** of the types of all the blocks — the smallest type that holds every value of each:

- all int16 → int16 (the normal case)
- int16 with uint16 → int32; uint8 with int8 → int16
- an integer type with a float → single only if the integer fits in 24 bits, double if in 53
- a combination with no lossless promotion (uint64 with any signed type, int64 with a float) is an invalid file

`<missing>` blocks do not take part. (NOT the table of `DICOMstackRead/promote_`, which is not lossless: it gives uint32 for uint32 with int8.)

### 5.5 Coverage, and what a reader does with a hole

- Every element of data is assigned EXACTLY ONCE ([section 2](#2-header-grammar)). Overlap or gap = invalid file (the C++ core checks it at open time: no two boxes overlap and their volumes add up to the total).
- A part that could not be read is not a gap: it is an explicit `<missing>` block. A reader returns the value of the `fill` key there (default 0 for integers, NaN for single/double) AND reports it: `I.missing()` lists the blocks concerned. A hole that is seen beats a hole disguised as black.

### 5.6 Granularity is the writer's trade-off

Asking for plane 3 out of a zlib block `data(:,:,1:10,1)` means inflating all ten planes; asking for the sagittal plane i=10 out of k-slabs means inflating all of them. Large blocks compress better; small blocks, or tiles, are cheaper to read alone. The format does not choose.

### 5.7 Reading part of data: the first frame

The ONE partial read the readers offer (decided 2026-10-13) is the **first frame**: `data(:,:,:,1,c...)`, the first instant with all its components, shape `ni × nj × nk × 1 × c...`. A reader decodes ONLY the blocks that cut it — which is why the canonical form keeps the first instant in blocks of its own (the `data(:,:,:,1)` block of jpegls and zlib, split along k only if it does not fit; one per plane in Lazy).

| reader | call |
|---|---|
| C API | `i3d_first_frame_bytes(f)` , `i3d_read_first_frame(f, out, nbytes)` |
| C++ | `File::first_frame_shape()` , `first_frame_bytes()` , `read_first_frame(out, nbytes)` |
| MATLAB | `R = read_I3D(f,'Data','first')` — `R.data` is `data(:,:,:,1,c...)` |
| Python (ctypes) | `I3DFile(f).first_frame()` |

MEASURED on the 43 files of `tests/out_piechnik_canon`: the first frame equals `data(:,:,:,1)` bit for bit in all of them; on the 400-instant cine (102×128×12×400) it takes 0.006 s against 2.16 s for the whole volume (335×).

---

## 6. Stored values: no rescale, no window

- `I.data` ALWAYS returns the stored values (in the type of [5.4](#54-the-type-of-idata)), and that is all the format says about them. **data is the RAW datum** (Ernesto, 2026-11-30, the audit DF119, MI115, MI125): no writer and no reader applies a rescale, in stacks, `.mi3d`, NIfTI or previews.
- **There is no `rescale` and no `window` in the format** (removed 2026-11-03). A `rescale = …` or `window = …` line is an unknown key, ignored like any other ([section 2](#2-header-grammar)); a `rescale` option inside a descriptor is an unknown token, `badDescriptor`. The writer has no `i3d_set_rescale` / `i3d_set_window`, and the reader no `i3d_rescale` / `i3d_window`.
- The DICOM's RescaleSlope/RescaleIntercept/RescaleType and WindowCenter/WindowWidth are attributes like any other, and nothing applies them. They are KEPT when they were read (`convert_to_MI3D` without `'Info'` does not read them, and that is fine; with `'Info'` it does): `write_I3D` writes them to `info.*` when they are common to the stack, and since 2026-11-30 (the audit MI115, MI125) to `info.planes.RescaleSlope` / `RescaleIntercept` / `RescaleType` (one value per plane, [section 7](#7-thumbnail-and-info)) when they change from slice to slice, and from the functional groups of an Enhanced DICOM (`SharedFunctionalGroupsSequence` or the group of each frame, `> PixelValueTransformationSequence`) when they are there and not at the top. Value = stored × slope + intercept is the reader's business.

---

## 7. Thumbnail and info

| key | |
|---|---|
| `thumbnail` | ONE small preview image of the volume, uint8 grey `{rows cols}` or `{rows cols 1 frames}`, or RGB `{rows cols 3 frames}`. A descriptor with type and `{shape}`. A reader returns null when the file has none. **At most 50 frames** (decided 2026-11-30, the audit DF126: in a cine the thumbnail was 14 % of the file): a writer given more keeps the frames `unique( round( linspace( 1 , nf , 50 ) ) )`. A reader accepts more (files of before). |
| `info.NAME` | metadata, a literal (a string or numbers), or a JSON value ([7.1](#71-json-values-decided-2026-11-14)). A DICOM attribute goes under its DICOM keyword: `info.SeriesDescription`, ... |

The thumbnail's bytes are the array in column-major order, as MATLAB holds it; no other meaning. The v0 readers decode it in raw, zlib and png, and reject any other type or shape (`badDescriptor`). A thumbnail is a preview: its `{shape}` holds at most 2^31 bytes, and a larger one — or one whose product overflows — is `badDescriptor` (decided 2026-11-07, after the audit: `{1 274177 1 67280421310721}` is 2^64+1, which wrapped to 1 and let a 1×1 PNG overflow the buffer). The check is made when the shape is asked for, before anything is allocated. There is no other auxiliary array: `aux.*` (until 2026-11-03) is now an unknown key, ignored.

**The thumbnail** (ONE per file, decided 2026-11-03: the writer's `i3d_set_thumbnail`, and what `write_I3D` writes from `I.INFO.thumbnail`, the slice view of DICOMstackCollect): `thumbnail = <png uint8 {rows cols 1 frames} ...>`, a MATLAB image: dim 1 = rows top to bottom, dim 2 = columns, then one frame per instant — stored as ONE grey PNG with the frames side by side (section 4). A colour image's thumbnail is `{rows cols 3 frames}` (RGB in dim 3), ONE RGB PNG. `read_I3D` puts it back in `I.INFO.thumbnail`, identical. MEASURED.

**Info from a DICOMstack** (`write_I3D 'Info'`, default `'auto'`):

- **everything COMMON to every slice of the stack** (`commonINFO`) — patient identifiers, every UID and ID included —, in commented blocks in the order of the DICOMstack display: `# -- Patient`, `Study`, `Series`, `Image`, `Device`, `Dates and times`, then `UIDs and IDs` and `Acquisition and others`. Each Date is followed by its Time. An attribute that names Patient, Study or Series goes to that block first (so PatientID is in Patient, StudyInstanceUID in Study);
- Patient, Study and Device attributes that are not in `commonINFO` come from the first file (marked `# from the first file`): they do not change between the series of a study. Never a per-SLICE attribute (SOPInstanceUID, InstanceNumber, ImagePositionPatient...) as if it were the stack's;
- also written (corrected 2026-11-30, the audit MI123: this line said they were left out, and `write_I3D` writes them): DICOMstack's own `x*` (`xStudyDatenum`, `xSeriesDatenum`, `xPerson`, `xPersonHash`, `xR`...), what MATLAB's dicominfo adds (`FileModDate`, `FileSize`, `Format`, `FormatVersion`, `Width`, `Height`, `ColorType`, `BitDepth`), the geometry attributes (`PixelSpacing`, `ImageOrientationPatient`: the grids and `transform` are what a reader uses) and the pixel encoding (`BitsAllocated`, `BitsStored`, `HighBit`), when they are common to the stack — they go to the hidden part unless they are in `ATTS_VISIBLES`. Left out: `Filename` (an absolute path; the files are in `planes.Filename`), and the `Private_*` of 200 values or more (below). PhotometricInterpretation IS written: with MONOCHROME1 white is 0;
- `PatientName` is written in DICOM's own text form, `"Family^Given^Middle^Prefix^Suffix"` without trailing `^`: `info.PatientName = "DOE^JANE"` (DICOMstack gives it as text). The other person names (`ReferringPhysicianName`, `OperatorsName`, `PerformingPhysicianName`…, which dicominfo returns as a struct) are written like any other struct: in the DICOM JSON Model when it gives the struct back exactly, otherwise with `uneval` ([7.1](#71-json-values-decided-2026-11-14)). MEASURED on `D:\DICOMS` with dicominfo (2026-11-05);
- an attribute that would need `uneval` and has 200 elements or more (Siemens' CSA private tags, palette lookup tables, overlay data) is not written: expensive, and no use as text;
- `info.PlaneName`: the acquisition plane DICOMstack GUESSES from ImageOrientationPatient (`AX`/`COR`/`SAG` within 0.02 rad, otherwise the nearest cardiac view `hla`/`vla`/`lvot`/`sa`, with no distance threshold). Not a DICOM attribute, and its comment says so;
- what cannot be written goes out of the file WITH A WARNING, and `write_I3D` returns it in LOST (its second output; `convert_to_MI3D` reports it as `metadata`): each `info.*` is written in its own `try`, so one that fails does not stop the file (2026-11-30, the audit MI106);
- a number is a list of integers or of reals BY ITS VR ([section 2](#floating-values-shortest-round-trip-form); decided 2026-11-30, the audit MI122): `info.SeriesNumber = 28`, `info.SliceThickness = 8.0`. **The numbers of an `info.*` are READ as doubles** (decided 2026-12-01, the audit DF120), integers too: the integers of DICOM (VR IS, US, SS, UL, SL; at most 2^31 or 2^32) fit exactly in a double; only an integer beyond 2^53 (none in DICOM; an int64 of MATLAB goes as JSON, 7.1) would be rounded. `nan`, `inf` and `-inf` are allowed in an `info.*` (the grammar of literals always allowed them; until 2026-12-01 the writer refused them) and read as NaN / Inf; they do not change a list of integers into reals (`7 nan 5`: since 2026-12-02; on 2026-12-01 a list with one of them was written as reals);
- RescaleSlope/Intercept and WindowCenter/Width are `info.*` like any other attribute: the format has no `rescale` or `window` ([section 6](#6-stored-values-no-rescale-no-window)).
- `'Info'` with a list writes exactly those attributes, in that order, without blocks; `{}` writes none.

**Series and planes** (what is NOT common to the stack: only these). A stack can be the fusion of several series (DICOMstackCollect joins, say, one series per slice), and every plane is its own image. The writer adds, after the blocks above, ONE ROW PER PLANE (corrected 2026-11-30, the audit MI123: this section described a table with each series once and `info.planes.series` pointing into it, which `write_I3D` has never written):

```
# Series (planes: k fastest, then t)
info.series.SeriesNumber       = 28  # data(:,:,1,1) in data(:,:,:,1)
                                 27  # data(:,:,2,1) in data(:,:,:,1)
                                 ...
info.series.SeriesDescription  = "SA STACK CINE_segmented"  # data(:,:,1,1) in data(:,:,:,1)
                                 ...
info.series.SeriesInstanceUID  = "1.3...324.9.0.0"  # data(:,:,1,1) in data(:,:,:,1)
                                 "1.3...324.8.0.0"  # data(:,:,2,1) in data(:,:,:,1)
                                 ...
# Planes (planes: k fastest, then t)
info.planes.Filename                   = "$DICOMDIR$/AA77D253/00000001"  # data(:,:,1,1) in data(:,:,:,1)
                                         ...
info.planes.MediaStorageSOPInstanceUID = "1.3...516"  # data(:,:,1,1) in data(:,:,:,1)
                                         ...
info.planes.TriggerTime                = 0.0   # data(:,:,1,1) in data(:,:,:,1)
                                         40.0  # data(:,:,1,2) in data(:,:,:,2:25)
                                         ...
```

- ONE VALUE PER ROW, ONE ROW PER PLANE: the first on the line of the key, the others as continuation lines. Each row ends in a comment that says which plane it is and THE BLOCK OF DATA it belongs to — its own subscript when the block is that plane (Lazy, or a block of one plane), or `data(:,:,k,t) in <block>` when the plane is inside a bigger jpegls or zlib block. The comments are for humans; a reader ignores them, as always.
- A per-plane list has `nk·nt` values, plane (k,t) at position `k + nk·(t−1)` — k fastest, as everything in this format. A plane with no value has `""` in a list of TEXTS (`planes.Filename` of a plane with no file, `SeriesDescription`...) and `nan` in a list of NUMBERS (`series.SeriesNumber`, `planes.TriggerTime`, `planes.RescaleSlope` / `RescaleIntercept`), which reads back as NaN (decided 2026-12-02, the audit DF120; before, the whole list of numbers became text with `""` in the hole, and files written so still read: `write_I3D` rewrites such a list as numbers).
- The keys `write_I3D` writes per plane: `info.series.SeriesNumber`, `SeriesDescription`, `SeriesInstanceUID` (the series of each plane: a series that has several planes repeats its values); `info.planes.Filename` (`"$DICOMDIR$/..."`), `MediaStorageSOPInstanceUID` (the image UID DICOMstack groups by, which the standard makes equal to SOPInstanceUID), `TriggerTime` (when the planes have one), and `RescaleSlope`, `RescaleIntercept`, `RescaleType` when they are not common to the stack ([section 6](#6-stored-values-no-rescale-no-window)). The common attributes (`info.SeriesInstanceUID` ... above) are still written when the stack is a single series. A reader takes any list of `nk·nt` rows under `info.series.*` / `info.planes.*` as per-plane (files written by hand or by other writers may have others, like the `info.planes.series` / `info.planes.SOPInstanceUID` / `info.planes.AcquisitionTime` that this section proposed on 2026-10-13).
- `read_I3D` returns a string list as a cell, and a per-plane list as `[nK nT]` (`R.INFO.planes.MediaStorageSOPInstanceUID{k,t}`). MEASURED on the 10 series of the PIECHNIK short-axis stack (250 planes): 12 planes spread over the stack, each against its own `.dcm`, give the same SOPInstanceUID, series UID, number, description and AcquisitionTime.

The dot is just part of a name: `info.series.SeriesNumber` is one key, not a hierarchy. **[OPEN]** 8: whether readers expose `info.a.b` as nested.

### 7.1 JSON values (decided 2026-11-14)

An `info.*` value may be **JSON (RFC 8259), written as it is, without quotes**:

```
info.ReferencedImageSequence = {"vr":"SQ","Value":[{"00081150":{"vr":"UI","Value":["1.2.840.10008.5.1.4.1.1.4"]},"00081155":{"vr":"UI","Value":["1.3.12…"]}}]}
info.ReferringPhysicianName = {"vr":"PN"}
```

- **Grammar.** A JSON object `{...}` or array `[...]`, on ONE line (no continuation), nothing else on the line but an optional comment. A JSON string, number or literal on its own is not allowed: it would read as a text or as numbers. A `#` inside a JSON string is not a comment, and `\"` and `\\` are escapes, exactly as in a header string (section 1), so a v0 reader finds the end of the value without knowing JSON. `$VARIABLES$` are NOT substituted in a JSON value: a `$` is literal.
- **Writer.** `i3d_add_info_json` / `mi3d_add_info_json` write the text as given and refuse (`badInput`) anything that is not one valid JSON object or array, not UTF-8, or with control characters. The canonical form (section 9) is the text given.
- **Readers.** The C API returns it as `"other"`: the raw value, as before 2026-11-14, so the C#, Python and ParaView readers needed no change. The reference reader `tests/read_i3d.py` does the same. `read_I3D` decodes a value that starts with `{"vr":"` with `dcmjsondecode` and gives the variable dicominfo gave, and one that starts with `{"matlab":"` (below) gives the MATLAB value back; a value it cannot decode stays as text, with a warning (`read_I3D:json`).
- **A MATLAB value** (decided 2026-11-30, the audit MI106). An `info.*` that is NOT a DICOM attribute (not in MATLAB's DICOM dictionary, not a `Private_*`: what the writer adds of its own, DICOMstack's `x*`, results, tables) and that would not come back identical as numbers or as a text is written by `write_I3D` as `{"matlab":"<class>","size":[r,c,...],"value":...}`: numbers and logical as ONE string with the values in column-major order separated by a blank (`%.17g` for double, `%.9g` for single, integers as they are, never through a double: `int64(9007199254740993)` keeps its last digit; `NaN`, `Inf`, `-Inf`, `-0` as such), a complex one with `"imag"` too; a char as a string (any shape, its characters in column-major order); a string array as an array of strings; a cell as an array of such values; a struct with `"fields"` (the names) and `"value"` an array of objects, one per element. Examples: `{"matlab":"double","size":[3,1],"value":"1 2 3"}`, `{"matlab":"char","size":[1,7],"value":"uno\ndos"}`. A short finite row of doubles is still written as numbers and a row text as a text. The other readers see the raw JSON (`"other"`).
- **What `write_I3D` writes as JSON.** A MATLAB value (above) for what is not a DICOM attribute; and, for a DICOM attribute, what used to go through `uneval` (a struct or a cell, or numbers that are not a short finite vector): ONE DICOM attribute in the **DICOM JSON Model** (PS3.18 Annex F), with its VR — `{"vr":"SQ","Value":[...]}` —, from `dcmjsonencode( value , keyword )`. Inside a sequence item every attribute goes by its tag, with the VR of MATLAB's DICOM dictionary (`dcmjsondict`); a private attribute with a typed value (explicit VR) gets the VR its MATLAB class means (`double` FD, `int32` SL...), so the value comes back exactly though the file may have said another VR. It is written as JSON ONLY when `isidentical( dcmjsondecode( J ) , value )`; otherwise with `uneval`, as before. MEASURED (2026-11-14) on the 13 163 values that went through `uneval` in one file of each of 1 500 folders of `D:\DICOMS`: 13 025 (99.0 %) come back bit for bit — every person name, `ReferencedImageSequence`, `IconImageSequence`, the private tags of GE and Siemens —, and the JSON is 35 % shorter than the `uneval`. The rest stay `uneval`: what dicominfo adds that is not DICOM (`Width`, `Height`, `BitDepth` inside an item), group lengths, repeating groups, an `AT` that is not a column.

---

## 8. What of `@I3D` is not in v0

| | what |
|---|---|
| **in v0** | X Y Z T, SpatialTransform, data (with components), a thumbnail and chosen DICOM attributes (info) |
| **later** | LABELS + LABELS_INFO, FIELDS on the same grid — as more named arrays next to data, assigned in blocks the same way. **[OPEN]** 9 |
| **never** | POINTER (a MATLAB recipe), isGPU/GPUvars (runtime state), INFO.DICOMstack (a MATLAB object; selected attributes go to `info.*`), MESHES/CONTOURS/LANDMARKS until someone needs them |
| **[OPEN] 10** | the interpolation settings (SpatialInterpolation, BoundaryMode, OutsideValue, ...) as `info.*`, so a round trip keeps them |

---

## 9. The canonical form (what a writer MUST produce)

Sections 1–8 are the **general grammar**: what a READER must accept — files written by hand, edited, or by an older writer. This section is the **canonical form**: what a WRITER must produce. One way of writing each thing, so that nobody writes a minimal or clever file that only some readers understand. `write_I3D` produces only this, and `tests/check_roundtrip.m` checks every file it writes against it.

| what | canonical form | not allowed in a canonical file (but readers accept it) |
|---|---|---|
| layout | the header lines in this order: magic `I3D01` + comment, `X Y Z T`, `transform` (its description in full-line comments below it), the variables (`$DICOMDIR$`...), data blocks, `thumbnail`, a BLANK line, `info.*`, a BLANK line, `headercrc` ([section 2](#the-header-checksum-headercrc-decided-2026-11-30); since 2026-11-30), `---`. Those two blank lines and no other; comments at the end of their line otherwise (and `# -- block` titles in `info.*`). The first line carries only the comments given with a leading backspace BEFORE any piece (`i3d_add_comment( w , sprintf('\btext') )`): `I3D  # text`; without one, just `I3D` | any other order, other blank lines |
| what is visible (by default) | everything needed to read data — the magic line, `X Y Z T`, `transform`, ALL the data blocks and the `thumbnail` — and the `info.*` the writer is told are visible, with the titles and comments that precede them. **What `write_I3D` shows by default** (corrected 2026-11-30, the audit DF121: this row listed ten attributes, a rule of 2026-10-23 that `write_I3D` no longer followed) is its list `ATTS_VISIBLES` (in `write_I3D.m`, about 200 names): the acquisition, the series, the device and the geometry — and also attributes that identify (PatientID, PatientAge, PatientSex, PatientWeight, PatientSize, the UIDs, StudyID, StationName, ProtocolName, ImageComments...); plus `involvedSeries`, `series.*` and `planes.*`. The folded part is NOT anonymization ([1.2](#12-a-hidden-part-of-the-header-folded-decided-2026-10-23)): to keep identifiers out, apply an anonymization profile (`profiles/dicom_e11.profile`, PS3.15 E.1-1). The other `info.*` (with the titles and comments that precede them) and `$DICOMDIR$` are the folded part, and `header = <folded …>` goes right before the first data block. A file with nothing to hide has no `header` line. With `'Visible','all'` every `info.*` is visible; `$DICOMDIR$` stays hidden. The writer's C API says it per entry: `i3d_add_info_*( … , visible , … )`, 1 visible, 0 hidden | — |
| grids | a range `a : s : b` if the grid is uniform BIT FOR BIT under [3.1](#31-grids-x-y-z-t-all-four-required), otherwise the list in shortest form, with the `[n]` annotation | a near-uniform grid snapped to a range |
| `transform` | ALWAYS present, ALWAYS 12 numbers (3 rows), also for `eye(4)` or a pure translation | omitted (= identity); 3 numbers (= translation) |
| `registration.*` | (since 2026-12-01, the audit DF104; [3.3](#33-registration-decided-2026-12-01)) only when given: right after `transform` and its comments, `registration.target` and then `registration.transformation` in the form of `transform` (12 numbers, aligned, its comments below) | a short form of the transformation |
| data subscripts | COMPLETE: i, j, k, t and every component dimension. i and j: `:`. k and t: `n` for one index, `:` for the whole dimension (of more than one), `a:b` otherwise. Component dimensions: always `n` or `1:n` | missing positions (`data`, `data(:,:,2)`); open ranges `a:` and `:b` |
| data encoding | FIXED BY TYPE: `uint8 int8 uint16 int16 logical` → `<jpegls>`; any other type → `<zlib>`, level 6, with `shuffle` for every type of more than one byte (since 2026-11-30, the audit DF111; until then level 9 without shuffle). **The one exception** (decided 2026-12-01, the audit DF110): a block of a jpegls type that CharLS cannot encode, or that comes out of JPEG-LS BIGGER than the raw bytes (noise of the full 16 bits; a tiny block, whose JPEG-LS header outweighs it), is written as `<zlib>` like the other types (level 6, `shuffle` for 16 bits) instead of failing — until then the writer failed with 'CharLS: The destination buffer is too small' and no file was written. The readers read zlib for every type. From a DICOMstack with Lazy: `<dicom>`, one block per `.dcm`, `"$DICOMDIR$/..."` ([section 4](#4-descriptors)). A part that could not be read: `<missing>` | `<raw>`; zlib for a type jpegls holds |
| data blocks | jpegls and zlib alike: the FIRST INSTANT (all its planes and components) in ONE block, and the other instants in the FEWEST blocks that fit — whole instants if at least one fits, otherwise each instant split along k. What fits: 2^31−9 bytes (a Java array, for zlib), and for jpegls also 65535 rows. So a cine is `data(:,:,:,1)` + `data(:,:,:,2:nt)`, and a stack is one block | one block per plane where they fit in one; any other split by default |
| offsets | `@a:b`, both inclusive | `@a+n`, `@a+Inf`, `@a:EOF`, `@a` |
| hidden part | `header = <folded @0:b>` (since 2026-11-30; `<hidden @0:b>` before) right before the first data block, the hidden lines in their order, the block FIRST in the binary section followed by 0–31 zero bytes, NO crc ([1.2](#12-a-hidden-part-of-the-header-folded-decided-2026-10-23)) | the block elsewhere; a gap of 32 bytes or more; a crc |
| `crc` | ON EVERY BLOCK THAT HAS DATA — jpegls, zlib, `<dicom>` — and on the thumbnail: the CRC-32 of its decoded bytes ([section 4](#4-descriptors)); and before it `crc0`, of its bytes in the file, on every block with bytes in the file and on the thumbnail (2026-11-30; the C++ writer's option `Crc0`, 1 by default). `<missing>` has neither | a block or a thumbnail without its `crc` |
| thumbnail | `thumbnail = <png uint8 {rows cols 1 frames} @a:b>` (or `{rows cols 3 frames}`): ONE 8-bit grey (or RGB) PNG of rows × (cols·frames), the frames side by side ([section 7](#7-thumbnail-and-info)), with ONLY the chunks IHDR, IDAT, IEND — so its bytes depend on the pixels alone (MATLAB's imwrite adds a tIME with the clock: two writes of the same image differed) | `<zlib>` / `<raw>` thumbnails, palette or alpha PNG, an RGB PNG for a grey `{shape}` (or the other way), ancillary chunks (tIME, text...) |
| per-plane metadata | (corrected 2026-11-30, the audit MI123: what `write_I3D` writes) `info.series.*` (SeriesNumber, SeriesDescription, SeriesInstanceUID) and `info.planes.*` (Filename, MediaStorageSOPInstanceUID, TriggerTime; and since 2026-11-30 RescaleSlope, RescaleIntercept and RescaleType when they are not common to the stack, [section 6](#6-stored-values-no-rescale-no-window)), as lists of ONE ROW PER PLANE, k fastest, ONE VALUE PER ROW with its comment (the block of data of the plane) ([section 7](#7-thumbnail-and-info)) | several values on a row |
| text | UTF-8 as it is, no escapes but `\"` and `\\` ([section 1](#1-file-layout)) | — |
| numbers | reals in the shortest round-trip form with `.0`; integer quantities, and the `info.*` of an integer DICOM attribute (by its VR), without it ([section 2](#2-header-grammar); 2026-11-30, the audit MI122); `nan`, `inf`, `-inf` in an `info.*` (2026-12-01, the audit DF120) | anything else |
| `$` in an `info.*` text | `$$` for a literal `$`, written ONCE by the writer (`i3d_add_info_text`); `$NAME$` only in what is given as a template (`i3d_add_info_template`; `write_I3D`: `info.planes.Filename`) (2026-12-01, the audit DF120) | a single `$` that is not a variable |

WHY jpegls for the 8/16-bit integers: MEASURED on real series (`bench/real_jpegls_results.txt`), 1.2–1.8× smaller than zlib and 5–16× faster to write; and by the audit DF110 (2026-11-28) the `.i3d` was the smallest of the formats tried on every integer volume. WHY zlib when JPEG-LS cannot: noise of the full range expands under JPEG-LS (a predictive codec); writing the block in zlib keeps the file writable and lossless, and costs nothing where JPEG-LS works. The other types do not fit in JPEG-LS. WHY png for thumbnails: decided 2026-10-13; zlib compressed them badly (in a Lazy file the thumbnail was the whole file).

### 9.1 `write_I3D` (MATLAB)

```
write_I3D( S , fname )          S: ONE DICOMstack, an @I3D with INFO.DICOMstack, or a struct R like the one of read_I3D
```

No options (decided 2026-11-03: the writer's API is the C one, and `write_I3D` drives it). A DICOMstack or an `@I3D` is first converted to a struct R (decided 2026-11-05), the one `read_I3D` returns (`X Y Z T SpatialTransform data thumbnail INFO`), and that R is written, so `write_I3D( read_I3D( f ) , g )` rewrites `f` (MEASURED: byte-identical on the 20 stacks of `exampleDICOMS`). What it writes:

- the grids, `transform`, `data` and the thumbnail (`R.thumbnail`, optional; from a DICOMstack, `I.INFO.thumbnail`; grey or RGB);
- a comment at the end of the first line, `NNN.description (plane)  [ I x J x K x T x C ]`: the smallest non-zero `series.SeriesNumber`, the first non-empty `series.SeriesDescription` and `INFO.PlaneName` (left out when R has none);
- `involvedSeries` (one row per series, also when R gives a single char) and then the other `info.*` of `R.INFO` in their order. A DICOM attribute: numbers (a vector of fewer than 20, all finite) as numbers, integers or reals by its VR (section 2), a char as a text, a cell of char as one row per text, a text with control characters and other numbers and structs in the DICOM JSON Model ([7.1](#71-json-values-decided-2026-11-14)) or by `uneval` (a `Private_*` of 200 values or more is OMITTED, its third output), skipped with a warning when too big. What is NOT a DICOM attribute comes back IDENTICAL (2026-11-30, the audit MI106): a row of 1 to 19 finite doubles as numbers, a row text as a text, a row of 2 or more texts as rows, and anything else as a MATLAB value ([7.1](#71-json-values-decided-2026-11-14)); a `datetime`, a function handle, 10 000 numbers or more, or a struct or cell of 10 kB or more go to LOST. Each `info.*` in its own `try`: one that fails does not stop the file. Visible when they are in its list `ATTS_VISIBLES` (and `involvedSeries`, `series.*`, `planes.*`), in the hidden part otherwise. MEASURED: of 49 kinds of value of a hand-made `R.INFO.v`, 47 come back identical and 2 (a datetime, a function handle) go to LOST; none changes or is lost silently (it was 20, 22 and 5);
- from a DICOMstack, `R.INFO` holds `PlaneName`, the attributes of `commonINFO` ([section 7](#7-thumbnail-and-info)) without `Filename` (an absolute path) — the series' own attributes (`SeriesNumber`, `SeriesDescription`, ...) included when common, as well as in `series.*` —, `involvedSeries`, and `series.*` and `planes.*` as `[nK nT]` arrays with their `planeIdx`, `{'data(:,:,k,t)'}` (what `read_I3D` gives back too);
- at the end, `series.SeriesNumber/SeriesDescription/SeriesInstanceUID` and `planes.Filename/MediaStorageSOPInstanceUID`, those that R has, one row per plane, each with its `planeIdx` as comment (none when R has no `planeIdx`); `planes.Filename` takes absolute paths and is written `"$DICOMDIR$/..."`, `$DICOMDIR$` (in the hidden part) being the common folder of all of them; a plane without DICOM is `""`, and with no common folder (two drives) the paths are written as they are;
- every `$` of an `info.*` string as `$$` (section 2).

`read_I3D` nests `info.a.b` as `R.INFO.a.b`. A key the format allows but MATLAB cannot nest — `info.1x`, or `info.a` together with `info.a.b` in either order — is given flat with a valid name (`INFO.x1x`, `INFO.a_b`, `INFO.c_1`) and a warning `read_I3D:infoKey`; nothing is overwritten (until 2026-11-07 it was an error, or `info.a` after `info.a.b` silently replaced it).

A part that cannot be written (`involvedSeries`, a row of `series.*` or `planes.*`, `planes.Filename`) is a warning `write_I3D:...` and the file goes out without it; a bad input is `write_I3D:input`.

The options are those of the C writer, for any caller of `i3d.dll` (`i3d_set_option( w , name , value )`):

| option | |
|---|---|
| `Blocks` | `auto` (default) \| `volume` \| `t` |
| `MaxBlockBytes` | the largest block, uncompressed (2^31−9, a Java array's limit) |
| `Hidden` | `1`: the I3Db variant ([1.1](#11-the-hidden-variant-i3db)) |
| `Lazy` | `1`: `<dicom>` references instead of pixels (`i3d_set_plane_ref`) |
| `Verify` | (with Lazy, default `1`) check each reference with the reader |

and per entry: `i3d_add_info_*( … , visible , … )` (1 visible, 0 hidden part), `i3d_set_variable( w , name , value )` (always hidden), `i3d_add_comment`.

- **Blocks `'auto'`** (zlib and jpegls): the FIRST INSTANT in its own block, the others in the FEWEST blocks that fit MaxBlockBytes (and, in jpegls, 65535 rows); an instant that does not fit is split along k. `'volume'`: all of data in the fewest blocks; `'t'`: one block per instant. Lazy: one block per plane.
- From DICOMstack, X and Y come out as ranges and Z as a list.
- A thumbnail that is not uint8 grey or RGB `{rows cols 3 frames}` is not written: it becomes a `# thumbnail skipped: ...` comment.
- **`'Lazy'`:** a plane is REFERENCED only if its file
  - is in a lossless transfer syntax the C++ reader decodes (native LE/BE, RLE, JPEG lossless .57/.70, JPEG-LS lossless .80),
  - is one single-frame grey plane of the class of `I.data`,
  - appears once (its path may carry any character but control characters: the header is UTF-8),
  - and — with `'Verify'` — THE C++ READER gives EXACTLY that plane of `I.data`.

  With the reader and not with dicomread: MEASURED (`tests/probe_jpll.m`, removed on 2026-11-05: it is in the git history), dicomread of R2022a decodes JPEG lossless of 10 and 15 bits wrongly and does not sign-extend when BitsStored < BitsAllocated, so the file must reproduce `I.data` as the reader will see it. Otherwise the plane is materialised, in the encoding its type fixes. A plane with no file and all zeros is `<missing>`. The `$DICOMDIR$` line says how many planes were referenced, materialised and missing.
  Each `<dicom>` reference carries the crc of ITS PLANE OF `I.data` — what the writer had, not what a reader may later see —, so the guarantee of `'Verify'` travels with the file: a referenced `.dcm` that later changes, or that another reader decodes differently, gives `badCRC` instead of other pixels. Without `'Verify'` the crc is still there, and a wrong reference fails when it is read rather than when it is written.

---

## 10. A complete example

`write_I3D` output with the defaults (section 9), its identifying values (names, IDs, dates, UIDs, institution) replaced by invented ones: three slices of a short-axis cine, from three series, collected by `DICOMstackCollect(F,'info')`; 182 × 224 × 3 × 25, uint16, 2.4 MiB. MEASURED: read back exactly by `read_I3D`.

What anyone sees — the header as written, and what `i3dinfo --header` gives. Everything needed to read the volume is here. (Written on 2026-10-24: a file written today starts with `I3D01`, says `<folded>` and `crc0`, ends its header with `headercrc = ...`, writes integer attributes without `.0` and the series table with one row per plane — sections 1, 2, 7.)

```
I3D  # write_I3D 2026-10-24 00:25:50
X[182] = 0.0 : 1.7857142686844 : 323.2142826318764
Y[224] = 0.0 : 1.7857142686844 : 398.21428191662125
Z[3]   = 0.0 9.999997924440159 19.99999801794808  # not uniform: steps 9.999997924440159 .. 10.000000093507921
T[25]  = 0.0 : 1.0 : 24.0
transform =  0.5094810470925264    -0.29231538930220785    -0.809308825993258      10.997576549529
             0.8424009484735542    -0.022353693757300598    0.53838736462352     -146.18483502633
            -0.17546995373669877   -0.9560606808945254      0.2348579778997409    264.92239171762
# rot 97.9904 deg about [-0.7545 -0.32 0.5729] (orthonormal to 2.7e-14)
# turn -76.1985 deg about x, then 10.106 about y, then 58.8346 about z (fixed axes)
header = <hidden @0:2921>  # the rest of the header
data(:,:,:,1)    = <jpegls uint16 @2938:76206 crc 3546fe20>  # 182 x 224 x 3 x 25, uint16
data(:,:,:,2:25) = <jpegls uint16 @76207:1804968 crc cb23ba8f>
thumbnail = <png uint8 {98 384 1 25} @1804969:2499206 crc 6ddd56a9>

info.StudyDate = "20200102"
info.StudyTime = "101112.000000"
info.StudyDescription = "Example^Heart"
info.SeriesDescription = "SA STACK CINE_segmented"
info.DeviceSerialNumber = "00000"
info.Manufacturer = "SIEMENS"
info.ManufacturerModelName = "Avanto_fit"
info.ImplementationVersionName = "OFFIS_DCMTK_360"
info.InstitutionName = "HOSP"
info.InstitutionAddress = "Example Street 1, Example City, Example Country"

---
```

The binary section starts with the `<hidden>` block (bytes 0..2921), then 16 zero bytes, then the first instant (`@2938`). What the block holds — the `info.*` that are not visible, read as if they were written in the place of the `header` line (316 lines; here the first 12 and the start of the per-plane lists):

```
# -- Patient
info.PatientBirthDate = "19700101"
info.PatientID = "EXAMPLE-PATIENT1"
info.PatientPosition = "HFS"
info.PatientName = "DOE^JANE"
info.PatientSex = "O"
info.PatientAge = "050Y"
info.PatientSize = 1.7
info.PatientWeight = 70
# -- Study
info.StudyInstanceUID = "1.2.826.0.1.3680043.8.498.1"
info.StudyID = "1"
...
# -- Series and planes (planes: k fastest, then t)
info.series.SeriesInstanceUID  = "1.2.826.0.1.3680043.8.498.1.1"  # series 1
                                 "1.2.826.0.1.3680043.8.498.1.2"  # series 2
                                 "1.2.826.0.1.3680043.8.498.1.3"  # series 3
info.series.SeriesNumber       = 21.0  # series 1
                                 20.0  # series 2
                                 19.0  # series 3
info.series.SeriesDescription  = "SA STACK CINE_segmented"  # series 1
                                 "SA STACK CINE_segmented"  # series 2
                                 "SA STACK CINE_segmented"  # series 3
info.planes.series             = 1  # data(:,:,1,1) in data(:,:,:,1)
                                 2  # data(:,:,2,1) in data(:,:,:,1)
                                 3  # data(:,:,3,1) in data(:,:,:,1)
...
```

The whole study (8118 files, 42 stacks) in `tests/out_piechnik_canon` was written on 2026-10-14, before the hidden part and the current layout, with 8 rotating option sets (Lazy, Hidden, Verify off, Info lists, a comment of its own): 75.4 MiB on disk for 454 MiB of pixels (log: `convert_study_multi.log`; its 15 I3Db files re-obfuscated on 2026-10-24). MEASURED: all 42 read back exactly by `read_I3D`, and the Python reference reader (pydicom for `<dicom>`) agrees with the DLL (DCMTK) bit for bit on all 42 (`tests/check_dicom_py.py`).

---

## 11. Open items, in one place

| # | item | section |
|---|---|---|
| 1 | ~~header character set~~ — **decided 2026-10-13: UTF-8** (keys ASCII) | 1 |
| 2 | ~~units~~ — **decided 2026-11-30**: X Y Z in mm; T is an array of numbers whose meaning is the application's. Still open: whether T may repeat values (today, like any grid, strictly increasing) | 3.2 |
| 3 | ~~logical as its own type name~~ — **decided 2026-11-30**: `logical`, uint8 0/1 | 4 |
| 4 | ~~integrity check for a referenced `.dcm`~~ — **decided 2026-10-14**: the crc of a block is of its DECODED bytes, so a `<dicom>` carries the crc of its pixels | 4 |
| 5 | little-endian always: confirm | 4 |
| 6 | more encodings and filters (zstd, delta, JPEG 2000) — measured in `bench/`, not adopted (**`shuffle` adopted 2026-11-30** for `<zlib>`, the audit DF111: on the floats of the audit, 1.1 to 1.8 times smaller and faster to write, with zlib at level 6). (~~several planes per `<jpegls>` block~~ — **decided 2026-10-14**: whole planes stacked in one image, at most 65535 rows) | 4 |
| 7 | ~~`values()` / `image()` in the readers~~ — **decided 2026-11-03**: no `rescale` or `window` in the format; data are the stored values | 6 |
| 8 | `info.a.b` as nested in the readers | 7 |
| 9 | LABELS / FIELDS as arrays next to data | 8 |
| 10 | interpolation settings in `info.*` | 8 |
| 11 | NaN in the HEADER loses sign and payload (MATLAB's NaN is `fff8000000000000`, strtod's `7ff8000000000000`): matters for a signed-NaN sentinel; binary blocks keep the bits | 2 |
| 12 | ~~what a reader does with another version~~ — **decided 2026-11-03**: no version; anything after the magic but a comment is `badMagic` (section 1). ~~Confirm "unknown keys are ignored"~~ — **decided 2026-12-01** (the audit DF104): they are, with no mechanism of critical keys (~~an unknown key with `( )`~~ — **decided 2026-10-23**: ignored too) | 1, 2 |
| 13 | `<dicom>` with SamplesPerPixel > 1 (colour), and JPEG 2000 (needs a decoder the bundled DCMTK does not have) | 4 |
| 14 | an UNKNOWN DESCRIPTOR OPTION: today it fails the file at open (both readers), while an unknown KEY is ignored. Proposed rule: an option that changes the bytes (a filter) must fail; say which, if any, may be ignored | 2, 4 |
| 15 | "any key may take a descriptor": the v0 readers reject one in X Y Z T / transform. Restrict v0 to data and the thumbnail, or implement it | 2 |
| 16 | lossless promotion of MIXED block types: specified and implemented in C++, produced by nobody, untested, not in the Python reader. Keep, or require one type per file in v0 | 5.4 |
| 17 | a reader without `<dicom>` (the JS/WebAssembly build) is conforming? | 4 |
| 18 | PhotometricInterpretation MONOCHROME1 in a `<dicom>`: the stored values come back as stored, and nothing in the file says white = 0. (The writer now records PhotometricInterpretation in `info.*`; the readers do not act on it) | 4 |
| 19 | ~~PER-SLICE attributes~~ — **decided 2026-10-13**: only the series (UID, number, description) and, per plane, its series, SOPInstanceUID and AcquisitionTime, as string/number lists `info.series.*` / `info.planes.*` (section 7) | 7 |

---

## 12. Tests

| file | what |
|---|---|
| `tests/check_num2str.m` | `i3d_num2str` (the DLL) vs Python: shortest-form numbers (240 003 values) |
| `tests/check_roundtrip.m` | the battery (87 files + a path of 300 characters): 10 cases (every type, 2D to 6D, NaN/-0/Inf, components, grey and RGB thumbnails) × every writer option (default, all `info.*` visible, `Blocks` volume / t, `MaxBlockBytes`, `Hidden`, all `info.*` hidden, in text and I3Db), written with the DLL's writer through `calllib` and read by THREE readers (`read_I3D`, the DLL by ctypes, the Python reference), bit for bit: grids, transform, data, first frame, thumbnail and `info.*` (a `$$`, quotes and `\`, a `$DICOMDIR$` path resolved, numbers, rows, UTF-8; a lone `$` is a warning and the rest reads). EVERY written file is canonical (section 9) and ends its header with a `headercrc` that matches (the files edited by hand read with the warning), the writer is deterministic (written twice, the same bytes), and `i3d_rewrite` text ↔ I3Db is byte for byte; no C function takes more than 6 arguments. Negative controls (a corrupted data byte; a crc that does not match, refused with `badCRC`) and NON-canonical files the readers must accept (header edited by hand, `@a+n` / `@a+Inf` / `@a:EOF`, a raw block). `check_roundtrip(outdir)` keeps the files |
| `tests/make_cs_refs.py` | the references of the C# tests (`csharp/I3D.Tests`) from a directory of `.i3d` (the battery's), read by the Python reference, and the special files: `Info`/`InfoErrors` against `read_i3d`'s, raw entries, data, first frame, thumbnail, errors with their id, and since 2026-11-30 the `headercrc` (`HeaderCrc`: none, sealed, a value changed and read all the same) (2 419 checks) |
| `tests/check_dicom.m` | `<dicom>` vs dicomread over the variety of `d:\DICOMS` (not a regression test: 34 exact, 15 known differences) |
| `tests/check_dicom_py.py` | lazy files: pydicom vs DCMTK, bit for bit |
| `tests/check_invalid.py` | 107 hand-made files and 4 calls (the dump and the C API), and since 2026-11-30 (the audit FM115) 10 of `headercrc`: sealed, none, CRLF, a comment added, blanks changed, a value changed, a grid changed, a blank inside a quoted text, not hexadecimal, upper case — read by both readers, with the warning when it does not match (121 lines ok/FAIL; counted 2026-11-30, the audit TS127, which found the 58 written here against 81 run). Since 2026-11-30 (the audit TS126, cases at the LIMIT that the mutation tests found untested): `I3D01`, `I3Db01`, `I3D02` (badMagic), `<folded>` and `<folded>` as data, `crc0` good and bad and on `<missing>`, `<zlib>` with `shuffle` and `shuffle` on `<raw>`, bytes after a zlib stream, `logical` in jpegls and a logical byte that is not 0/1, a control character, `+-5`, a grid with two equal values, with `inf`, and a range of 2^24+1 values, `fill` 128 in int8 (and 127, valid), `fill` -1 in uint16, `@a:b` with b = a−1, `<folded>` one byte past the end; `<dicom>` paths outside `$DICOMDIR$` (none, absolute, `..`, a drive, a device, a `$DICOMDIR$` UNC) are `outsidePath`. Before (2026-10-23: every case where the two readers used to diverge, files that would make a reader allocate gigabytes, `( )` on an unknown key; and before that:) 34, bad and odd-but-valid: each reader must refuse with the right error (bad magic, no terminator, repeated key, `( )` outside data, fill out of range, hidden stream cut / with a byte too many, range not closing, grid not increasing, overlap, gap, unknown option, an `order` option, a `rescale` option, a Latin-1 header, raw length, truncated, bad crc, a zlib crc of the COMPRESSED bytes, a crc on `<missing>`, undefined variable, near-lossless jpegls, a jpegls block that is not whole i,j planes, a jpegls image of 65536 rows) or read exactly (unknown key, CRLF, crc, a zlib crc of the decoded data, fill, NaN default, hidden, a UTF-8 header with accents, a jpegls block of two planes) |
| `tests/check_preview.py`, `csharp/I3D.Tests -- --editor` | (2026-12-28) I3DShell without registering it: `logical`, what a thumbnail may inflate, the plane tilted 0 to 2 degrees, back from a member that cannot be read; and MI3DEditor in a desktop of its own: edits not applied, a file changed by another program, Delete |
| `tests/check_mi3d.py` | the container `.mi3d` ([section 14](#14-the-container-mi3d-decided-2026-10-24)): 57 hand-made cases (counted 2026-11-30, TS127) for the two readers (C++ and Python). `python check_mi3d.py DIR` compares the DLL and Python on every `.mi3d` of DIR |
| `tests/check_anonymize.py` | `i3dtool anonymize` (cpp/i3d_edit.cpp) on given `.i3d` / `.mi3d`, with four profiles (all hidden, all visible, E.1-1, removing keys): the Python reference reader gives the same data, grids, transform and thumbnail bit for bit and the same `info.*` but the removed ones, each in the part the profile says; a second pass gives the same bytes; hidden → visible ends where all-visible does. MEASURED 2026-11-10 on a 27-stack MR study (`-info`), two of its stacks, one as I3Db and one without a hidden part: 0 failures. `--outdir` with folders (the audit FM104, 2026-12-01): each file keeps its path inside the folder given; two inputs to the same name, or a name that already exists, write nothing (exit code 1); `extract` of a `.mi3d` with a long name keeps every member |
| `tests/check_dicom_fixtures.py` | `<dicom>` WITHOUT `d:\DICOMS` (18 cases; since 2026-11-30 every path is `"$DICOMDIR$/..."` (SPEC 4), plus two outside it and a `$DICOMDIR$` given at open; 2026-10-23: a `$$` path, a lone `$`, a `$` in a variable's value, `{…}` in a path): synthetic `.dcm` with known values (native 12-bit, signed 12-bit sign extension, RLE, JPEG-LS, multi-frame and `frames a:b`), a variable overridden at open, a `\` path, a non-ASCII folder; the crc of a `<dicom>` (RLE, JPEG-LS, `frames`, signed) and a `.dcm` that no longer matches its crc (`badCRC`) |
| `tests/check_convert.m` | `convert_to_MI3D` on a folder with a `.dcmz`, against the same files unzipped: the same `.mi3d`, the `.dcmz` that is not a zip and a `.zip` in the REPORT, a second run skips, `Exclude` inside the zip; and (2026-11-30, the audit MI127) a DAMAGED copy of a file of the series in another folder: the series is written whole, with the pixels of the good file, and the REPORT says `repeated` (with and without `DropRepeated`) |
| `tests/check_convert_cli.m` | `convert_to_MI3D` and its CLI against the SOURCE (fabricated DICOM whose pixel values encode row, column and slice): every voxel is its DICOM pixel, `T*[X;Y;Z;1]` is the DICOM position (oblique, non-square matrix, files in reverse order; a non-square PixelSpacing is reported as KNOWN while the library swaps it, LB1), `T` of a cine is its TriggerTime, `write_MI3D` returns what it could not write, a 250-value `WindowCenter` is written; exit codes 0 / 1 (a truncated slice: its stack not written) / 2 / 3, `-h`, `--`, `-report`, `-exclude` inside the folder only, `-overwrite` gone (code 2), a second run gives a second file, a `.part` in the input. `check_convert_cli(outdir, exe)` runs the CLI cases through the compiled `.exe`. It fails with the data zeroed by `write_I3D` (6 failures), which `check_convert` does not see. `-orientationthreshold` / `-alignedthreshold` (the audit LB119, 2026-12-01): a series whose IOP differs by 1e-6 is 2 stacks by default and 1 with 1e-4; a value that is not a finite number > 0 is exit code 2 |
| `tests/check_writers.m` | (2026-11-30, the audit TS115) `write_I3D` / `write_MI3D` / `convert_to_MI3D` field by field against what they were given, read back by `read_I3D` / `read_MI3D`: a series number and a TriggerTime with holes (`nan` in the hole since 2026-12-02, DF120; a list of texts keeps `""`, and a list of numbers of an older file with `""` is rewritten with `nan`), a per-plane rescale, texts with blanks around them (as they are) and with CR LF TAB (identical, by JSON), an all-NaN DICOM attribute (not written) and an all-NaN value of its own (written, MI106), 25 numbers, a sequence, a 300-value private attribute (OMITTED, said), an RGB thumbnail of one instant `{r c 3 1}`, logical data, a 60-frame thumbnail (50 written), three members in the order given with their notes (number, description, date, time), and `convert_to_MI3D`: members by SeriesNumber, and a study with no stack read whole (failed 1, REPORT `stack`, the 0-byte reserve removed); and (2026-11-30) integers and reals by the VR in the text of the header (MI122), and 18 values that are not DICOM attributes coming back identical, a datetime in LOST with its key (MI106) |
| `tests/run_all.m` | (2026-11-30, the audit TS114) every test above that does not need `d:\DICOMS`, with its arguments, and a summary: the MATLAB checks and the Python ones (by `i3d_python`: no Python is a FAILURE, nothing is skipped). `run_all('Exe', exe)` adds the CLI cases through a compiled `.exe`. The Python environment: `%USERPROFILE%\.venvs\i3d` (uv), numpy, scipy, imagecodecs, pydicom |
| `tests/dll_selftest.m` | a hand-made `.i3d` read with `read_I3D` (no writer): grids, transform, data with a `<missing>` and its fill, the `<missing>` box by the API, and the right error id for a bad file; and the writer's row comments |

---

## 13. Where the v0 readers do not follow this text yet

Found by the audit of 2026-10-13 (`AUDIT_2026-10-13.md`, which has the details). The SPEC is the reference; these are defects of the readers, not of the format.

| AUDIT | what the text says | what the reader does | status |
|---|---|---|---|
| 2.1 | a `"path"` accepts `/` and `\`; the only string escapes are `\"` and `\\` | the C++ core took EVERY `\` in a descriptor string as an escape: `"sub\dir\x.dcm"` opened `subdirx.dcm` | **fixed** 2026-10-13, both readers; `check_dicom_fixtures.py` |
| 2.2 | a path is a path | the C++ core could not open a path with non-ASCII characters (`...\año\f.i3d`), nor DCMTK a `.dcm` there | **fixed**: paths are UTF-8, opened wide; DCMTK built with wide-char file I/O; `check_dicom_fixtures.py` |
| 2.3 | `<jpegls>` is NEAR = 0 | the C++ core decoded a near-lossless codestream without complaint (NEAR = 3: values off by up to 3) | **fixed**: `badBlock` in both readers; `check_invalid.py` |
| 2.4 | — | `read_I3D(f,'NOdata')` decoded the aux arrays | **fixed** |
| 2.5 | blocks exist so that a part can be read alone ([5.6](#56-granularity-is-the-writers-trade-off)) | no reader API read a part: they read every block | **fixed** for the one partial read wanted: the first frame ([5.7](#57-reading-part-of-data-the-first-frame)), 335× faster on a 400-instant cine |
| 2.10 | `( )` is defined for data only | an `aux.x(1:2) = ...` was accepted and its subscripts ignored | **fixed**: `badHeader` in both readers |
| — | `<dicom>` decodes the transfer syntaxes of section 4, JPEG-LS included | **EVERY JPEG-LS DICOM crashed the C++ reader** (access violation, 4 of 4 real files): DCMTK's JPEG-LS codec carries an old CharLS whose functions have the same names as the bundled CharLS 2.4.5, and the linker kept one. Found 2026-10-13 by the new synthetic DICOM tests; never seen before because dicomread cannot decode JPEG-LS, so those files had no reference | **fixed**: the C++ core takes the encapsulated frames from DCMTK and decodes them with its own CharLS; dcmjpls/dcmtkcharls no longer linked. The 4 real files: DLL == Python |

---

## 14. The container `.mi3d` (decided 2026-10-24)

**Implemented** (2026-10-24): `i3d::Container` and the C API (`mi3d.dll`), the Python reference reader. The MATLAB functions (`write_MI3D`, `append_MI3D`, `remove_MI3D`, `read_MI3D`) were removed on 2026-11-04 with the rest of the MATLAB layer; what this section says about them is how they behaved. Since 2026-11-06 `write_MI3D` writes a container from memory again, and `read_MI3D` reads it (section 14.6). One file that holds several `.i3d` files (the series of a study, say), each byte for byte as it was written, so that any one of them can be opened without reading the others.

```
MI3D  # write_MI3D 2026-10-24, 9 stacks
i3d(1) = <i3d @0:4355291>         # 001.Ax FIESTA ungated (AX).i3d [ 512 x 512 x 27 x 1 ]
i3d(2) = <i3d @4355330:9917404>   # 002.SA cine (SA).i3d [ 256 x 256 x 12 x 30 ]
i3d(3) = <missing>
...
i3d(9) = <i3d @61092866:66210140>

header = <hidden @66210178:66211067>  # the rest of the header

# -- common to every stack
info.StudyDate = "20250308"
info.StudyDescription = "Cardiac MR"
info.InstitutionName = "..."
#                                     (8192 bytes of reserve: a comment line of spaces)
---
****** # 001.Ax FIESTA ungated (AX).i3d [ 512 x 512 x 27 x 1 ]
I3D  # write_I3D ...                        <- stack 1, byte for byte
...
++++++ # 001.Ax FIESTA ungated (AX).i3d
****** # 002.SA cine (SA).i3d [ 256 x 256 x 12 x 30 ]
...
<the <hidden> block of the container>      <- always the LAST block
```

### 14.1 Layout and header

- Extension `.mi3d`. The file starts with exactly `MI3D`, without a version (nothing before it, as in [section 1](#1-file-layout)), optionally followed by whitespace and a comment; anything else after it (`MI3D 0.1`) is `badMagic`. The header is UTF-8 text lines up to the first `---` line; the binary section follows, and **all offsets are relative to the start of the binary section**. The rules of [section 2](#2-header-grammar) apply to the header (comments, literals, continuation lines, CRLF, UTF-8, a repeated key is `badHeader`).
- **A writer never leaves an unreadable header** (decided 2026-11-07): the comment of the first line, the tags and the notes become one line each (control characters → blanks), and if the header it composes is not valid UTF-8 it refuses (`badInput`) BEFORE writing anything. This matters because append and remove rewrite the header in place: a comment with a line feed, or a Latin-1 tag, used to turn a valid container into one no reader opens.
- The header of the container carries its `headercrc` ([section 2](#the-header-checksum-headercrc-decided-2026-11-30); since 2026-11-30, with the same rule as an `.i3d`: the audit measured 506 silent changes in the header of a `.mi3d`), on the last line before `---`, after the reserve line; append, remove, relabel and compact compute it again, and `i3dtool reseal` rewrites it in place (the reserve takes up the difference).
- The container knows three keys: `i3d(n)`, `header` and `info.*` (and `headercrc`); and since 2026-12-01 the two optional keys of registration, `registration.target` and `registration.transformation` ([3.3](#33-registration-decided-2026-12-01), the audit DF104): a registration of the whole container, `world_target = Reg_mi3d · Reg_i3d · A · [X;Y;Z;1]`. The writer puts them after the `i3d(n)` lines, after a blank line; append, remove, compact, relabel, edit, reorder and anonymize keep them. Any other key is ignored, as an unknown key in an `.i3d`. In particular `X`, `data`, `thumbnail` mean nothing in a container.
- **[OPEN]** an `MI3Db` variant (the whole header of the container hidden, as I3Db). Not proposed for now: the `<hidden>` part ([14.3](#143-the-summary-info-and-the-hidden-part)) covers what the container hides.

### 14.2 Members: `i3d(n)`

- `i3d(n) = <i3d @where>` declares member n: the bytes `@where` of the binary section are a complete `.i3d` file. `n` is ONE integer ≥ 1, digits only, as the subscripts of data ([5.2](#52-subscripts-of-a-block)): a range (`i3d(2:3)`), `end` or an empty `i3d()` is `badSubscript`. Each n appears at most once (`badHeader`). The order of the lines does not matter; `n` orders the members. A writer writes them in increasing n.
- `@where` takes any form of [section 4](#4-descriptors) (`@a:b`, `@a+n`); the canonical form is `@a:b`. `crc` is optional (the CRC-32 of the member's bytes); `write_MI3D` does not write it, since every member carries the crcs of its own blocks. Another encoding, a type or a `{shape}` is `badDescriptor`.
- **Members have no name, only a number.** The name of the file a member came from is a TAG: the writer puts it in the comments, and no reader needs it.
- **Holes.** The container has N members, N the largest n declared, **at most 100 000** (since 2026-11-30, the audit FM107: a `.mi3d` of 36 bytes declared 999 999 999 holes; a larger n is `badSubscript`). An n in 1..N without a line, or with `i3d(n) = <missing>`, is a HOLE. `<missing>` is needed only for a hole at the end (delete the last member and N stays). Asking for a hole gives nothing — `[]` in MATLAB, `None` in Python, NULL with `missingMember` in C —; asking for n < 1 or n > N is `badIndex`. WHY HOLES: the numbers are stable. Deleting a member is dropping its line; no other member changes its number.
- **A member is an `.i3d` file of any variant**: plain, I3Db, with a hidden part, Lazy. It is read as if the bytes `@where` were the whole file: its offsets are relative to ITS OWN binary section, and its size is the size of the range (the checks of [section 4](#rules-common-to-all-encodings) against the size of the file use it). A member that is a `.mi3d` is `badBlock` (one level).
- **Paths in a Lazy member** (`<dicom "rel/path.dcm">`) are relative to the folder of the CONTAINER. A member copied from another folder keeps its bytes, so its relative paths now point elsewhere: `write_MI3D` refuses such a member unless the folders agree or it is told to (`'Lazy','keep'`).
- Bytes of the binary section that no descriptor points to are ignored, wherever they are. **The separators are not part of the format**: the writer puts `****** # tag [ dims ]` LF before each member and LF `++++++ # tag` LF after it, so that the file can be looked at with `less`; a reader seeks to `@a` and never reads them. Another writer may put anything there, or nothing.

### 14.3 The summary info and the hidden part

- The `info.*` of the container are a SUMMARY: an `info.key` is there when every member present has it, with the same value. The members keep theirs — **the members are the authority**; a reader takes the summary as it is and does not check it.
- An `info.key` of the summary is visible when it is visible in every member, and goes into the container's hidden part when it is hidden in any member. **An I3Db member counts as hiding all its `info.*`**: its whole header is obfuscated, and the summary must not show in plain text what it hides.
- `header = <hidden @a:b>` is exactly that of [1.2](#12-a-hidden-part-of-the-header-folded-decided-2026-10-23) (same encoding and constants, read as if written in its place, one level, the dump shows the line and not its content), with one difference of layout: **in a container the `<hidden>` block is always the LAST block** of the binary section. WHY: adding a member then writes after the members and never moves them, and the hidden block, which may change with every member added, is rewritten at the end.

### 14.4 Adding and removing members without rewriting the file

The header is at the start, so a header that grew would move the whole binary section. The writer avoids it with a RESERVE:

- `write_MI3D` ends the header with a comment line of spaces (8192 bytes by default, `'Reserve'`), so that the header up to its `---` has a fixed length R. A header that changes is rewritten IN PLACE with the reserve adjusted to keep R.
- **Adding member N+1** (`append_MI3D`), in this order, so that the file is valid with the old content until the last step:
  1. write the new member, with its separators, at the end of the file;
  2. write the new `<hidden>` block of the container after it (the old one stays where it was, as unreferenced bytes);
  3. rewrite the header in place: `i3d(N+1)`, the summary recomputed, `header` pointing to the new block.

  Only step 3 is not atomic, and it is a few KB. If the header no longer fits in R, that append rewrites the whole file to a temporary one with a new reserve and renames it over the old one. With 8 KB and about 100 bytes per member line, about every 60 members.
- **Removing member n** (`remove_MI3D`): rewrite the header in place without its line (or with `<missing>` if it was the last). Its bytes stay until a compaction — **set to ZERO** since 2026-11-30 (the audit DF123: a removed member stayed whole in the file, its PatientID readable, until a compaction), after the header is rewritten. If the summary changes, its new `<folded>` block goes at the end and the old one is zeroed too; if it does not, the old one stays where it is.
- **One writer at a time** (2026-11-30, the audit FM123: two processes appending to the same `.mi3d` lost members and left tags pointing to another's data): append, remove, relabel and compact (and since 2026-12-28, the audit ZC101, also write, anonymize, edit and reorder, which besides hold the source's when it is another file) hold a lock, a file `<f>.lock` next to it opened without sharing (deleted when closed); another writer waits up to 30 s and then fails with `busy`. Readers do not lock.
- **Compacting** (`write_MI3D` on a container) rewrites the file without unreferenced bytes, with the hidden block last and a new reserve. It KEEPS the numbers and the holes; `'Renumber'` closes the holes.

### 14.5 Readers

| | list | open member n |
|---|---|---|
| MATLAB | `Rs = read_MI3D( f )` and `write_MI3D` (section 14.6), with `calllib` on `mi3d.dll` and `i3d.dll` | — |
| C | `mi3d.dll` (`mi3d_c.h`): `mi3d_open` / `mi3d_count` / `mi3d_present` / `mi3d_range` / `mi3d_tag` / `mi3d_entry_*` / `mi3d_header` (`i3d::Container` in C++) | `mi3d_range(m, n, &offset, &length)`, then `i3d_open_window(path, offset, length, nvars, names, values)` of `i3d.dll` → an `i3d_file`, as `i3d_open` |
| Python | `read_mi3d(path)` (`tests/read_i3d.py`), `MI3DFile` (`tests/i3d_ctypes.py`, over `mi3d.dll`) | `read_mi3d(path, n)` → as `read_i3d`, `None` for a hole |

A member is read through its WINDOW of the file: the C++ core opens the container, checks the member, and reads it as a file of `length` bytes that starts at `offset`. An `.mi3d` opened as an `.i3d` is `badMagic` (with a hint), and an `.i3d` opened as an `.mi3d` too.

Errors: `badMagic` (not `MI3D`), `badSubscript`, `badIndex`, `missingMember`, and those of the member itself.

MEASURED: `tests/check_mi3d.py` (both readers on hand-made containers: text, `<hidden>` and I3Db members, holes, `<missing>`, lines in any order, `@a+n`, `@a:EOF`, anything between members, crc, CRLF, a `<hidden>` part holding a member line, an empty container; and bad: the magic, every bad subscript, a repeated n, other descriptors, past the end, a member that is a `.mi3d`, a window that cuts the member's header or its binary, a bad crc; a Lazy member resolved from the container's folder) and `tests/check_mi3d.m` (the four MATLAB functions: members byte for byte, the summary, append and remove in place with the binary untouched, 12 members appended one by one through a full rewrite, compaction, `'Renumber'`, `lazyFolder`; and every container written, read by the DLL and by Python).

### 14.6 Writing from memory (decided 2026-11-06)

A container is written WITHOUT any intermediate `.i3d` on disk (the members of a study carry patient data: a temporary file is a copy that can be left behind). `mi3d.dll` has a writer with the API of the `.i3d` writer (`i3d_c.h`, section 9), each function `mi3d_*` instead of `i3d_*`, acting on the member in progress:

```
m = mi3d_new()
mi3d_add_stack( m , tag )            member 1 begins (tag: the comment of its line i3d(1))
mi3d_set_data / mi3d_set_Xgrid ... / mi3d_add_info_* / mi3d_add_comment / mi3d_set_thumbnail / mi3d_set_option / mi3d_set_variable ...
mi3d_add_stack( m , tag )            member 1 is encoded IN MEMORY, its data freed; member 2 begins
mi3d_add_hole( m )                   a number without member
mi3d_write( m , path )               the container, all or nothing
mi3d_free( m )
```

A member is encoded exactly as `i3d_write` would write it (the same `i3d::Writer`, `Writer::encode`), and its header is read from memory (`i3d::File` over bytes) for the summary and its dimensions. Container options, `mi3d_set_option` at any time: `Comment`, `Reserve`, `LazyKeep`; the others are the member's. The result is the same `.mi3d` as writing every member with `i3d_write` and putting them together with `mi3d_write_files` (the by-path writer, formerly `mi3d_write`) with the same tags. In memory there are only the members already compressed, and the stack being written.

MATLAB: `write_MI3D( DS(1:10) , fname )`, `write_MI3D( { R1 , R2 } , fname )`, `write_MI3D( { I1 , I2 } , fname )` (a cell can mix them), `'Comment'`. Each member goes through `write_I3D( S , callmi3d )`: the same conversion to R and the same calls as a `.i3d`, on the writer of `mi3d.dll`; its tag is `NNN.description (plane)`, as the first comment of its header. `mi3d_write_files` and `mi3d_append` take 7 and 8 arguments and cannot be called by `calllib` without thunk; MATLAB does not use them.

MEASURED (the 20 stacks of `exampleDICOMS`, as DICOMstacks, as Rs of `read_I3D`, as I3D, and a mixed cell of 4): `write_MI3D` gives a container byte-identical to the oracle (each stack written with `write_I3D` to a file, then `mi3d_write_files`), each member byte-identical to its `.i3d`, read back by `read_mi3d` (Python). The `.i3d` of `i3d.dll` are byte-identical before and after `Writer::encode`.

Reading, the same way: `[ Rs , tags ] = read_MI3D( f , ... )` gives a cell, one R per member (`Rs{n}` is member n, a hole is `[]`), with the options of `read_I3D`. `mi3d.dll` gives each member's range (`mi3d_range`), and `read_I3D( f , 'Window' , [offset length] )` reads it IN PLACE inside the container (`i3d_open_window`), without copying it anywhere; `R.filename` is the container. MEASURED (the 20 stacks of `exampleDICOMS`, `'Data'` `all`, `first` and `none`): each R equal to `read_I3D` of the `.i3d` written by `write_I3D`, but for `filename`; a hole is `[]`; no new file while reading.

### 14.7 Notes (decided 2026-11-07)

A writer may give each member a NOTE: comment lines, for people, in a block under the `i3d(n)` lines. Readers ignore it (they are comments); `mi3d_append`, `mi3d_remove` and `mi3d_compact` keep the notes of the members that stay (and renumber them with the member).

```
# -- series of each stack: number, description, time
#  i3d(1)    1  tfl_loc_multi_iPAT    10:02:11
#  i3d(18)  14  SA cine rest          10:31:40
#           15  ~                     10:32:05
```

- The block starts with `# -- <title>` whose NEXT line is `#  i3d(n)`; it ends at the first line that is empty or does not start with `#`. `#  i3d(n)` (at column 3) begins the note of member n; the lines after it continue it. The text starts at the same column on every line: after the longest `i3d(n)` of the block and two blanks, so a note keeps its own alignment.
- C: `mi3d_set_note( m , n , text )`, n a member already begun (lines separated by LF; NULL or "" removes it), n = 0 the title ("notes" when not given). Other control characters become blanks; empty lines and trailing blanks go.
- `write_MI3D` writes, for each member, its series from its `involvedSeries` (the rows of `allInvolvedSeries`, undoing the `~` of a `.i3d`): number, description (cut at 40 characters), time, and the date when the container has more than one; aligned across the container, with `~` where the description or the date repeats the line above within the same member. From DICOMstacks or from Rs of `read_I3D`, the same block. MEASURED (the 20 stacks of `exampleDICOMS`): the block from DICOMstacks equal to the one from Rs; members still byte-identical to `write_I3D`; after `mi3d_remove` of two members, `mi3d_compact` with renumbering and `mi3d_append`, the notes of the others are kept.

### 14.8 Editing: the edit script and the page operations (decided 2026-11-15)

What an editor (`csharp/MI3DEditor`, a `.mi3d` as a PDF and each member a page) needs, in the DLLs. Every operation writes all or nothing, and the result is read back and checked before it replaces the destination; data blocks are copied byte for byte, never decoded.

**The edit script** (`i3d_edit`, `mi3d_edit` on ONE member; `_preview` writes nothing): one order per line, on EXACT keys (with or without `info.`; a variable with its `$`); a line starting with `#` is a comment.

| order | |
|---|---|
| `set KEY = VALUE` | the value as the header writes it: texts `"..."` (`i3d_quote` makes one), numbers, or JSON `{...}` / `[...]` (section 7.1). An existing key is changed in its place and part (its continuation lines go); a new one is added, visible (a variable: hidden, and it must be ONE text) |
| `visible KEY` / `hidden KEY` / `remove KEY` | as in an anonymization profile |

A key takes at most one `set` and one other order; `set` and `remove` of the same key, an unknown order, a key that is not one, or a value that is not texts, numbers or one JSON object/array is `badScript`, with the line. The check after writing requires every `set` key to read back with exactly its value, and an `info.*` that reads (not an `error`). The report (`i3d_edit_report`, `mi3d_edit_report`): one line per key that changes, `member<TAB>key<TAB>from<TAB>to<TAB>value`, from/to `visible`, `hidden`, `removed` or `new`, and `value` when the value changes.

**The page operations** (`mi3d.dll`):

- `mi3d_reorder( src , dst , n , order , comment )`: the members in that order, each present member exactly once, numbered `1..n` like the pages of a PDF; holes disappear; tags and notes travel with their member.
- `mi3d_extract( src , n , dst )`: member n to an `.i3d`, byte for byte (what is between its `@a:b`).
- `mi3d_relabel( path , n , tag , note , comment )`: the tag and the note of member n (NULL keeps it; a note `""` removes it), in place when the header fits its reserve.
- `mi3d_edit( src , dst , n , script , comment )`: member n edited by a script; the other members, numbers, tags and notes as they were; the summary rebuilt.

A member that is Lazy with relative paths cannot go to a container or an `.i3d` in another folder (`lazyFolder`), as in `mi3d_anonymize`. MEASURED: `tests/check_edit.py` (39 checks: the script on an `.i3d`, eight bad scripts, relabel, extract, reorder with and without holes, edit of one member with the others byte for byte), with the reference reader.

---

## Changes

| date | change |
|---|---|
| 2026-12-28 | **After the audit of 2026-12-24**. The format does not change. Containers: write, anonymize, edit and reorder also hold the `.lock` (14.4), and nothing is written with more than 100 000 members. `<dicom>`: the path is refused as a network path also once substituted (section 4). The numbers of a `set` of the edit script are those of the reader (14.8): `nan` and `inf` yes, `0x10` no. The IDAT of a `<png>` is inflated at most to the size of its image. `i3dtool extract` does not replace a file that exists without `--overwrite`. `write_I3D` writes every field of `INFO.series` and `INFO.planes` (rows if there is one value per plane, otherwise JSON), and lists in LOST what it cannot. `AX`/`COR`/`SAG` within 0.02 rad in I3DExplorer, MI3DEditor and I3DShell, as DICOMstack |
| 2026-12-02 | **Round 5 after the audit of 2026-11-28**. A plane with no value in a per-plane list of NUMBERS (`series.SeriesNumber`, `planes.TriggerTime`, `planes.RescaleSlope` / `RescaleIntercept`) is written `nan`, not `""` (section 7; DF120); lists of texts keep `""`. `nan` / `inf` no longer turn a list of integers into reals (`7 nan 5`; section 7). Writer (C++): the final rename of a write (`.part<PID>_<n>` over the target) is first a POSIX rename (`FileRenameInfoEx`, Windows 10, NTFS), which replaces a target that another handle has open sharing the delete; then the usual retries (MI110). `convert_to_MI3D` keeps each 0-byte reserve open, shared only for deleting, while its study is converted (on a volume with the POSIX semantics), so no other process can open it and leave it behind (MI110; if the DLL still cannot replace it, the reserve is closed and the study written again, with the warning `convert_to_MI3D:reserveHeld`); the child of the compiled CLI watches its parent (a timer every 0.2 s and every step of its progress) and, when the parent is killed, removes what it left and terminates itself (MI102). No change of version |
| 2026-12-01 | **Round 4 after the audit of 2026-11-28 (the owner's decisions of 2026-12-01)**. `registration.target` and `registration.transformation`, optional, in an `.i3d` and in the header of a `.mi3d` (section 3.3; DF104): `world_target = Reg_mi3d · Reg_i3d · A · [X;Y;Z;1]`, not applied by the readers, kept by everything that rewrites a header, covered by `headercrc`; no mechanism of critical keys (an unknown key is still ignored). The hidden header (I3Db) and a `<folded>` block at most **16 MiB** inflated (1.1, 1.2; DF109; before 64 MiB). A block of a jpegls type that JPEG-LS cannot encode or that comes out bigger than raw is written in zlib (section 9; DF110). `info.*`: `i3d_add_info_text` / `_rows_text` double the `$` themselves, new `i3d_add_info_template` / `_rows_template` for texts with `$VARIABLES$`; `nan`, `inf`, `-inf` allowed; numbers read as doubles (sections 2, 7, 9; DF120). `i3dtool anonymize --outdir D --overwrite` (GUIDE; FM104). No change of version |
| 2026-11-30 | **Round 2 after the audit of 2026-11-28 (the owner's decisions of 2026-11-30)**. `headercrc` (section 2): the CRC-32 of the normalized text of the header on its last line, written by every writer; a reader that finds it does not match reads the file all the same and WARNS (`i3d_header_crc`, `read_I3D:headerCRC`, `warnings.warn`, C# `HeaderCrc`); `i3dtool verify` fails on it and `i3dtool reseal` redoes it; also in the header of a `.mi3d` (FM115). The numbers of an `info.*` are integers or reals by the VR of the attribute, `info.SeriesNumber = 7`, `TriggerTime = 40.0`, and the writer's C API gains `i3d_add_info_integers` / `i3d_add_info_rows_integers` (and `mi3d_`); `i3d_add_info_rows_numbers` now always writes reals (MI122). `write_I3D` gives back identical what is not a DICOM attribute, by a JSON `{"matlab":...}` that `read_I3D` decodes, and writes each `info.*` in its own `try` (MI106). Sections 7 and 9 describe what `write_I3D` writes: one row per plane, the per-plane keys, and the attributes it does not leave out (MI123). Anonymize: `SeriesDescription` and `StudyDescription` are not anonymized by the `e11` profile; a profile that hides or removes a value clears the comment of the first line and the tag of a member that show it (FM101); an old hidden block that was not the first of the binary is zeroed (FM111) |
| 2026-11-30 | **After the audit of 2026-11-28 (the owner's decisions of 2026-11-30)**. Format: the magic is `I3D01` / `I3Db01` (I3Db: binary at `14 + L`), readers still accept `I3D` / `I3Db` (DF102); `<hidden>` is now `<folded>`, `<hidden>` still read (DF107); an optional `crc0` of the bytes as stored, written by default by the C++ writer (DF106); `shuffle` for `<zlib>`, used by the writer for every type of more than one byte, zlib at level 6 (DF111); the type `logical` (DF112); a `<dicom>` path is `"$DICOMDIR$/..."` inside `$DICOMDIR$`, `outsidePath` otherwise (DF127, FM118); the thumbnail at most 50 frames (DF126); a header without control characters, keys of at most 1024 characters, at most 2^22 entries; a hidden header or `<folded>` block at most 64 MiB inflated; a container at most 100 000 members; texts: X Y Z in mm, T an array whose meaning is the application's (DF118), data raw and the rescale kept in `info.*` / `planes.*` (DF119), what `write_I3D` shows by default (DF121), what "only the start" means (DF103), save a header as UTF-8 (GUIDE.md, DF101). Readers (C++, Python): zlib by pieces (over 4 GiB) and its stream must take the whole block, `fill` up to 2^64−1 in uint64, `+-5` refused, 32-bit `<dicom>`, DICOM sizes checked before decompressing, the opening linear in the entries and blocks, NULL out-pointers in the C API are `badInput`, the Python reference reads a file without imagecodecs unless it needs JPEG-LS (the thumbnail is lazy, DF130). Writer: CharLS with room (noise of full range), a key given twice is `badInput`, the file is read back before it is renamed, grids over 2^24 refused, `num2str` from `std::to_chars` (the shortest, as Python repr), the temporary `.part<PID>_<n>` and the rename retried, `$DICOMDIR$` compared without case on Windows, `i3d_quote` doubles `$`. Containers and edits: a lock, removed members zeroed, `lazyFolder` also for `i3d_anonymize` / `i3d_edit` / `i3d_rewrite` / `i3dtool extract`, regex errors of a profile are the file's. `i3dtool verify` block by block, `i3dinfo` with wide arguments and strict options. MATLAB: per-plane and Enhanced rescale, texts with control characters as JSON and without strtrim, `logical`, the RGB thumbnail of one instant `{r c 3 1}`; `convert_to_MI3D`: the CUT of `-info` in the REPORT, repeated SOPInstanceUID (`repeated`), long output paths shortened, an outdir that cannot be listed, a reserve that cannot be deleted (`reserve`); the CLI: `--dicomchild-serve` for `-safe` in the `.exe`, a guardian process (the child dies with the parent; Ctrl+C leaves nothing behind), what was really removed after a crash. Tests: `check_writers.m`, `run_all.m`, boundary cases in `check_invalid.py`; Python in `%USERPROFILE%\.venvs\i3d` |
| 2026-10-13 | first draft; converted from `SPEC.txt` to Markdown |
| 2026-10-13 | **I3Db: the inflated size N removed from the preamble.** It was `"I3Db" \| L \| N \| hidden`, binary at `20 + L`; it is now `"I3Db" \| L \| hidden`, binary at `12 + L`. The zlib stream must take exactly L bytes. N bought nothing that zlib's Adler-32 does not, and a reader had to trust it before checking anything. Files written before this change do not open; the ones in `tests/out_piechnik_mix` were converted |
| 2026-10-13 | open items 14–18 and section 13 added from the audit |
| 2026-10-13 | writer: `info.*` by default is EVERYTHING common to the stack (patient identifiers and every UID/ID included), in blocks like the DICOMstack display; person names as `"Family^Given"`; `info.PlaneName`; skipped attributes say why. The rotation comment of `transform` in prose, without the translation |
| 2026-10-13 | open item 19 |
| 2026-10-13 | audit fixes in the readers (section 13); JPEG-LS DICOM decoded by the bundled CharLS; new tests `check_invalid.py`, `check_dicom_fixtures.py` |
| 2026-10-13 | **the canonical form (section 9)**: readers keep the general grammar; writers must produce one form — complete subscripts, `transform` always 12 numbers, only `@a:b`, the encoding fixed by type (jpegls for 8/16-bit integers, zlib otherwise, dicom with Lazy), thumbnails as one grey PNG with the frames side by side. `<png>` is no longer reserved: decoded by the bundled lodepng. `write_I3D` loses its encoding argument |
| 2026-10-13 | the string-list literal; `info.series.*` and `info.planes.*` (open item 19 decided); section 10 regenerated with the final writer |
| 2026-10-13 | **`order` removed from the format** (readers too): the bytes of a block are always column-major `i j k t c`; an `order` option is `badDescriptor` |
| 2026-10-13 | canonical PNG thumbnails carry only IHDR, IDAT, IEND (imwrite's tIME made two writes of the same image differ) |
| 2026-10-13 | **the header is UTF-8** (open item 1); **one rescale per stack**, the per-block `rescale` option removed (a writer refuses a stack whose rescale varies); **the first frame** as the one partial read (5.7: C API, MATLAB, Python); per-series and per-plane lists ONE VALUE PER ROW, each with its series / its block of data in a comment |
| 2026-10-14 | **the `crc` is of the DECODED bytes**, no longer of the bytes in the file (section 4); a `<dicom>` block carries one (open item 4 decided); `<missing>` takes none; **the canonical form has a crc on every block and every aux**, and `write_I3D` loses its `'CRC'` option. Files written before this change with a crc on a compressed block (zlib, jpegls, png) now fail with `badCRC`: the ones in `tests/` were rewritten |
| 2026-11-03 | **`i3d_set_variable( w , name , value )`** replaces the writer's `DicomDir` option: it writes `$NAME$ = "value"` (any name of `[A-Za-z0-9_]`, always in the hidden part), with or without Lazy; with Lazy, `DICOMDIR` is the root of the references (not given: the common root). So an `info.*` can cite a variable, e.g. `info.planes.Filename = "$DICOMDIR$/x.dcm"` (one row per plane, `exampleDICOMS/my_export_to_i3d.m`). Variables are still replaced only inside descriptor paths: in an `info.*` value `$DICOMDIR$` is text, for the caller to resolve |
| 2026-11-03 | **`thumbnail` is a key of its own; `aux.*` is gone**: the file says `thumbnail = <png uint8 {..} @a:b crc ..>` (section 7), uint8 grey, one per file. `aux.NAME` is no longer part of the format (an unknown key, ignored). The reader's C API `i3d_aux_count/name/shape/type/read` becomes `i3d_thumbnail_shape( f , &ndims , dims )` (ndims 0: no thumbnail) and `i3d_thumbnail_read( f , out , nbytes )`; C# `AuxNames`/`ReadAux` become `ReadThumbnail()`; Python `I['aux']` becomes `I['thumbnail']` |
| 2026-11-03 | **one thumbnail, `aux.thumbnail`**: the writer's `i3d_add_aux` is replaced by `i3d_set_thumbnail( w , data , type , ndims , dims )` (uint8 grey, otherwise `badInput`; given again, it replaces the first); `write_I3D` writes `I.INFO.thumbnail` and `read_I3D` gives it back there. DICOMstackCollect makes only that one by default (`'thumbnailIJK'` for the three views; `'onlyK'` is gone). Readers still read any `aux.NAME` |
| 2026-11-05 | **the tests, back on the current API**: `check_roundtrip.m` rewritten over the DLL's writer (`calllib`), with RGB thumbnails, `info.*` read by the three readers (`$$`, a `$DICOMDIR$` path, a lone `$`), determinism, `i3d_rewrite` text ↔ I3Db and a path of 300 characters; `dll_selftest.m`, `check_num2str.m` (`i3d_num2str`) and `check_dicom.m` on `read_I3D`; the MATLAB tests of what is gone (`check_mi3d.m`, `try_*.m`, `convert_study.m`, `probe_jpll.m`) removed. The Python reference gives `I['info']` / `I['info_errors']` as the DLL (section 2: variables in `info.*`), `i3d_ctypes.py` binds `i3d_info_*`, C# gains `Info` / `InfoErrors`, and `tests/make_cs_refs.py` (the lost `make_refs.py`) makes the C# tests run again: 2 392 checks. Section 7: only `PatientName` is written as `Family^Given`; the other person names go by `uneval` |
| 2026-11-05 | **variables are replaced in the strings of `info.*` too** (section 2), with the same rules as in a path: `$$` is a literal `$`, and a lone `$` or an undefined variable is `badVariable` for THAT info (the file still opens). `info.planes.Filename = "$DICOMDIR$/x.dcm"` reads as the real path, also with a `$DICOMDIR$` given at open. `write_I3D` writes every `$` of an info string as `$$`. Files written before with a `$` in an info string read that info as an error. The reader's C API gains `i3d_info_count/key/type/length/numbers/text` (type `numbers`, `text`, `other` or `error`), so a caller no longer parses `i3d_entry_value`. MEASURED (the 626 info strings of `exampleDICOMS` against an independent decoder; synthetic `$$`, lone `$`, undefined variable, `i3d_open_vars`) |
| 2026-11-05 | **MATLAB without thunk**: `matlab\` holds `i3d.dll` and `i3d_proto.m` only; the prototype calls the DLL with calltype `cdecl` (not documented by MathWorks for 64 bits; MEASURED on R2022a). calllib then takes at most 6 arguments, so `i3d_add_info_rows_numbers` loses `integer` (all-integer rows are written as integers) and `cpp\matlab_proto.m` fails the build if a function takes more. The reader's `i3d_grid_length/copy( f , axis , ... )` become `i3d_Xgrid_length( f )` / `i3d_Xgrid_copy( f , out , n )` and the same for Y Z T |
| 2026-11-05 | **`write_I3D` also takes a struct R** like the one of `read_I3D` (section 9.1): a DICOMstack or an `@I3D` is first converted to an R, and the R is written; `planes.Filename` holds absolute paths and the writer puts them under `$DICOMDIR$`, the common folder of all of them. The info written from a DICOMstack is the same as before (MEASURED: the entries of the 20 stacks of `exampleDICOMS`), and `write_I3D( read_I3D( f ) , g )` gives `f` byte for byte; `PlaneName` goes to `INFO.PlaneName` (an info), and the first comment takes it from there |
| 2026-11-15 | **Editing, for the MI3D Editor** (section 14.8): the edit script (`set`, `visible`, `hidden`, `remove`) in `i3d_edit` / `mi3d_edit` with `_preview` and `_report`, `i3d_quote`, and the page operations `mi3d_reorder`, `mi3d_extract`, `mi3d_relabel` (i3d.dll 71 functions, mi3d.dll 52). `csharp/I3D/MI3DEdit.cs` wraps them; `csharp/MI3DEditor` is the editor (pages with thumbnails, drag to reorder, insert, extract, delete, attributes, tag and note, the 3-D navigator of I3DExplorer, anonymize), on a working copy saved with `mi3d_compact`. Tests: `check_edit.py` (39) and the earlier suites pass; the editor driven by `--script` (move, relabel, edit, delete, insert, extract, save) gives a `.mi3d` that the reference reader reads with the pages in the new order, the edits, the note, and the original file untouched |
| 2026-11-14 | **JSON values in `info.*`** (section 7.1): `info.KEY = {...}` or `[...]`, without quotes; `i3d_add_info_json` / `mi3d_add_info_json` (the DLL has 67 functions); read as `"other"`, the raw value, so no reader changed. `write_I3D` writes in the DICOM JSON Model (`dcmjsonencode`, `dcmjsondecode`, `dcmjsondict`, in `matlab/`) what went through `uneval`, when it comes back identical; `read_I3D` decodes it. Tests: `check_invalid.py` (81), `check_mi3d.py`, `check_anonymize.py` (8 files, two with JSON values) and `check_roundtrip.py` (94) pass; a `.i3d` and a `.mi3d` with a sequence, an empty person name and one with accents, `#` and quotes give the variables back identical through `read_I3D` / `read_MI3D` and the `.mi3d` summary, and `i3dtool anonymize` moves the JSON lines intact |
| 2026-11-07 | **`convert_to_MI3D` study by study**: the headers of all files read once (`DICOMheader` with `requiredDICOMheader`), grouped by `StudyInstanceUID` exactly, and one `DICOMstackCollect` per study (no re-reading), written as soon as it is collected; a study that fails is counted and the rest go on; a study already in `outdir` (same `StudyInstanceUID`) is skipped, so a run can be resumed; the `REPORT` of `DICOMstackCollect` is returned (third output) and summarised; options also loose (`'t01'`), and `'DropRepeated'`, `'Exclude'`, `'Safe'` (one child MATLAB for all studies), `'Overwrite'`; the same in the CLI. MEASURED on `exampleDICOMS` (`t01`): the same 3 `.mi3d` as before, the data identical; only `INFO.xR` of 3 members is written differently (the same numbers: the signs of zeros, from the file that represents the stack). A second run writes nothing and skips the 3 |
| 2026-11-07 | **after the audit**: the thumbnail's `{shape}` is checked for overflow and capped at 2^31 bytes in `i3d_thumbnail_shape` and `i3d_thumbnail_read` (section 7; a hostile file overflowed the heap), also in the reference reader; the `.mi3d` writer turns control characters of the comment into blanks and refuses a header that is not UTF-8 before writing (section 14.1; a comment with LF or a Latin-1 tag broke a valid container in place); `read_I3D` gives keys MATLAB cannot nest flat, without overwriting (section 9.1); `convert_to_MI3D -t01` with a stack without thumbnail. `cpp/build/` out of git (1685 files, 129 MB; rebuilt by `build_dcmtk.bat` + `build.bat`); `matlab/*.dll` stay. Tests: `check_invalid.py` (81 cases) and `check_mi3d.py` (comment, tag, notes and `mi3d_set_note` through the C API) |
| 2026-11-07 | **ParaView reader** (`paraview/I3DReader.py`, ParaView 6.2): `.i3d` and `.mi3d` from File > Open, over the DLLs. MEASURED: the 92 files of `tests/out_roundtrip`, the 3 members of the C# `container.mi3d` and the 20 members of a `.mi3d` of `exampleDICOMS` read through ParaView against the reference reader: `data` bit for bit at the last instant, world coordinates to 1.4e-14 mm (synthetic) and 6.7e-5 mm (DICOM, as `vtkImageData`: 8.5e-5 of the spacing), time steps and `info.*` keys the same |
| 2026-11-07 | **C# reads `.mi3d`**: `MI3DFile` (`Open`, `Count`, `Present`, `Range`, `Tag`, `Member`, `Entries`, `Header`) over `mi3d.dll`, and `I3DFile.OpenWindow` (`i3d_open_window`); `make_cs_refs.py` adds a `container.mi3d` (three references and a hole) and the C# tests read each member against its reference. `convert_to_MI3D.exe`, and `GUIDE.md`, a user guide of the format |
| 2026-11-07 | **notes in a `.mi3d`** (section 14.7): `mi3d_set_note( m , n , text )`, a block of comment lines under the `i3d(n)` lines, kept by append / remove / compact; `write_MI3D` writes the series of each member (number, description, time) from its `involvedSeries`, with `~`. `write_I3D` returns the R it writes; `series.SeriesNumber` with some planes without it is written as text rows with `""` in the holes (all of them without it: not written), instead of being lost with a warning. `convert_to_MI3D( folder )`: one `.mi3d` per patient and study |
| 2026-11-27 | **`convert_to_MI3D` after the audit (MI cards)**: a stack with a slice not read whole (`pixel`: truncated or missing PixelData, which used to be written as zeros) or without I3D is not written, and the rest of the study is (`REPORT` `'stack'`); what `write_MI3D` could not write is returned (`lost = write_MI3D(...)`, `[R,lost] = write_I3D(...)`) and is `REPORT` `'metadata'`; both count in `failed`. `T` of a multi-instant stack is its TriggerTime (3.2) and `planes.TriggerTime` is written. A non-`Private_` numeric `info.*` of 200 values or more is written (it was dropped silently). `Exclude` looks only inside the folder; an empty name is ignored; `*.mi3d.part<PID>` is not read. The CLI: exit code 3 when nothing was converted, what was not converted to stderr grouped by reason, `-report FILE`, `-h` with every option (alone), `--`, `-threads` 1..1024 checked before anything, `-version`, `DefaultCharacterSet` restored, warnings without their MATLAB stack. `build_convert`: a manifest (SHA-256 of every file outside MATLAB, also inside the `.exe`), refuses `libraries\scratch` unless `'Scratch', true`, fails if a file changes while compiling. `build_dist`: the MATLAB folder through an environment variable (a path with `'`), and `build_dist_check.ps1` at the end (exit 1 if `dist\` is not its sources). Test: `tests/check_convert_cli.m` |
| 2026-11-27 | **`convert_to_MI3D`: one `.mi3d` per person and study, nothing skipped**: grouped by `PatientID` + `PersonHash` (`DICOMstack.personOf`) and `StudyInstanceUID` (a readable file without one: `MissingStudyInstanceUID`); the input can be a `.dcmz` or a `.zip`; `outdir` defaults to the current folder. A study already in `outdir` is no longer skipped and `-overwrite` is gone: an existing name gets `_`, then `__`... Each `.mi3d` is reserved with 0 bytes (`FileMode.CreateNew`) when its study starts, and removed if nothing is written. The compiled CLI without `-safe` runs the conversion in a child of itself and, if MATLAB dies, says so, removes the reservation and asks for `-safe` (exit code 4). Tests: `check_convert` (second and third runs, `.dcmz`/`.zip` input, no outdir, no UID, two people in one study, the reservation), `check_convert_cli` |
| 2026-11-07 | **the reader reads from any source**: `i3d::Source` (`size`, `read( off , p , n )`) and `File( src , name , overrides , base , size )` / `Container( src , name )` in the C++ API; the bytes in memory (`File( bytes , name )`) are one more Source. For the thumbnails of Windows Explorer (`preview/I3DShell.dll`), which get an `IStream` and not a path, and read only the header and the thumbnail of a 900 MB `.mi3d`. The C API does not change. Tests: `check_invalid.py` 81/81, `check_mi3d.py` |
| 2026-11-06 | **`read_MI3D`** (section 14.6): a cell of Rs, one per member, each read in place by `read_I3D( f , 'Window' , [offset length] )` (`i3d_open_window`) from the range of `mi3d_range`; no DLL changes. MEASURED: equal to `read_I3D` of each `.i3d` on the 20 stacks of `exampleDICOMS` |
| 2026-11-06 | **writing a `.mi3d` from memory** (section 14.6): `mi3d.dll` gains a writer with the API of the `.i3d` one (`mi3d_new`, `mi3d_add_stack`, `mi3d_set_*` / `mi3d_add_*` as `i3d_*` on the member in progress, `mi3d_add_hole`, `mi3d_write`); the by-path `mi3d_write` becomes `mi3d_write_files`. In C++, `Writer::encode` (the file in memory) and `File` over bytes. MATLAB: `write_MI3D` (DICOMstacks, Rs or I3D), through `write_I3D( S , callmi3d )`; `build.bat` copies `mi3d.dll` and its `mi3d_proto.m` (no thunk) to `matlab\`, and `buildI3Dlibrary` rebuilds both. MEASURED: byte-identical to writing each `.i3d` and joining them, for the 20 stacks of `exampleDICOMS` as DICOMstacks, Rs and I3D |
| 2026-11-06 | **`write_I3D` audited** (section 9.1): a struct or a cell (a DICOM sequence, a person name) is written by `uneval` again when it takes less than 10 kB; control characters in every text become ` | `; `involvedSeries` with one series and `series.*` / `planes.*` without `planeIdx` are written (they were lost without a word when rewriting a `read_I3D`); a plane without DICOM is `""`, not `"$DICOMDIR$"`; an R without `PlaneName` writes. `read_I3D` gives `series.planeIdx` / `planes.planeIdx` and the texts of `series.*` / `planes.*` as a cell also with one plane. MEASURED: `write_I3D( read_I3D( f ) , g )` byte-identical on the 20 stacks of `exampleDICOMS`, and the same entries as the previous `write_I3D` plus `PlaneName` and the common `Series*` |
| 2026-11-04 | **RGB thumbnails**: `thumbnail = <png uint8 {rows cols 3 frames}>`, ONE 8-bit RGB PNG with the frames side by side (sections 4, 7, 9); `i3d_set_thumbnail` takes uint8 `{rows cols 3 frames}` and the readers (C++, Python) give it back. Grey thumbnails are unchanged. MEASURED (`tests/dll_selftest.m` and a roundtrip of `{r c}`, `{r c 1 f}`, `{r c 3}`, `{r c 3 f}`) |
| 2026-11-04 | **long paths on Windows**: the C++ core opens, renames and deletes a path of 200 characters or more through `\\?\` (absolute), so `MAX_PATH` (260, with the `.partNNNN` temporary of the atomic write) no longer cuts it. MEASURED (335 characters absolute, 254 relative) |
| 2026-11-03 | **no version in the magic**: the first line is `I3D` (`MI3D` for the container), optionally with a comment; `I3D 0.1` and anything else after the magic is `badMagic`, so files written before are no longer read (section 1, open item 12) |
| 2026-11-03 | **no first-line comment by default**: the writer writes `I3D  # text` only for an `i3d_add_comment( w , sprintf('\btext') )` given before any piece, and adds nothing to it (the size of data and the default `i3d <date>` are gone); the option `Comment` of `i3d_set_option` is gone |
| 2026-11-03 | **`rescale` and `window` removed from the format** (section 6): no keys, no `i3d_set_rescale` / `i3d_set_window` / `i3d_rescale` / `i3d_window`, no `Rescale` / `Window` in C#, no `INFO.rescale` / `INFO.window` / `ImageTransform` from `read_I3D`. A `rescale` or `window` line in an older file is an unknown key, ignored. `write_I3D` writes the DICOM's Rescale*/Window* to `info.*` like any other attribute, and `write_I3D:rescaleNotCommon` is gone |
| 2026-10-30 | **the writer hides per entry, nothing else**: `i3d_add_info_*( … , visible , … )` with 1 (visible) or 0 (hidden part); the options `Visible` and `HideKeys` of the C API, and `write_I3D 'HideKeys'`, are gone. What reading data needs is always visible, `$DICOMDIR$` always hidden; the titles and comments of the info section go with the entry that follows them. `i3d_add_comment( w , text )`: the line above the next piece given, or with a leading backspace at the end of the line of the last one. `i3d_set_Xgrid` … `i3d_set_Tgrid` replace `i3d_set_grid` |
| 2026-10-25 | **one writer, in C++** (`cpp/i3d_write.cpp`, `i3d::Writer`, its C API in `i3d_c.h`): what `write_I3D.m` did -- the canonical form, the hidden part, Lazy references with their verification, I3Db, hide/show (`i3d_rewrite`) -- is now in `i3d.dll`; the container's writing (`mi3d_write`, `mi3d_append`, `mi3d_remove`, `mi3d_compact`) and reading, in a second DLL, `mi3d.dll`; `i3d.dll` opens a member by its window (`i3d_open_window`). **No MEX**: MATLAB loads the two DLLs with `loadlibrary` and calls them with `calllib`; its `.m` only translate an `@I3D` and its DICOMstack. MEASURED (233 files written both ways from the same `@I3D`, synthetic and the 9 series of `exampleDICOMS`, every option): the same header up to the offsets, the data blocks (zlib, jpegls) byte for byte, the same decoded content; only the thumbnails' PNG bytes differ (lodepng, not imwrite). The DLLs are built with `/DNDEBUG` (without it CharLS was 1.6× slower) |
| 2026-10-24 | **section 14: the container `.mi3d`**: `i3d(n) = <i3d @a:b>`, members by number with holes, a summary `info.*` (an I3Db member hides all its own), its `<hidden>` block always last, a reserve in the header to add and remove members without rewriting the file. Implemented: `write_MI3D` / `append_MI3D` / `remove_MI3D` / `read_MI3D`, `i3d::Container` and its C API, `read_mi3d` in Python; the C++ core reads any file through a window. Tests `check_mi3d.py`, `check_mi3d.m`. The Python reader now checks that a `<png>` aux is inside the file (a PNG cut before its IEND decoded anyway) |
| 2026-10-24 | **by default, all the data blocks and the `aux.*` stay visible**: the hidden part holds the `info.*` that are not in `'Visible'` (with their titles and comments) and `$DICOMDIR$`. Section 10 regenerated |
| 2026-10-24 | **the obfuscation changes** (sections 1.1, 1.2): the zlib stream is REVERSED before the XOR, and Knuth's multiplier is gone. Each with its own constants: I3Db `0x5C2D8F1B` / `0x49334462` (`"I3Db"`), the `<hidden>` block `0x7A3F5C29` / `0x68696464` (`"hidd"`). Files written before do not open: the 26 I3Db files in `tests/` were converted (same zlib stream, re-obfuscated; binary untouched) |
| 2026-10-23 | **the default canonical file has a hidden part**: only what a viewer needs to start (grids, transform, rescale, window, the first instant) and 10 `info.*` stay visible (`write_I3D 'Visible'`, `'all'` to turn it off); the `<hidden>` block is FIRST in the binary section with a gap of 0–31 bytes. Layout for every file: the size of data in the first line's comment, the description of `transform` in comment lines below it, a blank line before `info.*` and one before `---`. Section 10 regenerated from a real cine |
| 2026-10-23 | **a hidden PART of the header** (section 1.2): `header = <hidden @a:b>`, encoded like I3Db, read as if written in its place; it combines with I3Db, and the dump of the header does not show it. `write_I3D 'HideKeys'` |
| 2026-10-23 | **a literal `$` in a path is `$$`**; a lone `$` is `badVariable`; a variable's value is literal (section 2). **The file starts with exactly `I3D 0.1` / `I3Db`** (section 1). Subscripts are digits only and never empty; `frames` is dicom only, 1 ≤ a ≤ b. The two readers now agree on the 16 cases where they diverged (`check_invalid.py`): the DLL no longer accepts `1:-1`, `data()`, `frames 0:0`, `<png>` as data or invalid UTF-8 (surrogates, overlong); the Python reader no longer misreads `{…}` inside a path, accepts a non-finite grid, a repeated key, two types, a bad `rescale`/`window`, an aux raw of the wrong length or 257 copies of a block |
| 2026-10-23 | **`( )` on an UNKNOWN key is ignored** (section 2; on a known key other than data it is still `badHeader`): forward compatibility for arrays assigned in blocks. **A grid has at most 2^24 values** (3.1). Readers: a block, an I3Db header and a PNG are checked against the size of the file (and a zlib block against 1032:1) BEFORE any allocation; `i3d_open(NULL)` is `badInput`, not a crash |
| 2026-10-14 | **a `<jpegls>` block holds whole i,j planes** (any k, t and component range), stacked in ONE image of ni × (nj·planes), at most 65535 rows (open item 6, its jpegls part, decided); the canonical form blocks jpegls like zlib — the first instant in one block, the rest in the fewest. Old files (one plane per block) stay valid. The files in `tests/` were rewritten |
