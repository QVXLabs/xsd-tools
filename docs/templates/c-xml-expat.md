# c-xml-expat

C marshaller/unmarshaller for **XML** built on the **expat** SAX parser. This is
the **SAX-style** target: unmarshalling is event-driven — element structs are
filled on `expat` start/end/character callbacks and handed to your code one at a
time. No document tree is built. For the tree-building variant see
[c-xml-expat-dom](c-xml-expat-dom.md).

## Generate

Single-file to stdout:

```sh
build/xsdb c-xml-expat test/xsd-positive/testA026.xsd
```

The output is one stream containing three `/* FILE: */`-marked units
(`xml_common.h`, `xml_<schema>.h`, `xml_<schema>.c`). Split it to disk with
`--out-dir`:

```sh
build/xsdb --out-dir out/ c-xml-expat test/xsd-positive/testA026.xsd
# -> out/xml_common.h  out/xml_testA026.h  out/xml_testA026.c
```

(`csplit - '/\/\* FILE: /' {*}` does the same from a piped stream.)

### `-cnamespace <ns>`

Every generated name starts with a C identifier namespace, `xml` by default.
`-cnamespace <ns>` replaces it (it has nothing to do with the XML
`targetNamespace`):

```sh
build/xsdb --out-dir out/ c-xml-expat order.xsd -cnamespace shop
# -> out/shop_common.h  out/shop_order.h  out/shop_order.c
```

Types and functions become `<ns>_…` (`shop_marshaller`, `shop_marshal`), macros
and enumerators `<NS>_…` (`SHOP_ELMID_order`). The three entry points
(`<ns>_marshal`, `<ns>_marshal_flush`, `<ns>_unmarshal`) are the only symbols
with external linkage, so bindings generated with different namespaces link
into one program. expat's own `XML_*` names are untouched. The
`c-xml-expat-test` driver takes the same argument. The rest of this page uses
the default `xml`.

## Toolchain & dependencies

- A C compiler (round-trip harness uses the project `C_COMPILER` at
  **`-std=c11`**).
- Link against **expat** (`#include <expat.h>`, `-lexpat`).
- **libb64** only when the schema uses `base64Binary`/`hexBinary` — the `.c`
  then `#include`s `b64/cencode.h` / `b64/cdecode.h` and you link the libb64
  archive.

Harness flow (`test/roundtrip_util.cpp`, `cExpatRoundtrip`): generate the
binding + the `c-xml-expat-test` driver, `SplitMarkedFiles` into a temp dir,
then `cc -std=c11 -I<dir> -I<libb64> <base>-bin.c xml_<base>.c <libb64.a>
<expat>` and run. The driver round-trips one document per global element
through a counting `realloc` and exits nonzero if an element was not delivered
or an allocation is left outstanding.

## Generated API

**Type model.** Each element becomes a flat C struct `xml_<name>` with an
`xml_ElementId eid_`, one field per attribute, and (for simple-content
elements) a `Content` field. Scalars use fixed C types (`int64_t` for
`integer`, `char*` for `string`, etc.); strings are `char*` (`p`-prefixed
field names). Example from `testA026.xsd`:

```c
typedef struct { xml_ElementId eid_; char* pContent_; } xml_name;
typedef struct {
    xml_ElementId eid_;
    int64_t  attrib2Optional_;
    char*    pattrib1Required_;
    char*    pattrib1Optional_;
    int64_t  attrib2Required_;
} xml_foo;
```

An element whose name the binding needs for itself (`document`, `flush`,
`buffer`, `bool`, …) gets a numeric suffix: `xml_document_1`.

**Optional attributes.** An attribute that can be absent — not `required`, no
`default`, no `fixed` — is a pointer that is `NULL` when absent. Scalars become
`const T* p<name>_`; strings, lists and binaries already are pointers. A
`required`, `default` or `fixed` scalar stays by value: the unmarshaller
presets the `default`/`fixed` value, and a missing `required` attribute reads
as zero.

```c
/* <xs:attribute name="id" type="xs:unsignedInt" use="required"/>
   <xs:attribute name="count" type="xs:unsignedInt"/>
   <xs:attribute name="level" type="xs:int" default="3"/> */
typedef struct {
    xml_ElementId   eid_;
    uint32_t        id_;
    const uint32_t* pcount_;   /* NULL when absent */
    int32_t         level_;
} xml_item;
```

