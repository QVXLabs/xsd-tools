# cpp-xml-expat

C++11 marshaller/unmarshaller for **XML** built on the **expat** SAX parser.
Streaming in both directions: a `Marshaller` writes a document element by
element through typed scopes, and an `Unmarshaller` subclass receives each
parsed element through a hook. No document tree is built, nothing in the
binding throws, and every byte of memory comes from one replaceable
`realloc`-style function.

## Generate

```sh
xsdb cpp-xml-expat <schema.xsd>            # to stdout (FILE markers)
xsdb --out-dir <dir> cpp-xml-expat <schema.xsd>
```

`--out-dir` splits the output into three files (the stream is delimited by
`/* FILE: ... */` markers; `csplit - '/\/\* FILE: /' {*}` does the same from a
pipe):

- `xml_common.h` — `Error`, `Binary`, and the `Element` base class.
- `xml_<schema>.h` — the public API: `ElementId`, the element classes,
  `Factory`, `Unmarshaller`, `Marshaller` and its scopes.
- `xml_<schema>.cpp` — the implementation.

`<schema>` is the schema file's name without `.xsd`.

### `-cnamespace <ns>`

Everything is generated into one C++ namespace, `xml` by default.
`-cnamespace <ns>` replaces it (it has nothing to do with the XML
`targetNamespace`):

```sh
xsdb --out-dir gen cpp-xml-expat order.xsd -cnamespace shop
# -> gen/shop_common.h  gen/shop_order.h  gen/shop_order.cpp   (namespace shop)
```

The file names and include guards follow the namespace, so bindings generated
with different namespaces compile and link into one program. Generate **one
schema per namespace**: two schemas in the same namespace both define
`Element`, `Factory`, `Marshaller` and `Unmarshaller`. `<ns>` must be a C
identifier. The `cpp-xml-expat-test` driver takes the same argument. The rest
of this page uses the default `xml`.

## Toolchain & dependencies

- A C++11 compiler (`-std=c++11`); nothing newer is used. The binding compiles
  with `-fno-exceptions` and uses no RTTI.
- Link **expat** (`-lexpat`).
- Link **libb64** *only when* the schema uses `xs:base64Binary`. `xs:hexBinary`
  needs no library.

The round-trip harness (`test/roundtrip_util.cpp`, `cppXmlRoundtrip`) generates
the binding plus the `cpp-xml-expat-test` driver, compiles both with
`-std=c++11 -pedantic -Werror`, and runs the driver: it marshals one document
per global element through a counting `realloc`, parses it back a few bytes at
a time, compares every delivered value, and fails if a block is left
allocated.

## Generated API

All in `namespace xml`.

### Elements

One `class <name> : public Element` per XSD element — a plain object with
public members: one `<attr>_` per attribute and, for an element with text
content, `content_`.

```cpp
/* <xs:attribute name="id" type="xs:unsignedInt" use="required"/>
   <xs:attribute name="count" type="xs:unsignedInt"/>
   <xs:attribute name="label" type="xs:string"/>
   <xs:attribute name="level" type="xs:int" default="3"/> */
class item : public Element {
public:
	item(const uint32_t* count, uint32_t id, const char* label, int32_t level)
		: count_(count), id_(id), label_(label), level_(level) {}
	virtual ~item();
	const uint32_t* count_;   /* NULL when absent */
	uint32_t id_;
	const char* label_;       /* NULL when absent */
	int32_t level_;
};
```

- The constructor takes the attributes **in name order**.
- A scalar attribute that is `use="required"` or has a `default`/`fixed` is a
  plain value. Any other scalar attribute is a `const T*` that is `NULL` when
  the attribute is absent.
- Types: string-like XSD types → `const char*`; `xs:boolean` → `bool`;
  integers → the narrowest `int*_t`/`uint*_t` that holds a known facet range;
  `xs:float`/`xs:double` → `float`/`double`; `xs:decimal` → `long double`;
  `xs:base64Binary`/`xs:hexBinary` → `const uint8_t*` plus `<name>Count_`;
  a list → `const T*` (strings: `const char* const*`, binaries:
  `const Binary*`) plus `<name>Count_`.
