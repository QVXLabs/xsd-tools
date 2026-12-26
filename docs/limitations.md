# Capability map & limitations

What xsd-tools does and doesn't do with an XSD, and how it fails when it can't.

## Fully supported

Elements, attributes (incl. `default`/`fixed`/`use`), `complexType` /
`simpleType`, `sequence` / `choice` / `all`, named **group** and
**attributeGroup** definitions and references (including refs inside model
groups), `extension` / `restriction` over simple and complex content,
`simpleType` `union` / `list`, **substitutionGroup**, **abstract** types,
**recursive element types** (self- and mutually-recursive, e.g. a `tree` whose
element contains itself — represented by-reference, not inline-expanded),
restriction **facets** (a known integer range narrows the generated field
type), `xs:include` and
`xs:import` (same- and cross-namespace), namespaces / `targetNamespace` /
`elementFormDefault`, and `xs:documentation` (emitted as comments).

Every XML target (`c-xml-expat`, `c-xml-expat-dom`, `cpp-xml-expat`,
`python-sax`, `java-xml-stax`, `ts-xml`) matches each element and attribute on
its namespace URI and local name — across several namespaces when the schema
`xs:import`s them — and does not accept a name in the wrong namespace. An
unqualified local element is in no namespace. See each target's page under
`docs/templates/`.

## Parsed but ignored (no effect on generated code)

These are accepted so real schemas that contain them work, but they don't
influence the generated marshalling code:

- Identity constraints — `key` / `keyref` / `unique` / `selector` / `field`
- `anyAttribute`
- `notation`
- `redefine` — **skipped** (its redefinitions are dropped, not applied); a
  schema that depends on `redefine` for its types will generate incomplete code
- `nillable`, `xsi:type` (runtime type substitution), and element-level
  `default` / `fixed`
- `xs:documentation` embedded markup — the text is gathered, tags are ignored

## Shapes the generated code, but not validated

"Supported" above means the construct is reflected in the generated types. The
generated code is a binding, not a validating parser: no value is checked
against the schema, on unmarshal or on marshal.

- **Element order and `choice` exclusivity** — `sequence` / `choice` / `all`
  all generate the same set of child members, so no target checks the order of
  children or that only one branch of a `choice` is present.
- **Occurrence counts** — `maxOccurs` decides whether a child is a single
  member or an array; the number of children in a document is not checked
  against `minOccurs` / `maxOccurs`.
- **`use="required"`** — shapes the attribute's member, but a missing required
  attribute is not reported (`c-xml-expat` and `cpp-xml-expat` read it as a
  zero value).
- **Restriction facets** — range, length, enumeration and pattern are not
  enforced by any target. An integer range only narrows the field type; a
  value outside it is not reported.
- **Marshalling** — no target validates values, order or counts on output.

How a target treats an *undeclared* element or attribute (reject, skip, or
ignore) is target-specific — see its page under `docs/templates/`.

## Not supported — fails with a clean error (never crashes)

- A genuinely-unknown element → `InvallidChildXMLElement`
- An `xs:import` / `xs:include` / `redefine` `schemaLocation` that can't be
  loaded (e.g. an `http://` URL, or a missing local file) →
  `ProtocolNotSupported` / a file-open error. Imports are resolved from the
  local filesystem only.
- Genuinely cyclic type **derivation** → `CyclicTypeDefinition` (e.g.
  `A extends B extends A`; such a definition has no finite expansion).
  Recursive element *structure* (a `tree` element containing itself) is
  supported — see "Fully supported" above.
- Documents the bundled **TinyXML 2.6.2** can't parse (notably a `<!DOCTYPE>`
  with an internal subset, and some encodings) → a parse error rather than
  generated code. TinyXML is the EOL XML layer; replacing it is out of scope.

All of the above are reported as a non-zero exit (see `xsdb`'s exit codes) — the
parser does not crash on hostile or malformed input.