Marshalling writes an optional attribute only when its pointer is set. In an
unmarshal callback the pointer refers into the parse record and is valid only
for the duration of the call.

**Element ids.** `xml_ElementId` has one enumerator per element plus
`XML_ELMID_document = 0`:

```c
typedef enum {
    XML_ELMID_document = 0,
    XML_ELMID_name = (int32_t)0x2E1EAD2B,
    XML_ELMID_foo = (int32_t)0x32A94926,
} xml_ElementId;
```

The unmarshaller sets `eid_` on every struct it delivers; marshalling ignores
it. The values are the `sdbm` hashes the unmarshaller dispatches on, so they
are stable across regenerations as long as the element's name and namespace
are.

**Factory (Allocator/Constructor/Destructor triple).** `xml_typeFactory` holds
an `xml_realloc` plus, per element type, an `xml_<name>Allocator` /
`Constructor` / `Destructor`. All are optional: a NULL factory or NULL member
falls back to **in-place** construction (element structs live by value inside
the parse-stack record, so the default Allocator returns the in-place pointer
rather than heap-allocating) and scalar free. Dispatched through the NULL-safe
`AllocateElement` / `ConstructElement` / `DestroyElement` macros.

**Marshal (serialize).** `xml_marshal(xml_marshaller*)` returns a
`const xml_marshal_document*` — a struct of function pointers, one
`marshal_<name>` per global element, any of which can be the document root.
Call top-down to walk into child elements: leaf children get a `void`
`marshal_<name>` pointer, branch children return a pointer to their own
`xml_marshal_<name>` scope. Each call appends the element's start tag +
attributes + content to an internal buffer. `xml_marshal_flush(m, isDocEnd)`
returns the accumulated `xml_buffer` (and on `isDocEnd` closes any still-open
tags via `marshal_adjustElmStk_`). The marshaller is stack-driven: open tags
are closed lazily when a sibling/parent of a different element type is emitted.

**Unmarshal (parse).** `xml_unmarshal(m, &buf, isDocEnd)` feeds bytes to expat;
call repeatedly for streaming, with `isDocEnd != 0` on the last chunk (it then
frees the parser). You supply per-element callbacks
`m->unmarshal_<name>(m, const xml_<name>* pObj, xml_ElementId parent)` that
fire on each element's **end** tag, receiving the fully-populated struct and
the id of its parent (`XML_ELMID_document` for a document root). Attribute
`default`/`fixed` values are pre-applied before the attribute loop overwrites
them.

**Dispatch.** An element is matched on the `sdbm` hash of its full name
(namespace + local name) together with its parent's id, an attribute on the
hash of its full name within its element. Names are not compared as strings
unless two names in the schema share a hash. So:

- An element the schema does not allow at that point — unknown name, wrong or
  missing namespace, known name under the wrong parent — is skipped along with
  everything inside it. Unknown attributes are ignored.
- An unknown name whose hash happens to equal an expected one is taken for it.
  Do not rely on the binding to reject arbitrary input.

**Stray text.** Non-whitespace character data in an element that has no text
content makes the unmarshaller withhold that element's callback. Its children
were delivered at their own end tags and are unaffected.

**Facet validation.** When an element's content or an attribute carries facets
(range / length / enum), a `validate_<name>_` function is emitted and invoked in
`prsElmRec_invoke_` before your callback. **On an invalid value it prints
`<name>: facet validation failed` to stderr and `abort()`s** — there is no
soft-error path. An absent optional attribute is not checked. Pattern facets
are not checked.

**Namespaces.** A schema without a `targetNamespace` emits and accepts
unprefixed names only. Otherwise every namespace the binding uses — the
schema's own and those of `xs:import`ed elements and attributes — gets a
prefix: `tns` when there is one, `ns1`…`nsN` (sorted by URI) when there are
several. Each global element, written as the document root, declares all of
them (`xmlns:ns1="…" xmlns:ns2="…"`), and qualified elements/attributes are
emitted as `prefix:name`. On unmarshal expat is created NS-aware (separator
`':'`) and matching is **strict**: the namespace URI is part of the name, the
document's own choice of prefixes is irrelevant, and an element or attribute in
the wrong namespace does not match.

