# Header layering

Status: built 2026-11-30, enforced by `tools/check_layers.py` before every build.

## The rule

- Every library is in one layer, and is named `lib/<layer>_<name>` so that the layer is in plain sight.
- A **header** may include headers from lower layers, any lower layer, and the definitions headers of its own layer.
- A **source file** may include headers from its own layer and lower layers.
- `src/` is above every layer.
- External code is below layer 0: the Arduino core, M5, the standard library and Regexp. Any layer may include it. ERFA is vendored as `0_erfa`; its insides are not checked.
- Quotes are for a header of the same library, angle brackets for every other.

### Definitions headers

Each library may have one **definitions header**, named `*_types.h`, which the headers of its layer may include. It is the half-step under the layer. It includes lower layers only, and holds only what compiles away:

- allowed: `#define`, `constexpr` values and functions, `typedef` (function signatures too), plain `struct` and `enum` data with default values, `static_assert`;
- not allowed: classes, templates, `extern` variables, function prototypes backed by code elsewhere, other function bodies.

There are two today: `basic_types.h` for layer 0 and `stars_types.h` for astronomy.

### Why it holds

A header includes only lower layers, or a definitions header that itself includes only lower layers. Every include path therefore goes down, at the latest after one step sideways into a definitions header, so a cycle cannot form. That rules out the failure that circular includes cause, where an include guard hides a type and the build fails.

In the diagrams below, arrows run from the header that is used to the file that uses it.

## The layers

```mermaid
flowchart TD
    subgraph L0[layer 0: foundation]
        subgraph l0f[0_foundation]
            bt["basic_types.h (definitions)<br/>Vector3D, position_coords, position_p, ..."]
            vector["vector.h<br/>arithmetic on Vector3D"]
            ang[angles.h]
            log[logging.h]
        end
        subgraph l0e[0_erfa]
            erfa[erfa.h]
        end
    end
    subgraph L1[layer 1: earth and files]
        subgraph l1g[1_geodesy]
            geo[geodesy.h]
        end
        subgraph l1r[1_records]
            rec["records.h<br/>FileRecord, HeaderRecord, LineRecord,<br/>UbxChecksum, file types"]
        end
    end
    subgraph L2[layer 2: stores and screen]
        subgraph l2p[2_persistence]
            pers["persistence.h<br/>PersistenceRecord, save_persistence,<br/>get_now / set_now / load_now"]
        end
        subgraph l2i[2_index]
            idx[index.h]
        end
        subgraph l2s[2_screen]
            scr[screen.h]
        end
    end
    subgraph L3[layer 3: calculation]
        subgraph l3a[3_astronomy]
            st["stars_types.h (definitions)<br/>body ids, almanac_t, observation_t, fix_result_t"]
            eph["ephemeris_files.h<br/>made by the PC scripts"]
            obs["observation_files.h<br/>observations, intercepts, fixes"]
            res[result_log.h]
            bidx[body_index.h]
            scalc[stars_calc.h]
            sfix[stars_fix.h]
        end
        subgraph l3n[3_navigation]
            calc[calculations.h]
        end
    end
    subgraph L4[layer 4: astronomy screens]
        subgraph l4u[4_astro_ui]
            sui[stars_ui.h]
        end
    end
    subgraph L5[layer 5: menus]
        subgraph l5m[5_menu]
            wiz[wizards.h]
            men[menus.h]
        end
    end
    main([src/main.cpp])

    bt --> vector
    bt --> geo
    bt --> rec
    log --> rec
    rec --> pers
    geo --> pers
    rec --> idx
    geo --> scr
    log --> scr
    bt --> st
    st --> eph
    rec --> eph
    st --> obs
    rec --> obs
    st --> res
    rec --> res
    idx --> bidx
    st --> scalc
    st --> sfix
    scr --> calc
    scr --> sui
    idx --> sui
    res --> sui
    scr --> wiz
    scr --> men
    L5 --> main
```

Within a layer, only definitions headers are included by headers: `vector.h` includes `basic_types.h`, and the astronomy headers include `stars_types.h`. Beyond that, only source files use their siblings: `stars_fix.cpp` uses `stars_calc.h` and the three file headers, `stars_calc.cpp` uses `ephemeris_files.h`, and `body_index.cpp` uses `ephemeris_files.h` for the catalogues.

### What moved, and why

| What | From | To | Why |
|---|---|---|---|
| `vector.h`, `basic_types.h`, `logging.h` | `basic_types` | `0_foundation` | Foundation |
| `angles.h/.cpp` | `posang` | `0_foundation` | Depends on nothing; used by astronomy |
| `Vector3D` (the struct) | `vector.h` | `basic_types.h` | A basic type. Its arithmetic is code, and stays in `vector.h` |
| `position_coords`, `position_p` | stay in `basic_types.h` | | Plain data, now that `Vector3D` is defined there |
| `geodesy.h/.cpp` | `basic_types` | `1_geodesy` | |
| `FileRecord`, `HeaderRecord`, `LineRecord`, `UbxChecksum`, `FILE_TYPE_*`, `checksum.cpp` | `persistence.h` | `1_records/records.h` | The index, the persistence record and the astronomy files all build on it; it needs no geodesy |
| `PersistenceRecord`, `save_persistence` | `persistence` | `2_persistence` | |
| `get_now`, `set_now`, `load_now`, `save_now` | `stars_calc` | `2_persistence` | The clock is a value in the record. The wizards no longer need astronomy |
| `index.h/.cpp` | `indexing` | `2_index` (with a `src/` folder) | |
| `screen.h/.cpp` | `screen` | `2_screen` | |
| `stars_base.h` | `basic_types` | `3_astronomy/stars_types.h` | Astronomy's definitions header |
| `fix_result_t` | `stars_fix.h` | `stars_types.h` | So that the result log can store it without including a sibling |
| `stars_calc`, `stars_fix`, `stars_persistence` | `astronomy` | `3_astronomy` | |
| `stars_persistence.h/.cpp` | `3_astronomy` | `ephemeris_files`, `observation_files`, `result_log`, `body_index` | One header and source per file family, each with its own paths. `ephemeris_files` holds exactly the files the PC scripts make, ready to be generated from a shared definition |
| `calculations.h/.cpp` | `posang` | `3_navigation` | Dead reckoning screens and the course offset |
| `stars_ui.h/.cpp`, `stars_test.cpp` | `astronomy` | `4_astro_ui` | |
| `wizards`, `menus` | `menu` | `5_menu` | The composition root of the menu tree |

