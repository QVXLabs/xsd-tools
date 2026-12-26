# c-xml-expat-dom

C marshaller/unmarshaller for **XML** built on the **expat** parser, **DOM
style**: unmarshalling builds an in-memory document tree (`xml_typelist`) that
you traverse and can re-marshal whole. Scalars that fit in a pointer are stored
**inline** in the tree slot (no per-scalar heap allocation). For the
streaming/event variant see [c-xml-expat](c-xml-expat.md).

## Generate

Generate the DOM binding (multi-file output):

```sh
build/xsdb c-xml-expat-dom test/xsd-positive/testA026.xsd      # stdout
build/xsdb --out-dir out/ c-xml-expat-dom test/xsd-positive/testA026.xsd
# -> out/xml_testA026.h  out/xml_testA026.c
```

Output is split on `/* FILE: */` markers (`xml_<schema>.h`, `xml_<schema>.c`).

**`-cnamespace <ns>`** (default `xml`) sets the C identifier prefix of the
binding; it is unrelated to the XML `targetNamespace`. Every external name
(`<ns>_unmarshal`, `<ns>_typelist`, `<ns>_typeFactory`, the type names, the
`<NS>_FOO` enumerators, the `<NS>_<SCHEMA>_H` guard) and the file names
(`<ns>_<schema>.h/.c`) take it; everything else in the `.c` is `static`. Two
bindings generated with different prefixes — even of the same schema — compile
and link into one binary. Pass the same option to `c-xml-expat-dom-test`.

```sh
build/xsdb --out-dir out/ c-xml-expat-dom order.xsd -cnamespace shop
# -> out/shop_order.h  out/shop_order.c   (shop_unmarshal, shop_typelist, SHOP_ITEM, ...)
```

The names below are shown with the default prefix.

## Toolchain & dependencies

- A C compiler (round-trip harness uses `C_COMPILER` at **`-std=c11`**).
- Link against **expat** (`<expat.h>`, `-lexpat`).
- **libb64** is always pulled in here — the `.c` unconditionally
  `#include`s `b64/cencode.h` / `b64/cdecode.h`, so link the libb64 archive
  even for schemas without base64/hex.
- Standard headers used: `<inttypes.h>`, `<ctype.h>`, `<alloca.h>`.

Harness flow (`test/roundtrip_util.cpp`, `cExpatDomRoundtrip`): generate
binding + `c-xml-expat-dom-test` driver, split, then
`cc -std=c11 -I<dir> -I<libb64> <base>-bin.c xml_<base>.c <libb64.a> <expat>`
and run.

## Generated API

**Type model (the DOM tree).** The universal node is:

```c
typedef struct { unsigned type_; void* pData_; } xml_typelist;
```

A document is a `type_`-tagged, sentinel-terminated (`{0,NULL}`) array of these.
`type_` is a per-type enum (`XML_FOO`, `XML_NAME`, `XML_STRING`, ... — values
are `sdbm` type hashes). Each complex element is a heap struct whose `pContent_`
is itself an `xml_typelist*` child array, e.g.:

```c
typedef struct xml_foo {
    xml_typelist* pContent_;
    xml_integer   attrib2Optional;   /* int64_t */
    xml_integer   attrib2Required;
    xml_string    attrib1Optional;   /* char*   */
    xml_string    attrib1Required;
} * xml_foo;            /* note: the typedef is a POINTER */
```

**Inline scalar storage (the key difference vs SAX).** A scalar whose
`sizeof <= sizeof(void*)` is stored **directly in the `xml_typelist.pData_`
slot** via `memcpy` — no malloc per scalar. A wider scalar (e.g. a 64-bit value
on a 32-bit target) falls back to heap, with the slot holding the pointer.
`sizeof` folds the choice at compile time (`XML_SCALAR_FITS_`,
`XML_SCALAR_ENCODE_`/`LOAD_`/`FREE_`). The dispatch tables in
`xml_typelist_marshal_` / `xml_destroy` choose `MarshalContentScalar` /
`DestroyScalar` (pass the slot straight through) vs `MarshalContent` /
`Destroy` (cast the pointer) per type — `ctype:inlineScalar()` decides.

