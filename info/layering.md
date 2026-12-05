# Header layering

Status: built 2026-11-30, third pass 2026-12-01, foundational headers and the cycle check 2026-12-03, enforced by `tools/check_layers.py` before every build.

## The rule

- Every library is in one layer, and is named `lib/<layer>_<name>` so that the layer is in plain sight.
- A **header** may include headers from lower layers, any lower layer, and the foundational headers of its own layer.
- A **source file** may include headers from its own layer and lower layers.
- `src/` is above every layer.
- External code is below layer 0: the Arduino core, M5, the standard library and Regexp. Any layer may include it. ERFA is vendored as `0_erfa`; its insides are not checked.
- Quotes are for a header of the same library, angle brackets for every other.
- Test sources (`*_test.cpp`) are exempt from the include rules, see [Test code](#test-code).

### Foundational headers

A **foundational header** is one that every header of its layer may include. Two conditions make it one, and the check holds it to both:
- it includes lower layers only, nothing of its own layer;
- it has no source of its own: no source file of the same name in its library.

Within a layer, a header is therefore foundational or ordinary, nothing in between. Foundational headers come in two kinds:

- **Definitions headers**, named `*_types.h`, at most one per library, known by their name. They hold only what compiles away:
  - allowed: `#define`, `constexpr` values and functions, `typedef` (function signatures too), plain `struct` and `enum` data with default values, `static_assert`;
  - not allowed: classes, templates, `extern` variables, function prototypes backed by code elsewhere, other function bodies.

  There are three: `basic_types.h` and `file_formats_types.h` (generated) in layer 0, and `stars_types.h` in astronomy.
- **Listed headers**, named in `FOUNDATIONAL` in `tools/check_layers.py`, which may hold code:
  - `logging.h` in layer 0: `LOG_STATUS` and `LOG_ERROR`, macros only. Logging is as fundamental as the basic types. As an ordinary layer-0 header it kept the record machinery out of layer 0, since `records.h` logs.
  - `file_formats.h` in layer 1 (`1_file_formats`): the layouts of the files the NaviMeris pipeline makes, generated from the NaviFication definitions before every build and never edited. Seen from this project it is a constant, as fixed as the definitions it comes from, and it includes nothing but layer 0.

Why not a layer of its own for the generated layouts? The layering is a safety rule: it makes plain to the sleepy programmer that a layer-3 header has no business in a layer-2 one. The generated layouts are a safety measure as well, keeping the producers and the consumers of a file in step. Two safety measures should not make the layout explode: a layer for one generated header would follow the rule for its own sake, and only raise questions among readers.

The list is short on purpose. A header earns its place by being what its layer stands on, not by being convenient to include. If a foundational header ever needs another header of its own layer, it is no longer foundational: split the library, or give it a layer, rather than stacking ranks.

### Why it holds

A header includes only lower layers, or a foundational header that itself includes only lower layers. Every include path therefore goes down, at the latest after one step sideways into a foundational header, so a cycle cannot form.

The check also looks for include cycles directly, among all the headers it checks, and names each one with the includes that close it. The layering rules them out, so a cycle found means a gap in the rules or in the check; without it, the compiler would only report a type missing behind an include guard, far from the cause. That rules out the failure that circular includes cause, where an include guard hides a type and the build fails.

In the diagrams below, arrows run from the header that is used to the file that uses it.

## Wide and low

A good grouping makes the layer cake wide and low, not high and thin. A library sits at the layer of its most demanding member, so one member with a deep dependency lifts all its siblings. A deep pile of libraries with one thing each is the "one big file" cut into slices. Many concerns side by side in the same layer is what decoupling looks like.

The yardstick is the exploded layering. Give every module (a header with its source) a library of its own, and compute the lowest layer it could sit in. A library that holds a module above that layer is lifting it: the module is grouped there because it looks like its neighbours, or was written at the same time, rather than because it belongs.

The first layout was 5 layers high, while the exploded ideal was 3. The second pass closed that gap:
- `body_index` was the only astronomy module that needed the index, and it lifted all of astronomy, and everything above it, by one layer. It is now a library of its own.
- `screen.h` still included `geodesy.h`, but used nothing from it after the position types moved to `basic_types.h`.
- The wizards were grouped by kind. Navigation wizards, astronomy settings, the clock and generic bases shared `wizards.h`, next to the menu tree that needs everything. Grouped by concern, they sit at layer 2, and the menu library is the menu tree alone.

The layers are now as low as the exploded ideal: 3 high, with widths of 3, 2, 5 and 5 after the third pass, 4, 2, 5 and 5 since the records moved to layer 0, and 4, 3, 5 and 5 since the data files' copies got a library of their own (2026-12-05).

The yardstick is for maturation passes, not a brake while features are built. A better structure takes precedence over a low cake: the cake may grow while a feature takes shape, and a later maturation pass brings it down again.

## The layers

```mermaid
flowchart TD
    subgraph L0[layer 0: foundation]
        subgraph l0f[0_foundation]
            bt["basic_types.h (definitions)<br/>Vector3D, position_coords, position_p, ..."]
            vector["vector.h<br/>arithmetic on Vector3D"]
            ang["angles.h<br/>degrees, radians, RA and Dec, angle text"]
            log["logging.h (foundational)"]
            stl["self_test.h<br/>checks, PASS and FAIL lines on Serial"]
        end
        subgraph l0g[0_geodesy]
            geo[geodesy.h]
        end
        subgraph l0e[0_erfa]
            erfa[erfa.h]
        end
        subgraph l0r[0_records]
            fft["file_formats_types.h (definitions, generated)<br/>FILE_TYPE_*, header and record sizes"]
            rec["records.h<br/>FileRecord, HeaderRecord, LineRecord,<br/>UbxChecksum, working file and data copy paths"]
        end
    end
    subgraph L1[layer 1: file formats, data files and screen]
        subgraph l1f[1_file_formats]
            ff["file_formats.h (foundational, generated)<br/>the layouts of the pipeline's files"]
        end
        subgraph l1d[1_data_files]
            df["data_files.h<br/>DataFile: a data file in all its copies"]
        end
        subgraph l1s[1_screen]
            scr["screen.h<br/>pages, screen, keyboard, inputs,<br/>wizard bases, text parsers"]
        end
    end
    subgraph L2[layer 2: stores and calculation]
        subgraph l2p[2_persistence]
            pers["persistence.h<br/>PersistenceRecord, save_persistence"]
            clock["device_clock.h<br/>get_now / set_now / load_now"]
        end
        subgraph l2i[2_index]
            idx[index.h]
        end
        subgraph l2a[2_astronomy]
            st["stars_types.h (definitions)<br/>body ids, almanac_t, observation_t, fix_result_t"]
            eph["ephemeris_files.h<br/>made by NaviMeris, read from the first sound copy"]
            obs["observation_files.h<br/>observations, intercepts, fixes"]
            res[result_log.h]
            scalc[stars_calc.h]
            sfix[stars_fix.h]
            shor["stars_horizon.h<br/>azimuth and altitude from a place"]
            stest["stars_test.h<br/>self test: files, almanac, horizon, fixes"]
        end
        subgraph l2l[2_astro_logging]
            alog["astro_logging.h<br/>Serial dumps of almanac and observation"]
        end
        subgraph l2n[2_navigation]
            nav["navigation.h<br/>course and distance, destination,<br/>course offset, odometer"]
        end
    end
    subgraph L3[layer 3: body index and screens]
        subgraph l3b[3_body_index]
            bidx[body_index.h]
        end
        subgraph l3f[3_file_check]
            fchk["file_check.h<br/>file check and repair"]
        end
        subgraph l3u[3_astro_ui]
            sui["stars_ui.h<br/>one source per screen"]
        end
        subgraph l3n[3_nav_ui]
            nval["navigation_values.h<br/>set, display, clear"]
            calc["calculations.h<br/>calculations, guided course offset"]
        end
        subgraph l3d[3_device_ui]
            dui["device_ui.h<br/>clock, self test,<br/>file check and repair"]
        end
        subgraph l3m[3_menu]
            men["menus.h<br/>the menu tree"]
        end
    end
    main([src/main.cpp])

    bt --> vector
    bt --> ang
    bt --> geo
    bt --> rec
    log --> rec
    bt --> scr
    log --> scr
    rec --> pers
    bt --> clock
    rec --> idx
    fft --> rec
    rec --> ff
    fft --> ff
    rec --> df
    df --> eph
    fft --> st
    bt --> st
    st --> eph
    ff --> eph
    st --> obs
    rec --> obs
    st --> res
    rec --> res
    st --> scalc
    st --> sfix
    st --> shor
    bt --> stest
    st --> stest
    st --> alog
    bt --> nav
    idx --> bidx
    bidx --> fchk
    scr --> sui
    idx --> sui
    res --> sui
    scr --> nval
    scr --> calc
    nav --> calc
    scr --> dui
    scr --> men
    L3 --> main
```

Within a layer, only foundational headers are included by headers: `vector.h` and `angles.h` include `basic_types.h`, `records.h` includes `basic_types.h`, `logging.h` and `file_formats_types.h`, and the astronomy headers, `astro_logging.h` among them, include `stars_types.h`. Beyond that, only source files use their siblings:
- `stars_fix.cpp` uses `stars_calc.h` and the three file headers;
- `stars_calc.cpp` uses `ephemeris_files.h`;
- `stars_horizon.cpp` uses `stars_calc.h`;
- `body_index.cpp` uses `ephemeris_files.h` for the catalogues;
- `device_clock.cpp` and `navigation.cpp` use `persistence.h`;
- the `3_astro_ui` sources use `body_index.h`;
- `diagnostics_ui.cpp` in `3_device_ui` uses the test headers of every layer, and `self_test.h`;
- `menus.cpp` uses the headers of the three screen libraries.

A header that needs a page of a sibling header gets it as a `Page *` instead: the course offset wizard is given the origin and destination wizards of the menu, rather than including `navigation_values.h`.

### Test code

Test code lives with the code it tests. Always putting it a layer above would be confusing. Test sources (`*_test.cpp`) are exempt from the include rules: `stars_test.cpp` sits in astronomy and checks every file, the body index (layer 3) included. Test headers (`*_test.h`) keep to the rules, because a header can close an include cycle and a source cannot.

The tests report through the self test, `self_test.h` in the foundation: every check is a PASS or FAIL line on Serial with its values, counted per suite. A test header declares its suite with a forward declaration of `self_test_t`, so that it need not include `self_test.h`, which for a test of the foundation would be a sibling. The screen that runs the suites, `SelfTest`, is in `3_device_ui`, so that astronomy does not depend on the screen.

Reference values computed outside the device are generated by `tools/make_test_references.py` into `*_references_test.cpp`, next to the tests that use them. The tests that write files use the self test's own working files: `working_path` in `records.h` switches every working file to `/sd/navi/test`, so that a test never touches the navigator's observations and results.

`tools/pc_selftest.py` compiles the same suites for the PC with MinGW and runs them against a copy of the card, the screens left out, for checking a change to the calculations without flashing.

### What moved, and why

| What | From | To | Why |
|---|---|---|---|
| `vector.h`, `basic_types.h`, `logging.h` | `basic_types` | `0_foundation` | Foundation |
| `angles.h/.cpp` | `posang` | `0_foundation` | Depends on nothing; used by astronomy |
| `Vector3D` (the struct) | `vector.h` | `basic_types.h` | A basic type. Its arithmetic is code, and stays in `vector.h` |
| `position_coords`, `position_p` | stay in `basic_types.h` | | Plain data, now that `Vector3D` is defined there |
| `geodesy.h/.cpp` | `basic_types` | `0_geodesy` | Its header only needs `basic_types.h` |
| `FileRecord`, `HeaderRecord`, `LineRecord`, `UbxChecksum`, `FILE_TYPE_*`, `checksum.cpp` | `persistence.h` | `1_records/records.h` | The index, the persistence record and the astronomy files all build on it; it needs no geodesy |
| `records.h`, `checksum.cpp`, `working_files.cpp` | `1_records` | `0_records` | The persistence framework is foundation. Only `logging.h` held it in layer 1, until logging became a foundational header (2026-12-03) |
| `FILE_TYPE_*`, the header and record sizes | `records.h` | `0_records/file_formats_types.h`, generated | One registry for both projects, in NaviFication |
| The layouts of the pipeline's files | `ephemeris_files.h`, handwritten | `1_file_formats/file_formats.h`, generated | A field removed from the definitions breaks the code that used it; `ephemeris_files.h` keeps the behaviour |
| `screen.h/.cpp` | `screen` | `1_screen` | Needs only foundation |
| `WizardBase`, `PointWizard`, `ScalarWizard` | `menu/wizards` | `1_screen` | UI framework, next to the inputs they are built from |
| `PersistenceRecord`, `save_persistence` | `persistence` | `2_persistence` | |
| `get_now`, `set_now`, `load_now`, the date and time screens and wizards | `stars_calc`, `stars_ui`, `menu/wizards` | `2_persistence/device_clock` | The clock is part of the persistent state of the device |
| `index.h/.cpp` | `indexing` | `2_index` (with a `src/` folder) | |
| `stars_base.h` | `basic_types` | `2_astronomy/stars_types.h` | Astronomy's definitions header |
| `fix_result_t` | `stars_fix.h` | `stars_types.h` | So that the result log can store it without including a sibling |
| `stars_persistence.h/.cpp` | astronomy | `ephemeris_files`, `observation_files`, `result_log` | One header and source per file family, each with its own paths. `ephemeris_files` holds exactly the files the PC scripts make, ready to be generated from a shared definition |
| `stars_test.cpp`, `AlmanacTest`, `CheckStarFiles` | astronomy UI | `2_astronomy/stars_test` | Test code lives with what it tests |
| `calculations.h/.cpp` | `posang` | `2_navigation` | Dead reckoning screens and the course offset |
| Origin, destination, course and distance wizards | `menu/wizards` | `2_navigation/navigation_values` | Step 1 of each value's menu, with the screens that show and clear it |
| Display and clear screens of the navigation values | `2_navigation/calculations` | `2_navigation/navigation_values` | Same |
| Course offset distance, direction and calculation wizards | `menu/wizards` | `2_navigation/calculations` | Steps of the course offset calculation, next to it |
| `body_index.h/.cpp` | astronomy | `3_body_index` | The only astronomy module that needs the index; it lifted all of astronomy |
| `stars_ui.h/.cpp` | `astronomy` | `3_astro_ui` | |
| Height of eye and shape ratio wizards | `menu/wizards` | `3_astro_ui` | Settings of the sight reduction |
| `menus` | `menu` | `3_menu` | The composition root of the menu tree, and nothing else |

Some things stayed where they were:
- `compute_julian_date` stays in astronomy, because only the almanac uses it.
- `DEFAULT_SHAPE_RATIO_THRESHOLD` stays with the persistence record, as the default of a stored setting.
- The `constexpr` body id functions (`SOLAR()`, `IS_STAR()` and so on) stay in `stars_types.h`. They define the encoding of a body id. Moving them out would take the body constants built from them along, and would need a library of its own.

### The third pass, 2026-12-01

The screens moved out of the stores and calculations, so that layer 2 is data and calculation only. Layer 2 no longer includes `screen.h` anywhere.

| What | From | To | Why |
|---|---|---|---|
| The loxodrome, course offset and odometer calculations | `2_navigation/calculations`, printing as they went | `2_navigation/navigation.h`, returning a result struct | The calculation apart from what shows it, so that guided calculations can use the values |
| `calculations.h`, `navigation_values.h`, the screens | `2_navigation` | `3_nav_ui` | Screens |
| The date and time screens | `2_persistence/device_clock` | `3_device_ui` | Screens; the clock itself stays with the record |
| `AlmanacTest`, `CheckStarFiles` | `2_astronomy/stars_test` | `3_device_ui`, calling `test_almanac` and `check_star_files` | Screens; the tests stay with what they test |
| `serial_dump_observation`, now `serial_dump_almanac`, and a new `serial_dump_observation` | `stars_test.cpp`, declared in `stars_calc.h` | `2_astro_logging` | Logging, on the level of what it logs |
| Right ascension and declination, and the text of an angle | each almanac screen, and the dump | `angles.h` | Shared, and the declination of a body south of the equator lost its sign |
| `stars_ui.cpp` | one file of 1132 lines | one source per screen in `3_astro_ui`, under the one `stars_ui.h` | As ERFA does it: one header, a source per function |
| `BodyChooser` opening the global `almanac` | `BodyChooser` | `AlmanacChooser`, which holds its `AlmanacView` | No global, and the chooser no longer knows the almanac |
| The course offset's distance and side | the global `CourseOffset` | a member of the wizard, given to its steps | No global |

## Enforcement

`tools/check_layers.py` runs before every build (`extra_scripts = pre:` in `platformio.ini`), or on its own: `python tools/check_layers.py`. On a violation it fails the build before anything compiles, with compiler-style `file:line: error:` messages. It checks:

- every library has a layer number;
- no header name is in two libraries;
- each library has at most one definitions header;
- every `#include` in `lib/` and `src/` against the rule above, ignoring external headers and includes in comments;
- quotes are used only for headers of the same library;
- with test sources exempt from the include rules;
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

### The self test, 2026-12-01

| What | From | To | Why |
|---|---|---|---|
| `AlmanacTest`, `CheckStarFiles` | `3_device_ui` | `SelfTest`, one entry for every suite | One run, one summary, the details on Serial to read back |
| `test_almanac` against a time to compare by hand | `stars_test.cpp` | `test_almanac` against generated references | Checked by the device itself |
| The check harness | | `0_foundation/self_test.h` | Below every test |
| The paths of the working files | `const char *` in `observation_files.h` and `result_log.h` | `working_path_t`, through `working_path` in `records.h` | The self test writes its own set |

### The data files' copies, 2026-12-05

| What | From | To | Why |
|---|---|---|---|
| The paths of the data files, `ASTRO_*` | `ephemeris_files.h`, one fixed path each | `FILE_NAME_*`, generated, and `data_copy_path` in `records.h` | Every data file is kept in several copies, numbered folders on the card and in flash (`info/file-hardening.md`) |
| Choosing the copy to read | | `1_data_files/data_files.h`, `DataFile` | The copies of a file form one whole, and the file class chooses among them, so what reads the content never has to know there are copies. A library of its own: it builds on `records.h`, and `ephemeris_files.h` builds on it |
| Reading the catalogues for the body index | `body_index.cpp`, opening the files itself | `starNames` (`HeavenlyBodies`), `readStar` and `readSolarBody` | Through the file class, like every other reader |

### File check and repair, 2026-12-05

| What | From | To | Why |
|---|---|---|---|
| The file check, joins included | `2_astronomy/stars_test.cpp`, test code | `3_file_check/file_check.h/.cpp`, `check_files` | A menu entry now runs it, not only the self test, and it marks the damaged copies for repair. Layer 3: it checks the body index too. `device_ui` and the self test use it from their sources |
| Repairing a copy | | `DataFile::repair` in `1_data_files`, called through the file classes; `repair_files` in `3_file_check` | The copies of a file form one whole, so the class that reads them repairs them. Each file class gives the translation of an index between copies whose spans differ |
| Giving a record its place | | `placeAt`, generated from the index rule, with protected setters for the key fields | Law 3: a record from one copy is given the target's position fields and saved |
| What is known of each copy | | `copy_health` in `records.h` | Kept with the copies' paths, until the system store keeps it across restarts |