**base64/hex & lists.** `base64Binary`/`hexBinary` pull in libb64 and get
dedicated codec functions. `list`-typed values get list marshal/unmarshal
helpers; the type table separates list from non-list C types deterministically
(sorted by C type name) so output is reproducible.

## Example

Schema (`testA026.xsd`): a `foo` element with four attributes (two with
defaults, two required) and an optional `name` child.

```sh
build/xsdb --out-dir out/ c-xml-expat test/xsd-positive/testA026.xsd
```

Marshal:

```c
xml_marshaller m = { .realloc = my_realloc };
const xml_marshal_document* doc = xml_marshal(&m);
xml_foo foo = { .pattrib1Required_ = "r", .attrib2Required_ = 7,
                .pattrib1Optional_ = "o", .attrib2Optional_ = 5 };
const xml_marshal_foo* f = doc->marshal_foo(&m, &foo);
xml_name nm = { .pContent_ = "hi" };
f->marshal_name(&m, &nm);
xml_buffer out = xml_marshal_flush(&m, 1);   /* out.pBuf_ = the XML text */
/* ... use out.pBuf_[0 .. out.used_) ... */
m.realloc(&m, out.pBuf_, 0);                 /* the buffer is yours to free */
```

Unmarshal:

```c
void on_foo(xml_marshaller* m, const xml_foo* o, xml_ElementId parent) {
    /* parent == XML_ELMID_document; use o */
}
void on_name(xml_marshaller* m, const xml_name* o, xml_ElementId parent) {
    /* parent == XML_ELMID_foo; use o->pContent_ */
}
xml_marshaller m = { .realloc = my_realloc,
                     .unmarshal_foo = on_foo, .unmarshal_name = on_name };
xml_buffer in = { (uint8_t*)xml_text, 0, (uint32_t)len };
xml_unmarshal(&m, &in, 1);   /* fires on_name at </name>, on_foo at </foo> */
```

You must supply `m.realloc` (and may supply `m.pFactory_`): it allocates when
`pMem` is NULL, frees when `size` is 0, and resizes otherwise. Set **every**
`unmarshal_<name>` callback before unmarshalling — they are called unchecked.

## Notes

- Element structs are embedded by value in the parse stack, so the default
  (factory-less) path does no per-element heap allocation; only `char*`
  attributes/content are heap-copied.
- Marshalling closes tags lazily — you must call `xml_marshal_flush(m, 1)` at
  document end to emit the final closing tags.
- Facet violations **abort the process**; do not feed untrusted input expecting
  graceful failure.
- **SAX vs DOM:** pick **c-xml-expat** when you want low memory / streaming and
  are happy to handle elements via callbacks as they close. Pick
  [c-xml-expat-dom](c-xml-expat-dom.md) when you want the whole document as an
  in-memory `xml_typelist` tree you can traverse and re-marshal.

## Migrating from 0.2.x

- **Root scope.** `xml_marshal` returns `const xml_marshal_document*` for every
  schema; it used to be named after the schema file
  (`xml_marshal_testA026_xsd`). Rename the type.
- **Element ids.** `eid_` and the callbacks' `parent` are `xml_ElementId`, not
  `uint32_t`; change the callback signatures. Compare against the
  `XML_ELMID_<name>` enumerators instead of literal numbers — the values
  changed. Marshalling no longer needs `eid_` set.
- **Optional scalar attributes** without a `default`/`fixed` changed from `T
  <name>_` to `const T* p<name>_`. Point them at a value to write them, leave
  them NULL to omit them, and test for NULL before reading them in a callback.
  Optional strings, lists and binaries are likewise omitted when NULL.
- **`fixed` values** are preset on unmarshal the way `default` values are.
- **Stricter input.** Elements are accepted only in the namespace and under the
  parent the schema gives them, and an element inside an unknown element is no
  longer delivered. Stray text withholds the enclosing element's callback.
  Documents that relied on the old local-name matching (any prefix, any
  namespace) now need the right namespace.
- **Namespaces on output.** Every global element declares the namespaces when
  written as the document root, not just the first; schemas that import a
  second namespace emit `ns1:`/`ns2:` prefixes instead of a single `tns:`.
- **Linkage.** Internal helpers are `static`; only `xml_marshal`,
  `xml_marshal_flush` and `xml_unmarshal` are exported. Use `-cnamespace` to
  link two bindings together.