**Attributes.** A scalar attribute that always has a value — `use="required"`,
or one with a `default` or `fixed` value — is stored by value, and an absent
one reads as its `default`/`fixed` value. Any other scalar attribute is a
pointer that is `NULL` when the attribute is absent, and is then not written
on marshal. String-like attributes are `char*` (`NULL` when absent, or the
`default`/`fixed` text). A `fixed` attribute present with another value is not
rejected. Attributes the schema does not declare are ignored.

**Factory (Allocator/Constructor/Destructor triple).** `xml_typeFactory` holds
`xml_realloc(F, ptr, size, file, line)` plus, per element type, an
`xml_<name>Allocator` / `Constructor` / `Destructor`. NULL-safe via
`ReallocateMemory` / `AllocateElement` / `ConstructElement` / `DestroyElement`:
a missing factory or member falls back to `realloc`/`alloc_`/no-op. Every
allocation of a parse — the tree, the marshalled string and expat's own memory
— goes through `xml_realloc` when it is set (`size == 0` frees, `ptr == NULL`
allocates), so a counting or arena allocator sees all of it:

```c
static void* my_realloc(const struct xml_typeFactory* f, void* p, size_t n,
                        const char* file, const unsigned line);
xml_typeFactory factory = {0};
factory.xml_realloc = my_realloc;
xml_typelist* doc = xml_unmarshal(buf, len, &factory);
```

**Marshal / unmarshal entry points** (the only three public functions):

```c
xml_typelist* xml_unmarshal(const char* pBuf, size_t size, const xml_typeFactory*);
char*         xml_marshal(const xml_typelist* pDoc, const xml_typeFactory*);
void          xml_destroy(xml_typelist** ppDoc, const xml_typeFactory*);
```