- The members are pointers into memory the element does not manage when *you*
  build it (for marshalling, point them at anything that outlives the call).
  An element delivered by the unmarshaller owns what its members point at.
- An element with text content also has
  `virtual void setContent(const Factory&, const char* text, std::size_t n)`,
  which the unmarshaller calls with the complete text; elements without text
  content do not have it. An element whose content is a string, binary or
  list owns the parsed copy and is therefore not copyable.
- An element with facets has `virtual bool validate() const`.
- An element whose name the binding needs for itself (`Element`, `Factory`,
  `document`, a C++ keyword, …) gets a numeric suffix: `Element_1`.

Elements cannot be created with a plain `new`: they are either values on your
stack (to marshal) or come from a `Factory`.

### Element ids

```cpp
enum ElementId : uint32_t {
	ELMID_document = 0,
	ELMID_record = 0x0DE5AB5D,
	ELMID_label = 0x0F7577C8,
	ELMID_count = 0x40E9B403,
};
```

One enumerator per element plus `ELMID_document`, the parent of a document
root. The values are the `sdbm` hashes the unmarshaller dispatches on, so they
are stable across regenerations as long as the element's name and namespace
are.

### Factory and memory

```cpp
class Factory {
public:
	/* p == NULL allocates, n == 0 frees and returns NULL, else resizes */
	typedef void* (*ReallocFn)(void* ctx, void* p, std::size_t n);
	explicit Factory(ReallocFn fn = /* std::realloc */, void* ctx = nullptr);
	virtual std::unique_ptr<item> create_item(const uint32_t* count,
		uint32_t id, const char* label, int32_t level) const;
	/* ... one create_<name> per element ... */
protected:
	void* realloc(void* p, std::size_t n) const;
};
```

A `Factory` is the single source of memory for a `Marshaller` or an
`Unmarshaller`: elements, the parse stack, the write buffer and expat itself
(`XML_ParserCreate_MM`) all allocate through its `ReallocFn`. Pass your own
function and context to route everything to an arena or a counting allocator;
no subclass is needed for that. Passing no factory uses one over
`std::realloc`.

`create_<name>` makes the element the unmarshaller delivers. The default
allocates **one block** holding the element and a copy of every string, list
and binary its arguments point at (the arguments are valid only during the
call), and returns NULL when out of memory. Override it to deliver a subclass:
allocate with `Element::allocate_(*this, sizeof(Mine), extra)` and construct
with placement `new`. The returned `std::unique_ptr` frees the block through
the factory it came from, so **a factory must outlive its elements** and the
marshallers and unmarshallers built on it.

The internal containers do not check for a NULL from the allocator: the
unmarshaller reports `ERR_NO_MEMORY` when an element or expat cannot allocate,
but running out of memory while growing a buffer is a crash.

### Unmarshaller

```cpp
class Unmarshaller {
public:
	explicit Unmarshaller(const Factory* factory = nullptr);
	bool unmarshal(const char* data, std::size_t len, bool isDocEnd);
	Error error() const;
	const char* errorMessage() const;
protected:
	virtual void on_item(const item* obj, ElementId parent);
	/* ... one on_<name> per element ... */
};
```

Subclass it and override the hooks you want. `unmarshal` feeds the next piece
of a document — any split, down to a byte at a time — with `isDocEnd` on the
last piece. A hook fires at its element's **end** tag, so children arrive
before their parent. `obj` is never NULL and is **freed when the hook
returns**: copy out what you need. `parent` is the id of the enclosing element.

`unmarshal` returns `false` on the first error, drops the rest of that
document (later pieces are ignored up to and including the `isDocEnd` one),
and is ready for a new document afterwards. `error()` and `errorMessage()`
(`"line 3: unexpected element foo"`) describe it:

