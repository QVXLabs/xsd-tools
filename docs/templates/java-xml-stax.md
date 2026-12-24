# java-xml-stax

Generates Java marshalling/unmarshalling code that maps an XSD schema onto XML
using the JDK's built-in StAX API (`javax.xml.stream`). No external XML
dependency — marshal goes through `XMLStreamWriter`, unmarshal through a pull
loop over `XMLStreamReader`.

## Generate

```sh
# print all files to stdout (separated by /* FILE: name */ markers)
xsdb java-xml-stax schema.xsd

# split the marked output into real files under build/
xsdb --out-dir build java-xml-stax schema.xsd
```

The output package defaults to `com.mobitv.app`; override with
`-package <name>`. (`-h` prints the template's own argument help.)

## Toolchain & dependencies

- **JDK only.** StAX (`XMLStreamWriter` / `XMLStreamReader` /
  `XMLInputFactory` / `XMLOutputFactory`) is part of the standard library, so
  the generated code compiles and runs against a bare JDK — no XML library on
  the classpath. The generated code targets **JDK 8** (the test harness builds
  it at `source`/`target` 1.8), so it stays usable on older JVMs.
- **`java.util.Base64`** — used (fully qualified) only when the schema has a
  `base64Binary` content/attribute.
- A `Hex.java` helper class is emitted only when the schema uses `hexBinary`.

## Generated API

For a schema, the template always emits four scaffold classes plus one class
per complex type:

- **`Element.java`** — abstract base. Holds a text `StringBuilder _buf`, a lazy
  `List<Element> _children`, and a `Factory _factory`. `marshal(XMLStreamWriter)`
  writes the start element (namespaced or not), then attributes, content,
  recurses into children, and writes the end element.
  `unmarshal(XMLStreamReader)` is the StAX pull loop: it hands each attribute
  to `readAttribute(ns, name, value)`; on `START_ELEMENT` it asks
  `createChild(ns, name)` for the child and recurses; `CHARACTERS`/`CDATA`
  append to `_buf`; `END_ELEMENT` calls `readContent()` then `validate()`.
  Subclasses override only the hooks that differ (`localName`, `namespaceURI`,
  `marshalAttributes`/`readAttribute`, `createChild`,
  `marshalContent`/`readContent`, `validate`).
- **`Factory.java`** — overridable factory. Has one `protected create<Type>()`
  per element type. Subclass and override a `create<Type>()` to inject a custom
  subtype into unmarshalling.
- **`Document.java`** — document entry points. `String marshal(Element root)`
  serializes to a string via `XMLOutputFactory`; `Element unmarshal(String xml)`
  reads via `XMLInputFactory`, creating the root through the (overridable)
  factory; a root element the schema does not declare throws
  `XMLStreamException`. Construct with `new Document()` or
  `new Document(Factory)`.
- **`<Type>.java`** — one per complex type. Private attribute fields, an
  optional `_text` content field, a constructor that applies attribute
  defaults, getters/`set_*` setters, and the overridden marshal/unmarshal/
  validate hooks.

### Marshal / unmarshal

Marshal is pure StAX: `w.writeStartElement(...)`, `w.writeAttribute(...)`,
`w.writeCharacters(...)`. Unmarshal resolves names **per type, by namespace
URI + local name**: each type's `createChild` is a `switch` over the local
names of its own children, and its `readAttribute` a `switch` over its own
attributes; each case also checks the namespace. Two elements that share a
name but differ in structure are therefore two classes (`item`, `item1`), each
created by the parent it belongs to. An element that is not a child of the
current type is skipped with its subtree; an unknown attribute is ignored.
Numeric content/attributes parse with `Long.parseLong(... .trim())` (or the
narrowed type's parser, below).

### Facet validation

When a content/attribute carries restriction facets, the type's `validate()`
override runs after unmarshal. Each value's checks are scoped in their own block
(local `_v`); a violation throws `IllegalArgumentException` (unlike the C target,
which silently drops). `minInclusive`/`maxInclusive` → range check;
`length`/`min`/`maxLength` → `String.valueOf(_v).length()` check;
`enumeration` → numeric `_v == ...` comparisons for boxed-numeric types, or a
shared static `HashSet<String>.contains(_v)` for strings. **Pattern facets are
not enforced.**

### Smallest-type narrowing

For an `integer`/`long` field whose facets bound it to a known int range, the
member, accessors, and parse call narrow to the smallest signed boxed type that
holds the range (`Byte`/`Short`/`Integer`/`Long`). Java has no unsigned types,
so e.g. `0..255` widens to `Short`.

### Namespaces

Every namespace the schema's elements and attributes are in gets a synthesized
prefix (the XSD's own prefixes are not in the model): `tns` when there is one
namespace, `ns1`..`nsN` in URI order when there are several (e.g. a schema that
`xs:import`s another). `Document.marshal` binds each with `w.setPrefix(...)` and
declares all of them on the document-root start tag.

- A global element, and a local element or attribute whose XSD `form` is
  qualified, is in its namespace: the class overrides `namespaceURI()` and the
  attribute is written with `w.writeAttribute(<uri>, <name>, ...)`.
- An unqualified local element or attribute is in no namespace and is written
  bare. No default `xmlns` is emitted, so it does not inherit one.
- **Unmarshal matches on namespace URI + local name**, whatever prefix the
  document uses (a default `xmlns` works too). A name in the wrong namespace
  does not match.

A non-namespaced schema emits no `namespaceURI`/`setPrefix`/`writeNamespace`.

### base64 / hex / list

`base64Binary` marshals via `java.util.Base64.getEncoder()`/`getDecoder()`;
`hexBinary` via the emitted `Hex` helper. XSD `list` types map to Java
`List`-backed fields (string/int/long/bool/float/base64/hex variants).

## Example

`record.xsd`:

```xml
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
           xmlns:tns="urn:example:phase0"
           targetNamespace="urn:example:phase0">
  <xs:element name="record" type="tns:RecordType"/>
  <xs:complexType name="RecordType">
    <xs:sequence>
      <xs:element name="label" type="xs:string"/>
      <xs:element name="count" type="xs:integer"/>
    </xs:sequence>
    <xs:attribute name="id" type="xs:string"/>
  </xs:complexType>
</xs:schema>
```

```sh
xsdb --out-dir build java-xml-stax record.xsd
```

The root type (`record`, renamed `record_1` because `record` is a reserved word
in Java) carries its namespace and resolves its own attributes and children:

```java
public class record_1 extends Element {
	private String _id;

	@Override public String localName() { return "record"; }

	@Override protected String namespaceURI() { return "urn:example:phase0"; }

	@Override protected void marshalAttributes(XMLStreamWriter w)
			throws XMLStreamException {
		if (_id != null) w.writeAttribute("id", _id);
	}

	@Override protected void readAttribute(String ns, String an, String av) {
		switch (an) {
		case "id":
			if (ns == null) _id = av;
			break;
		}
	}

	@Override protected Element createChild(String ns, String ln) {
		switch (ln) {
		case "count":
			if (ns == null) return _factory.createcount();
			break;
		case "label":
			if (ns == null) return _factory.createlabel();
			break;
		}
		return null;
	}
	// ... getters/setters ...
}
```

`label` and `count` are unqualified locals (the schema has no
`elementFormDefault="qualified"`), so they are in no namespace.

Driving marshal then unmarshal:

```java
record_1 r = new record_1();
r.set_id("r1");

Document doc = new Document();
String xml = doc.marshal(r);   // <tns:record xmlns:tns="urn:example:phase0" id="r1"/>
Element back = doc.unmarshal(xml);  // matched by {urn:example:phase0}record
```

## Notes

- **Type names are sanitized for Java**, which can rename a class relative to
  the XSD element (`record` → `record_1` above). `localName()` still returns the
  original XSD name, so on-the-wire element names are unaffected.
- **Prefixes are synthesized** (`tns`, or `ns1`..`nsN`); the original source
  prefixes from the XSD are not carried in the model. Unmarshal accepts any
  prefix bound to the right URI.
- **Members follow wire-name order**: attributes, `create<Type>` cases and the
  driver's children are emitted sorted by XSD name.
- **Pattern facets are not enforced**, and the `LuaProcessor` collapses
  restrictions to their base, so only the facet kinds listed above validate.
- **Facet violations throw `IllegalArgumentException`** from `validate()` on the
  unmarshal path; marshalling does not validate.
- Adding a new output target is template-only — no C++ change. This target lives
  in `templates/java-xml-stax` plus the per-type subtemplates under
  `templates/includes/java-xml-stax/`.
```