# Changelog

All notable changes to xsd-tools are documented here. The format is based on
[Keep a Changelog](https://keepachangelog.com/), and this project adheres to
[Semantic Versioning](https://semver.org/).

## [Unreleased]

## [0.3.0] - 2026-12-26

### Changed
- **Breaking — `cpp-xml-expat` redesigned** (C++11, no exceptions required; see
  "Migrating from 0.2.x" in `docs/templates/cpp-xml-expat.md`):
  - `Marshaller` only writes; parsing moved to a new `Unmarshaller` whose hooks
    are `on_<name>(const <name>* obj, ElementId parent)`. The element is valid
    only during the hook.
  - Marshalling goes through typed scopes: `marshalBegin()` returns
    `Marshaller::Document`, and each `marshal_<child>` exists only on the scope
    of its parent, so a misplaced element no longer compiles. The flat
    `marshal_<name>` members are gone.
  - Elements are plain classes with `const char*` / pointer-plus-count members
    and a constructor taking the attributes; optional attributes are `const T*`
    (NULL when absent). `setContent` exists only on elements with text content.
  - All memory — elements, buffers and expat — comes from the `Factory`, which
    takes a `realloc`-style function pointer and context.
  - Errors are reported by value (`unmarshal` returns `bool`; `error()`,
    `errorMessage()`); nothing throws, and the binding builds with
    `-fno-exceptions`.
- **Breaking — `c-xml-expat`:** the root marshal scope is always
  `xml_marshal_document` (was named after the schema file); optional scalar
  attributes without a `default`/`fixed` are `const T*` pointers that are NULL
  when absent and omitted when marshalled; `eid_` and the callbacks' `parent`
  are the new `xml_ElementId` enum.
- **Breaking — stricter parsing in `c-xml-expat`, `c-xml-expat-dom` and
  `cpp-xml-expat`:** elements and attributes match on namespace URI + local
  name and on their parent, so a name in the wrong namespace or place is no
  longer accepted; non-whitespace text in an element without text content is
  rejected. Element and attribute dispatch is by hash without a confirming
  string compare (see the aliasing note in each target's page).
- An element named `document`/`Document` (or another name the binding uses
  itself) gets a `_1` suffix in `c-xml-expat` and `cpp-xml-expat`.
- **Breaking — namespaces in `python-sax`, `java-xml-stax` and `ts-xml`** (wire
  format, for schemas with a `targetNamespace`): every namespace gets a prefix
  declared on the document-root start tag (one namespace keeps `ns` / `tns`,
  several take `ns1`..`nsN`); an unqualified local element is written bare, in
  no namespace, and no default `xmlns` is emitted. Elements and attributes are
  matched on namespace URI + local name, per parent, so a name in the wrong
  namespace is rejected and the input's own prefixes do not matter. Documents
  written by an older binding for such a schema may not parse.
- **Breaking — `ts-xml` API:** `localName()` returns the local name (it
  returned `tns:record` for a qualified element; `namespaceURI()` gives the
  namespace); `Factory.create()` is keyed by class name rather than wire tag;
  `readAttributes()` receives namespaced attributes as `{uri}local`. Class
  names are de-collided case-insensitively, because file names mirror them.
- **Breaking — `java-xml-stax` API:** `Factory.create(String localName)` is
  removed (each element resolves its own children; the overridable
  `create<Type>()` methods and the `Document` API are unchanged), as is the
  `marshalNamespaces` hook; attribute fields are `private`; a document root
  the schema does not declare throws `XMLStreamException`.
- **Breaking — member order:** every target now emits attributes and child
  elements in wire-name order (it used to follow Lua's hash order), which can
  reorder struct fields, constructor parameters and generated declarations.
- **Breaking — templates read the schema model directly.** The pre-2014
  compatibility layer (`shared/trnsfrm_old`) is gone; `shared/schemaEx` now
  offers pure accessors over the raw `schema` tree (`schema_types()`,
  `schema_children()`, `schema_attrs()`, `schema_text()` …) in place of
  `schema.types`, `dependents`, `c_safeNames()` and friends. Custom templates
  built on the old shape need porting.
- **Breaking — schema model:** a builtin type table carries `builtin = true`,
  and a mixed-content type carries `mixed = true` and keeps its attributes.
- Of two same-named element types that differ, which one keeps the bare name
  and which gets the numeric suffix (`item` / `item1`) can swap.
- Uses expat 2.5.0 now.

### Removed
- The `main` template, which dumped the compatibility layer's model; `test`
  dumps the real one.
- **Breaking — runtime facet checks, in every target.** Generated
  unmarshallers no longer check range, length or enumeration facets, so a
  value outside them is delivered instead of rejected. The
  `validate_<name>_()` functions, the `validate()` methods and hooks, and
  `cpp-xml-expat`'s `ERR_FACET` are gone. Facets still narrow integer field
  types. Validate untrusted documents before unmarshalling them.

### Added
- **`-cnamespace <ns>`** on `c-xml-expat`, `c-xml-expat-dom`, `cpp-xml-expat`
  and their `-test` drivers: replaces the default `xml` identifier prefix / C++
  namespace (and file-name prefix), so several bindings link into one program.
- **`ElementId` enum** in `c-xml-expat` (`xml_ElementId`, `XML_ELMID_<name>`)
  and `cpp-xml-expat` (`xml::ElementId`, `ELMID_<name>`): the `parent` of an
  unmarshal callback, with `ELMID_document` for the document root.
- **Generated-code license exception** (`LICENSE-EXCEPTION.txt`): the output of
  xsd-tools is not covered by the GPL and may be used in any project,
  commercial or non-commercial. The tool itself remains GPLv3-or-later.

### Security
- Generated XML marshallers now escape string content and attribute values, and
  enumeration/`default`/`fixed` values embedded in generated source (C, C++,
  Java, Python, TypeScript) are escaped too — closing an output-injection and
  compile-break class from unescaped schema values.

### Fixed
- **Generated code, all targets:**
  - Keyword, colliding, and reserved-name elements/attributes now yield valid,
    unique identifiers; wire (XML/JSON) names stay verbatim.
  - `maxOccurs>1`/`unbounded` emits arrays in every target; `cpp-json-jsonc` no
    longer drops repeated elements.
  - Numerics: full `float`/`double` precision; unsigned and 64-bit integers per
    target (TypeScript `bigint`); `negativeInteger` no longer truncated;
    narrow-int range checks; exact TypeScript facet bounds `>=2^53`.
  - `xs:boolean` accepts `1`/`0` and surrounding whitespace; Python no longer
    reads `"false"` as `True`.
  - Absent optional attributes are omitted, not serialized as `None`/`null`.
  - A failed XML/JSON parse raises an error instead of succeeding empty.
  - Memory: heap overflow (`c-json-jsonc`), NULL-deref on absent optional
    strings, uninitialized-slot free (`c-xml-expat` lists).
  - Python `xs:list`/base64/hex attribute `SyntaxError`s; Java `gYearMonth`,
    unbounded `xs:boolean`, and a child-element `NullPointerException`.
- **Schema model, all targets:**
  - An empty complex child (`<marker/>`) was read as its parent's text type:
    the element was dropped, or generation failed with `attempt to index a nil
    value`. In `c-xml-expat-dom` and `java-json.org` the same happened when the
    element was named like a builtin type (`<date/>`).
  - Same-named elements that differ only in a child's `minOccurs`/`maxOccurs`,
    or in an attribute's `use`/`default`/`fixed`, were merged into one type.
  - `c-json-jsonc` / `cpp-json-jsonc`: whether a child is a JSON array is now
    decided per parent; a single child no longer becomes an array because the
    same type repeats under another parent.
  - Attributes on a mixed-content type are no longer dropped, and a mixed type
    with a child element named `string` keeps its text.
  - Recursive types reached under different ancestors are no longer merged.
  - A recursive reference resolved to the nearest enclosing element of its
    name, which is the wrong one when a local element of the same name sits
    between the reference and the element it loops back to. The model now
    carries `typerefSkip` (the number of nearer same-named elements to pass
    over, omitted when 0) and every target honours it. In `java-json.org` a
    type recursing into itself under a same-named outer element pointed at
    the outer class.
  - Elements nested 20 or more deep overran the Lua stack while the model was
    built (heap corruption or a crash); the stack now grows with the nesting.
  - `python-sax`, `java-xml-stax`, `ts-xml`: an element's namespace and form
    were looked up by bare name, so same-named elements shared one; the second
    of two same-named types was unreachable when parsing (`java-xml-stax`,
    `ts-xml`); `java-xml-stax` emitted a `duplicate case label` for them.
  - `c-xml-expat-dom`: a nested recursive element (`<tree><tree/></tree>`) is
    now parsed instead of rejected, up to 64 levels beyond the schema's own
    depth; an element named `list` no longer breaks generation.
- **expat targets (`c-xml-expat`, `c-xml-expat-dom`, `cpp-xml-expat`):**
  - `c-xml-expat` declared the namespaces on only one global element; every
    global element can now be the document root.
  - An absent optional scalar attribute no longer round-trips as `="0"`.
  - Schemas spanning several namespaces (`xs:import`) emit one prefix per
    namespace and keep same-named elements from different namespaces apart
    instead of merging them.
  - `fixed` attribute values are preset on unmarshal like `default` values.
  - The `c-xml-expat-dom` header includes `<stddef.h>` and is self-contained.
- **Parser/processing:** `xs:all` processes every member; a `ref` element keeps
  its own `minOccurs`/`maxOccurs`; derived facets override base ones and bounds
  are not rounded; `isTypeRelated` direction fixed, so valid substitution groups
  are accepted; prefixed `xs:include` resolves; a failing template block aborts
  with a diagnostic; an `http://` schema URL errors cleanly instead of
  segfaulting.
- **CLI/templates:** template lookup and `--list` require a regular file (a
  `./test` directory no longer shadows a template; subdirectories are not
  listed); `~/.xsdtools/templates` resolves; the `test`/`main` dumps no longer
  crash on boolean fields or recursion; `c-json-jsonc` / `cpp-json-jsonc`
  output no longer varies from run to run (the type helpers are emitted in
  XSD-name order); the engine's `table.filter` is linear and no longer fails
  past about 8000 results.

## [0.2.1] - 2026-06-30

### Changed
- Improved the base64 templates to better support **libb64 2.1.0**. The C++
  targets (`cpp-xml-expat`, `cpp-json-jsonc`) now use libb64's C++
  encoder/decoder builder API, and the C targets (`c-xml-expat` DOM and SAX,
  `c-json-jsonc`) route base64 output allocation through the generated factory
  allocator via libb64's allocator hook. The `c-xml-expat-dom` round-trip is
  also corrected for 2.1.0's default no-trailing-newline encoder output.

## [0.2.0] - 2026-06-27

### Added
- **Quickstart interop example** (`examples/quickstart/`): five programs in
  Python, C++, and Java relay one XML message through bindings all generated by
  `xsdb` from a single schema. Built opt-in with `-DQUICKSTART=ON` and run via
  `cmake --build build --target run-quickstart`.
- **Recursive element types** are now supported (self- and mutually-recursive,
  e.g. a `tree` element that contains itself). The processing pass represents a
  recursive reference by-name into the flat type registry instead of
  inline-expanding it, so such schemas generate and round-trip instead of being
  rejected as cycles. Genuine type-*derivation* cycles (`A extends B extends A`)
  are still reported as `CyclicTypeDefinition`.
- Output targets completing the C/Python/Java × XML/JSON grid: **Python→JSON**
  (stdlib `json`), **C→JSON** (json-c), **Java→XML** (StAX). Each constructs
  types through overridable factory methods so consumers can inject subtypes.
- Three more language targets (nine total): **C++11→XML** (`cpp-xml-expat`),
  **C++11→JSON** (`cpp-json-jsonc`) — RAII, classes, overridable factory
  methods — and **TypeScript→XML** (`ts-xml`, fast-xml-parser). All inherit
  facet validation and namespace emission, and are round-trip tested.
- CLI: `--out-dir` (split multi-file `/* FILE: */` output into real files),
  `--list` (enumerate templates), `--version`, `-h/--help`, and distinct
  error/exit codes for missing XSD vs template vs parse error.
- Public library API: `XsdTools::Generate()` / `XsdTools::SplitMarkedFiles()`,
  installed header + exported `xsdtools::xsdtools` CMake target.
- Version derived from the git tag (`cmake/GitVersion.cmake`), reported by
  `xsdb --version`.
- Generated unmarshallers now enforce XSD restriction facets (range, length,
  enumeration) on element content **and** attributes, across all seven targets.
  Violations are rejected per language: C returns an error / skips / aborts,
  Python raises `ValueError`, Java throws `IllegalArgumentException`.
- Smallest-type selection: a facet-bounded integer field narrows to the
  smallest type that holds its range — C `uint8_t`…`int64_t`, Java
  `Byte`/`Short`/`Integer`/`Long`; Python is unaffected (arbitrary precision).
- Namespace awareness: schemas with a `targetNamespace` resolve by namespace
  URI (builtins detected by URI, not the `xs` prefix), the XML targets emit the
  correct `xmlns`/prefix declarations, and `xs:import` resolves types across
  namespaces (contrast `xs:include`'s same-namespace merge). Cyclic schemas are
  rejected instead of overflowing the stack. Closes #10.
- `xs:documentation` (annotation) text is emitted as a comment at the matching
  location in generated code — above the type/struct/class/interface for an
  element or complex type, and above the field for a scalar element or an
  attribute — across all targets (C-style `/* */`, Python `#`). Closes #4.
- Release packaging: publishing a GitHub release builds and attaches Linux
  packages — a Debian `.deb` and an RPM `.rpm` (via CPack, reusing the install
  rules) plus a single-file Flatpak bundle (`com.qvxlabs.xsd_tools`). Build them
  locally with `pkg/build-packages.sh` and `pkg/flatpak/build-flatpak.sh`.
- (planned) Prebuilt binary releases (Linux/macOS), Homebrew formula, Docker image.

### Changed
- **Template names are now uniformly suffix-free.** The four `.tmpl` and three
  `.template` entry templates were renamed to bare names (e.g.
  `xsdb java-xml-stax`, not `xsdb java-xml-stax.tmpl`), matching the existing
  `c-xml-expat`/`python-sax` targets. Their per-target include directories moved
  under `templates/includes/` to avoid colliding with the bare entry name; no
  generated output changes.
- Build migrated from SCons to CMake with multi-platform CI
  (Linux/macOS, x86_64/arm64; Windows experimental). Dependencies resolve via
  `find_package` → FetchContent (lua 5.1.5, tinyxml 2.6.2) or git submodule
  (boost, expat, googletest).
- Parser tree traversal (`ParseChildren`) refactored to functional sibling
  recursion via `Node::_eachChild`; behavior-preserving.
- Test scripts migrated to Python 3 (the round-trip harness and its driver/
  scaffold scripts now run under `python3`; generated python-sax/python-json
  emit Python 3). Closes #33.

### Fixed
- A type extension whose content contains an element whose own type derives
  from the **same base** (e.g. WSDL's `tDefinitions` extends
  `tExtensibleDocumented` and contains a `types` element of type `tTypes`,
  which also extends it) is no longer mis-reported as a `CyclicTypeDefinition`.
  The derivation-cycle guard now scopes to the base-resolution chain only, not
  the extension's content. WSDL and similar real-world schemas now generate.
- The `c-xml-expat-dom` round-trip test driver no longer collides with a
  schema that declares an element named `doc`: its sample-document variable was
  hard-coded as `xml_doc`, clashing with the generated `xml_doc` type.
- Same-named child elements of different types no longer collapse into a
  single generated struct/class. Structurally-distinct types that share a
  local name are disambiguated (`id`, `id1`, …) while identically-structured
  types still share one definition. The disambiguated type's element/key
  serializes under the suffixed name (e.g. `<id1>`), since the generated
  unmarshallers dispatch on element name without parent context — consistent
  with how non-identifier-safe names are already remapped. Closes #11.
- Parser robustness: a malformed document with no usable root element, and an
  `xs:import`/`xs:include` whose `schemaLocation` can't be loaded (e.g. an
  `http://` URL), now report a clean error instead of crashing. Constructs that
  don't affect the generated code but previously aborted parsing are tolerated
  (parsed and ignored): identity constraints (`key`/`keyref`/`unique`/
  `selector`/`field`), `anyAttribute`, `redefine`, `notation`, and markup
  embedded in `xs:documentation`. Group references inside `sequence`/`choice`,
  and top-level `group`/`attributeGroup` definitions and references, now resolve
  (a parent-element check had rejected every top-level group/attributeGroup);
  and a mixed-content complex type with an attribute no longer crashes. See
  [docs/limitations.md](docs/limitations.md) for the capability map.

## [0.1.2] - 2023-10-16

### Fixed
- Security vulnerabilities in test-case dependencies.
- A gcc compile error.

## [0.1.1] - 2021-11-22

### Added
- Conan support in the build system.
- Overriding the C/C++ compiler and compile flags via environment variables.

### Changed
- The embedded Lua script engine is inlined into the executable via the
  external `incbin` library.
- Cleaned up the `c-xml-expat` template — tests pass again and the gcc/clang
  compile warnings are fixed.

## [0.1.0] - 2021-09-11

### Added
- First public release: generates marshalling/unmarshalling code from XSD
  schemas via on-disk Lua templates (C, Python and Java output targets).
- `XSDTOOLS_DATA` environment variable to locate the template/data directory.

[Unreleased]: https://github.com/QVXLabs/xsd-tools/compare/v0.3.0...HEAD
[0.3.0]: https://github.com/QVXLabs/xsd-tools/compare/v0.2.1...v0.3.0
[0.2.1]: https://github.com/QVXLabs/xsd-tools/compare/v0.2.0...v0.2.1
[0.2.0]: https://github.com/QVXLabs/xsd-tools/compare/0.1.2...v0.2.0
[0.1.2]: https://github.com/QVXLabs/xsd-tools/compare/v0.1.1...0.1.2
[0.1.1]: https://github.com/QVXLabs/xsd-tools/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/QVXLabs/xsd-tools/releases/tag/v0.1.0