| `Error` | Cause |
|---|---|
| `ERR_MALFORMED` | not well-formed XML, or the document ended early |
| `ERR_UNEXPECTED_ELEMENT` | an element the schema does not allow at that point |
| `ERR_STRAY_TEXT` | non-whitespace text in an element without text content |
| `ERR_FACET` | a value violates a range/length/enumeration facet |
| `ERR_NO_MEMORY` | the factory returned NULL |
| `ERR_EXCEPTION` | a hook or a `create_<name>` threw (see below) |

Unknown attributes are ignored. A missing `required` attribute is not an
error: it reads as zero, `false`, or `""`. Text that does not parse as a
number reads as zero. Pattern facets are not checked. Hooks already delivered
before an error stay delivered.

**Dispatch.** An element is matched on the `sdbm` hash of its full name
(namespace + local name) together with its parent's id, an attribute on the
hash of its full name within its element. Names are not compared as strings
unless two names in the schema share a hash. An unknown name whose hash
happens to equal an expected one is therefore taken for it — do not rely on
the binding to reject arbitrary input.

**Exceptions.** The binding throws nothing. If your hook or factory throws and
the binding is compiled with exceptions enabled, the exception is caught
before it can cross expat's C frames and reported as `ERR_EXCEPTION`. With
`-fno-exceptions` that guard is compiled out.

### Marshaller

```cpp
class Marshaller {
public:
	class Document;   /* the scope of a document */
	class record;     /* the scope of an open <record> */
	explicit Marshaller(const Factory* factory = nullptr);
	Document marshalBegin();
	std::string flush(bool isDocEnd);
	Error error() const;
};

class Marshaller::Document {
public:
	Marshaller::record marshal_record(const ::xml::record& obj) const;
};

class Marshaller::record {
public:
	void marshal_count(const ::xml::count& obj) const;
	void marshal_label(const ::xml::label& obj) const;
};
```

`marshalBegin()` writes the XML declaration and returns the document scope.
Each scope has one `marshal_<child>` per element the schema allows there —
**a misplaced call does not compile**. A child with children of its own
returns its scope; a leaf returns `void`. There is one scope class per element
with children (`Marshaller::<element>`, suffixed `_1` only when the name
clashes with another member of `Marshaller`).

Scopes are small handles to copy freely. Tags close lazily: marshalling on an
outer scope first closes everything still open inside it, and
`flush(true)` closes the rest. `flush(false)` returns the text written so far
and keeps the document open, for streaming output.

Two things cannot be caught at compile time and set `error()` to
`ERR_NESTING` instead: marshalling on a scope whose element has already been
closed, and a second root element on the same document. The error is sticky
until the next `marshalBegin()`; discard what `flush` returns for that
document.

A `NULL` pointer attribute is left out, unless it is `use="required"`, which
is always written. Marshalling does not validate facets or the order and
number of children.

### Namespaces

A schema without a `targetNamespace` emits and accepts unprefixed names only.
Otherwise every namespace the binding uses — the schema's own and those of
`xs:import`ed elements and attributes — gets a prefix: `tns` when there is
one, `ns1`…`nsN` (sorted by URI) when there are several. Each global element,
written as the document root, declares all of them. On unmarshal the namespace
URI is part of the name: the document's own choice of prefixes is irrelevant,
and an element or attribute in the wrong namespace does not match.

## Example

```xml
<!-- record.xsd -->
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
           xmlns:tns="urn:example:phase0"
           targetNamespace="urn:example:phase0"
           elementFormDefault="qualified">
  <xs:element name="record" type="tns:RecordType"/>
  <xs:complexType name="RecordType">
    <xs:sequence>
      <xs:element name="label" type="xs:string"/>
      <xs:element name="count" type="xs:integer"/>
    </xs:sequence>
    <xs:attribute name="id" type="xs:string" use="required"/>
    <xs:attribute name="rev" type="xs:unsignedInt"/>
  </xs:complexType>
</xs:schema>
```

```sh
xsdb --out-dir gen cpp-xml-expat record.xsd
# -> gen/xml_common.h, gen/xml_record.h, gen/xml_record.cpp
```

