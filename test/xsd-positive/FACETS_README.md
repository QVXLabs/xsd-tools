# Facet test fixtures

Schemas that exercise XSD restriction facets, used by `test/facetTests.cpp`
and round-tripped with the rest of the corpus.

Facets shape the generated types and nothing else: the generated field uses
the narrowest type the bounds allow, and no target emits a runtime check.

| Schema              | Facets                         | Generated type        |
|---------------------|--------------------------------|-----------------------|
| `facet_uint8.xsd`   | integer 0..255                 | `uint8_t`             |
| `facet_int16.xsd`   | integer -32768..32767          | `int16_t`             |
| `facet_range.xsd`   | integer 1..5                   | `uint8_t`             |
| `facet_enum.xsd`    | string enumeration             | unchanged             |
| `facet_strlen.xsd`  | string min/maxLength 2..4      | unchanged             |
| `facet_pattern.xsd` | string pattern `[0-9]{5}`      | unchanged             |