`xml_unmarshal` runs expat over the whole buffer in one shot (not streaming) and
returns the root node; the callbacks `startElement_`/`endElement_`/
`elementContent_` build the tree on an `xml_context_t_` stack (fixed depth =
schema's max element depth). `xml_marshal` walks the tree and returns a freshly
allocated `char*` (plain buffer, no hidden header — `free()` it, or release it
through `xml_realloc(…, 0, …)` when the factory sets one). `xml_destroy` tears
the tree down through the factory.

**Strict parsing.** A document the schema does not describe is rejected, never
half-read: an element whose name, namespace or position (parent) is not
declared, non-whitespace text inside an element that has no text content
(whitespace between child elements is fine), malformed XML (including an
unbound prefix) and a facet violation all call the `static` `xml_reject_`,
which prints `xml: <reason> (<detail>)` to stderr and `exit(1)`s. `xml_unmarshal`
therefore never returns `NULL` for a bad document — the process ends.

**Facet validation.** Range / length / enum checks are emitted inline in
`endElement_` (via `c_facetChecks`) on the element's content string. **On
violation it prints `xml: facet violation (<label>)` to stderr and
`exit(1)`s** — a hard abort, no recovery. Pattern facets are skipped. Numeric enums/ranges are checked against
the `atoll`-parsed value, string enums via a collision-safe `sdbm` switch.

**Namespaces.** The parser is namespace-aware: an element or attribute is
matched by its namespace URI and local name, never by its prefix, so a document
may use any prefixes (or a default `xmlns`) as long as each name is in the
namespace the schema gives it. Global elements, `ref=`s to them and
`form`/`elementFormDefault`-qualified locals are namespaced; unqualified locals
and attributes are in no namespace. A schema may span several namespaces
(`xs:import`): the same local name in two namespaces is two distinct elements,
and one in the wrong namespace is rejected. On marshal each namespace gets a
synthesized prefix (`ns` for one, `ns1`..`nsN` in URI order for several — the
XSD's own prefixes are not in the model), every qualified name is written
`prefix:name`, and all the namespaces are declared on the document root, so
the output re-parses strictly.

**Name dispatch.** Element and attribute names are matched by the 32-bit
`sdbm` hash of the parser's expanded name (`uri:local`, or `local`); a `strcmp`
is emitted only where two names of the schema share a hash. An undeclared name
that happens to hash like a declared one (same parent for an element, same
owner for an attribute) is therefore taken for it instead of being rejected.

**base64/hex & lists.** `base64Binary`/`hexBinary` use libb64 codecs.
`list`-typed values get a `xml_list_t_` growable array + a whitespace tokenizer
(`tokenizer_*`); the content list is sentinel-terminated.

## Example

```sh
build/xsdb --out-dir out/ c-xml-expat-dom test/xsd-positive/testA026.xsd
```

Unmarshal, traverse, re-marshal, destroy:

```c
xml_typelist* doc = xml_unmarshal(xml_text, len, NULL);  /* NULL = default factory */

for (xml_typelist* p = doc; p->type_; ++p) {
    if (p->type_ == XML_FOO) {
        xml_foo foo = (xml_foo)p->pData_;
        /* foo->attrib2Required is an int64_t read inline from the slot;
           foo->attrib1Required is a char*; foo->pContent_ is the child array */
    }
}

char* xml = xml_marshal(doc, NULL);   /* re-serialize; free(xml) when done */
free(xml);
xml_destroy(&doc, NULL);
```

To build a tree for marshalling by hand, populate `xml_foo` structs, point each
`pContent_` at a `{0,NULL}`-terminated `xml_typelist` child array, and pass the
root array to `xml_marshal`.

## Notes

- `xml_unmarshal` parses the **entire** buffer at once — it is not a streaming
  API (unlike SAX's chunked `xml_unmarshal`).
- The parse stack is a fixed-size array sized to the schema's max element depth;
  documents nested deeper than the schema allows are not supported. A recursive
  schema gets 64 further levels; a document nested deeper is rejected.
- Element/attribute typedefs are **pointer** types (`xml_foo` is
  `struct xml_foo *`).
- The type enumerators are the element names upper-cased, so two elements that
  differ only in case (`document` / `Document`) do not compile; use
  [c-xml-expat](c-xml-expat.md) for such a schema.
- A rejected document (see *Strict parsing*) calls `exit(1)`; don't feed
  untrusted input expecting graceful failure.
- libb64 is linked unconditionally for this target, even without base64/hex.
- **DOM vs SAX:** pick **c-xml-expat-dom** when you want the full document in
  memory as a navigable `xml_typelist` tree (random access, whole-document
  re-marshal, inline scalar storage minimizing allocations). Pick
  [c-xml-expat](c-xml-expat.md) for streaming / low-memory parsing where you
  handle each element via a callback as it closes.

## Migrating from 0.2.x

- **Namespaces are enforced.** 0.2.x matched the literal prefix it had
  synthesized (`ns:`), or no namespace at all; a namespaced schema now accepts
  any prefix but requires the right namespace URI. Marshalled output always
  uses a prefix for a namespaced name — a root that 0.2.x wrote as
  `<record xmlns="urn:x">` is now `<ns:record xmlns:ns="urn:x">`.
- **Undeclared content is an error.** 0.2.x silently skipped an unknown element
  and its subtree, dropped stray text and ignored malformed XML; all three now
  end the process (see *Strict parsing*).
- **`fixed` attributes always have a value.** A scalar attribute with `fixed`
  changes from a nullable pointer field to a by-value field pre-filled with the
  fixed value; a string one is pre-filled instead of `NULL`.
- **`-cnamespace`** is new; without it every generated name is as before. The
  non-public `gspFactory` symbol is now `static`.