```cpp
#include <cstdio>
#include <string>
#include "xml_record.h"

struct Sink : xml::Unmarshaller {
    std::string label_;
    void on_label(const xml::label* o, xml::ElementId) override {
        label_ = o->content_;          // copy: o is freed after the call
    }
    void on_record(const xml::record* o, xml::ElementId parent) override {
        // parent == xml::ELMID_document; o->rev_ is NULL when absent
        std::printf("%s rev=%u label=%s\n", o->id_, o->rev_ ? *o->rev_ : 0,
                    label_.c_str());
        (void)parent;
    }
};

int main() {
    xml::Marshaller m;
    const uint32_t rev = 2;
    const xml::Marshaller::record rec =
        m.marshalBegin().marshal_record(xml::record("r1", &rev));
    xml::label label;
    label.content_ = "first";
    rec.marshal_label(label);
    xml::count count;
    count.content_ = 3;
    rec.marshal_count(count);
    const std::string doc = m.flush(true);     // closes </tns:record>
    if (xml::ERR_NONE != m.error()) return 1;
    // <?xml version="1.0" encoding="UTF-8"?><tns:record
    //   xmlns:tns="urn:example:phase0" id="r1" rev="2"><tns:label>first
    //   </tns:label><tns:count>3</tns:count></tns:record>

    Sink sink;
    if (!sink.unmarshal(doc.data(), doc.size(), true)) {
        std::fprintf(stderr, "%s\n", sink.errorMessage());
        return 1;
    }
    return 0;                                   // printed: r1 rev=2 label=first
}
```

To deliver your own element type, subclass `Factory`, override
`create_record(...)`, and pass `&factory` to the `Unmarshaller`. To use your
own memory, construct the `Factory` with a `ReallocFn` and pass it to both.

## Notes

- Children are delivered before parents and freed after their hook, so a hook
  that needs its children must have copied them (see
  [`examples/quickstart/relay_util.hpp`](../../examples/quickstart/relay_util.hpp)).
- One `Unmarshaller` parses one document at a time but any number in
  sequence; the same goes for a `Marshaller`. Neither is copyable. Separate
  instances may be used on separate threads.
- Numbers are written with `snprintf` and read with `strtol`/`strtod` family
  functions, so the `LC_NUMERIC` locale must be `"C"` (the default).

## Migrating from 0.2.x

The API was redesigned; 0.2.x code needs to be ported.

- **Two classes instead of one.** `Marshaller` only writes. Parsing moved to
  `Unmarshaller`: derive from it instead of `Marshaller`.
- **Hooks.** `on_<name>(const <name>&)` became
  `on_<name>(const <name>* obj, ElementId parent)`. The element is freed after
  the hook — it can no longer be copied or kept; copy its values.
- **Marshalling goes through scopes.** The flat `marshal_<name>` members are
  gone. Replace
  `m.marshalBegin(); m.marshal_record(r); m.marshal_label(l);` with
  `auto rec = m.marshalBegin().marshal_record(r); rec.marshal_label(l);`.
- **Element members.** `std::string` → `const char*`;
  `std::vector<uint8_t>`/`std::vector<T>` → pointer plus `<name>Count_`;
  optional attributes `std::unique_ptr<T>` → `const T*` (still NULL when
  absent). Elements have no default constructor when they have attributes;
  the constructor takes the attributes in name order.
- **Errors.** Nothing throws. Check the result of `unmarshal` and
  `Marshaller::error()`. A facet violation is `ERR_FACET`, not a
  `std::runtime_error`; unparsable numbers read as zero instead of throwing.
- **Stricter input.** Elements are accepted only in the namespace and under
  the parent the schema gives them; an unexpected element or stray text fails
  the document instead of being skipped.
- **Factory.** `create_<name>()` now takes the constructor arguments, and the
  `Factory` carries the allocator. `Element::setAttribute` is gone;
  `setContent` exists only on elements with text content and has a new
  signature.
- **Namespaces on output.** Every global element declares the namespaces when
  written as the document root; schemas that import a second namespace emit
  `ns1:`/`ns2:` prefixes instead of a single `tns:`.