Some things stayed where they were:
- `compute_julian_date` stays in astronomy, because only the almanac uses it.
- `DEFAULT_SHAPE_RATIO_THRESHOLD` stays with the persistence record, as the default of a stored setting.
- The `constexpr` body id functions (`SOLAR()`, `IS_STAR()` and so on) stay in `stars_types.h`. They define the encoding of a body id. Moving them out would take the body constants built from them along, and would need a library of its own in layer 2.

## Enforcement

`tools/check_layers.py` runs before every build (`extra_scripts = pre:` in `platformio.ini`), or on its own: `python tools/check_layers.py`. On a violation it fails the build before anything compiles, with compiler-style `file:line: error:` messages. It checks:

- every library has a layer number;
- no header name is in two libraries;
- each library has at most one definitions header;
- every `#include` in `lib/` and `src/` against the rule above, ignoring external headers and includes in comments;
- quotes are used only for headers of the same library;
- what a definitions header holds. This is a text-pattern check rather than a parser, so a deliberately odd line can get past it.

It cannot see a file relying on a header that comes in indirectly. Before `stars_base.h` moved, `stars_calc.cpp`, `stars_fix.cpp` and `stars_ui.cpp` got geodesy and the vector arithmetic that way. They now include what they use.

## Before the move

Before the move, there was no cycle in the header graph. The longest chain of header includes was already seven steps:

```
vector.h → basic_types.h → geodesy.h → persistence.h → index.h → stars_persistence.h → stars_ui.h → menus.cpp
```

The pressure came from code that sat in the wrong place, which dragged dependencies along with it.

```mermaid
flowchart TD
    subgraph lib_basic_types[basic_types]
        vector[vector.h]
        bt[basic_types.h]
        geo[geodesy.h]
        log[logging.h]
        sb[stars_base.h]
    end
    subgraph lib_posang[posang]
        ang[angles.h]
        calc[calculations.h]
    end
    subgraph lib_persistence[persistence]
        pers[persistence.h]
    end
    subgraph lib_indexing[indexing]
        idx[index.h]
    end
    subgraph lib_screen[screen]
        scr[screen.h]
    end
    subgraph lib_astronomy[astronomy]
        scalc[stars_calc.h]
        sfix[stars_fix.h]
        spers[stars_persistence.h]
        sui[stars_ui.h]
    end
    subgraph lib_menu[menu]
        wiz[wizards.h]
        men[menus.h]
        wizcpp([wizards.cpp])
        mencpp([menus.cpp])
    end

    vector --> bt
    bt --> geo
    vector --> geo
    bt --> sb
    vector --> sb
    geo --> sb
    bt --> pers
    geo --> pers
    log --> pers
    pers --> idx
    bt --> scr
    log --> scr
    scr --> calc
    bt --> calc
    sb --> scalc
    sb --> sfix
    sb --> spers
    pers --> spers
    idx --> spers
    sfix --> spers
    scr --> sui
    idx --> sui
    sb --> sui
    spers --> sui
    scr --> wiz
    scr --> men

    scalc -. "get_now / set_now" .-> wizcpp
    pers -.-> wizcpp
    calc -.-> wizcpp
    ang -. "rad2deg" .-> scalc
    sui -.-> mencpp
    calc -.-> mencpp
```

Dotted arrows are includes in source files that cross a library boundary.

1. **The `basic_types` library was a grab bag.** It held foundation code (vector, types, logging), the earth model (geodesy) and astronomy data (`stars_base.h`).
2. **`persistence.h` was two things:** a general file record framework and the navigation record. The index needed only the framework, but depended on geodesy because the record lived in the same header.
3. **The device clock was in astronomy,** so the date and time wizards included `stars_calc.h`.
4. **`angles.h` was in `posang`,** but was mostly used by astronomy.
5. **`stars_persistence.h` included `stars_fix.h`** for `fix_result_t` alone.
6. **`posang` no longer computed positions or angles** after the loxodrome math moved to geodesy.

## Naming options considered

- **A, chosen: libraries by concern, layer number as prefix.** "I need the naming in my face to make sure I myself comply."
- **B: one library per layer.** Rejected: each layer becomes a grab bag, which is the "one big file" problem at a different scale.
- **C: keep the old library names, with the layers in this document only.** Rejected: nothing in the tree would show the layer.

## Code in headers

Bodies in a header are limited to field accessors and one-line delegations. These document the record layout next to its layout comment, and are the part that a generator would one day write. Everything with logic lives in the `.cpp`: a condition, a loop, logging, a calculation, a save, or a conversion of a whole struct. That includes `readRecord`, the result log's `setEntry`/`getEntry`, the index's edge handling, and the persistence record's position setters. As a result, `persistence.h` no longer includes `geodesy.h`. Templates (`FileRecord<...>`, `ArchiveFile<...>`) and trivial constructors stay in headers.
