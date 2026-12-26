/*
 * modelBugTests.cpp
 *
 * One group of tests per defect of the schema model the templates read:
 * dropped empty elements, cardinality and identity of element types,
 * namespace membership and matching, per-parent dispatch, mixed content and
 * recursion. Each has a bug_*.xsd fixture in the round-trip corpus; the tests
 * here drive the generated code with hand-written documents, because a
 * generated driver shares its binding's view of the schema and so cannot see
 * a model error.
 *
 *  This file is part of xsd-tools.
 */
#include <exception>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "roundtrip_util.hpp"
#include "src/xsdtools.hpp"

#ifndef TEMPLATES_DIR
#define TEMPLATES_DIR "templates"
#endif

using xsdtest::CommandResult;

static const char kPythonSax[] = "python-sax";
static const char kJavaXml[] = "java-xml-stax";
static const char kTsXml[] = "ts-xml";

static const char* const kBindings[] = {
	"c-json-jsonc", "c-xml-expat", "c-xml-expat-dom", "cpp-json-jsonc",
	"cpp-xml-expat", "java-json.org", "java-xml-stax", "python-json",
	"python-sax", "ts-xml"
};
static const size_t kBindingCount = sizeof(kBindings) / sizeof(*kBindings);

static const char* const kFixtures[] = {
	"bug_empty_child", "bug_empty_child_builtin_name", "bug_occurs_per_parent",
	"bug_attr_default_identity", "bug_same_name_dispatch", "bug_ns_mixed_form",
	"bug_ns_unqualified_local", "bug_ns_two_namespaces",
	"bug_mixed_string_child", "bug_recursive_two_contexts",
	"bug_recursive_shadowed", "bug_recursive_namesake", "bug_deep_nesting"
};

static std::string fixture(const std::string& name) {
	return std::string(XSD_CORPUS_DIR "/") + name + ".xsd";
}

static bool has(const std::string& text, const std::string& needle) {
	return std::string::npos != text.find(needle);
}

/* generated text of `tmpl`, or "" with a recorded failure */
static std::string gen(const std::string& tmpl, const std::string& xsd) {
	try {
		return xsdtest::generate(TEMPLATES_DIR "/" + tmpl, xsd);
	} catch (std::exception& e) {
		ADD_FAILURE() << tmpl << " on " << xsdtest::baseName(xsd) << ": "
		              << e.what();
	}
	return std::string();
}

/* `text` without any whitespace */
static std::string strip(const std::string& text) {
	std::string out;
	for (size_t i = 0; i < text.size(); ++i)
		if (!isspace(static_cast<unsigned char>(text[i])))
			out += text[i];
	return out;
}

/* `text` as the body of a "..." literal (valid in Python, Java and TS) */
static std::string quoted(const std::string& text) {
	std::string out = "\"";
	for (size_t i = 0; i < text.size(); ++i) {
		const char c = text[i];
		if ('"' == c || '\\' == c)
			out += '\\';
		if ('\n' == c)
			out += "\\n";
		else
			out += c;
	}
	return out + "\"";
}

static std::string literals(const std::vector<std::string>& docs) {
	std::string out;
	for (size_t i = 0; i < docs.size(); ++i)
		out += (i ? ", " : "") + quoted(docs[i]);
	return out;
}

/* The block `key` opens in a templates/test dump, up to its closing brace,
 * searching from `from`; "" when absent. `next` receives the offset past it. */
static std::string blockOf(const std::string& dump, const std::string& key,
                           size_t from = 0, size_t* next = NULL) {
	const size_t at = dump.find(key, from);
	if (std::string::npos == at)
		return std::string();
	int depth = 0;
	for (size_t i = at; i < dump.size(); ++i) {
		if ('{' == dump[i])
			++depth;
		if ('}' == dump[i] && 0 == --depth) {
			if (next)
				*next = i + 1;
			return dump.substr(at, i + 1 - at);
		}
	}
	return std::string();
}

/* whether some `key` block of the dump contains `needle` */
static bool anyBlockHas(const std::string& dump, const std::string& key,
                        const std::string& needle) {
	size_t from = 0;
	for (;;) {
		const std::string block = blockOf(dump, key, from, &from);
		if (block.empty())
			return false;
		if (has(block, needle))
			return true;
	}
}

static const char kDocEnd[] = "--8<--";

/* The echo driver of an XML target: unmarshal each document and print what
 * the binding marshals back, "!FAIL" when it cannot, kDocEnd after each. */
static std::string echoDriver(const std::string& target,
                              const std::string& base,
                              const std::vector<std::string>& docs) {
	std::ostringstream s;
	if (target == kPythonSax) {
		s << "import io\nimport m\n"
		  << "for x in [" << literals(docs) << "]:\n"
		  << "    try:\n"
		  << "        r = m.xml_" << base << "_xsd()\n"
		  << "        r.unmarshal(io.StringIO(x))\n"
		  << "        o = io.StringIO()\n"
		  << "        r.marshal(o)\n"
		  << "        print(o.getvalue())\n"
		  << "    except Exception:\n"
		  << "        print('!FAIL')\n"
		  << "    print('" << kDocEnd << "')\n";
	} else if (target == kJavaXml) {
		s << "package com.mobitv.app;\n"
		  << "public class RunTest {\n"
		  << "\tpublic static void main(String[] args) {\n"
		  << "\t\tString[] docs = { " << literals(docs) << " };\n"
		  << "\t\tfor (String x : docs) {\n"
		  << "\t\t\ttry {\n"
		  << "\t\t\t\tDocument doc = new Document();\n"
		  << "\t\t\t\tElement e = doc.unmarshal(x);\n"
		  << "\t\t\t\tSystem.out.println("
		     "e == null ? \"!FAIL\" : doc.marshal(e));\n"
		  << "\t\t\t} catch (Exception ex) {\n"
		  << "\t\t\t\tSystem.out.println(\"!FAIL\");\n"
		  << "\t\t\t}\n"
		  << "\t\t\tSystem.out.println(\"" << kDocEnd << "\");\n"
		  << "\t\t}\n\t}\n}\n";
	} else {
		s << "import { Document } from \"./Document\";\n"
		  << "const docs: string[] = [" << literals(docs) << "];\n"
		  << "for (const x of docs) {\n"
		  << "\ttry {\n"
		  << "\t\tconst doc = new Document();\n"
		  << "\t\tconst e = doc.unmarshal(x);\n"
		  << "\t\tconsole.log("
		     "e === undefined ? \"!FAIL\" : doc.marshal(e));\n"
		  << "\t} catch (err) {\n"
		  << "\t\tconsole.log(\"!FAIL\");\n"
		  << "\t}\n"
		  << "\tconsole.log(\"" << kDocEnd << "\");\n"
		  << "}\n";
	}
	return s.str();
}

/* Build the binding of `xsd` with its echo driver and run it; the driver's
 * output, or a recorded failure and "". */
static std::string runEcho(const std::string& target, const std::string& xsd,
                           const std::vector<std::string>& docs) {
	const std::string base = xsdtest::baseName(xsd);
	const std::string dir = xsdtest::makeTempDir(base);
	const std::string driver = echoDriver(target, base, docs);
	std::string build, run;
	try {
		const std::string binding =
			xsdtest::generate(TEMPLATES_DIR "/" + target, xsd);
		if (target == kPythonSax) {
			xsdtest::writeFile(dir + "/m.py", binding);
			xsdtest::writeFile(dir + "/echo.py", driver);
			build = "true";
			run = "python3 echo.py";
		} else if (target == kJavaXml) {
			const std::string pkg = dir + "/src/main/java/com/mobitv/app";
			xsdtest::runCommand("mkdir -p '" + pkg + "' && cp '"
			                    JAVA_XML_POM "' pom.xml", dir);
			XsdTools::SplitMarkedFiles(binding, pkg);
			xsdtest::writeFile(pkg + "/RunTest.java", driver);
			build = "mvn -q package";
			run = "java -cp target/my-app-1.0-SNAPSHOT-jar-with-"
			      "dependencies.jar com.mobitv.app.RunTest";
		} else {
			xsdtest::runCommand("cp '" TS_PACKAGE_JSON "' package.json && "
			                    "cp '" TS_TSCONFIG "' tsconfig.json", dir);
			XsdTools::SplitMarkedFiles(binding, dir);
			xsdtest::writeFile(dir + "/RunTest.ts", driver);
			build = "npm install --no-audit --no-fund --prefer-offline"
			        " --cache /tmp/xsdb-ts-npm-cache >/dev/null"
			        " && ./node_modules/.bin/tsc -p tsconfig.json";
			run = "node RunTest.js";
		}
	} catch (std::exception& e) {
		ADD_FAILURE() << target << ": generation failed: " << e.what();
		return std::string();
	}
	const CommandResult built = xsdtest::runCommand(build, dir);
	if (0 != built.exitCode) {
		ADD_FAILURE() << target << ": build failed:\n" << built.output;
		return std::string();
	}
	const CommandResult ran = xsdtest::runCommand(run, dir);
	if (0 != ran.exitCode) {
		ADD_FAILURE() << target << ": echo driver failed:\n" << ran.output;
		return std::string();
	}
	return ran.output;
}

/* What the `target` binding of `xsd` marshals back for each document; ""
 * for a document it could not unmarshal. */
static std::vector<std::string> echo(const std::string& target,
                                     const std::string& xsd,
                                     const std::vector<std::string>& docs) {
	const std::string output = runEcho(target, xsd, docs);
	std::vector<std::string> out;
	size_t from = 0;
	for (size_t i = 0; i < docs.size(); ++i) {
		const size_t end = output.find(kDocEnd, from);
		std::string doc = std::string::npos == end
			? std::string() : output.substr(from, end - from);
		out.push_back(has(doc, "!FAIL") ? std::string() : doc);
		from = std::string::npos == end ? output.size()
		                                : end + sizeof(kDocEnd);
	}
	return out;
}

/* The element tree of `xml` in Clark notation, attributes sorted:
 * `{uri}root[{uri}item,box @id[item]]`. "" when `xml` is not well formed. */
static std::string shape(const std::string& xml) {
	const std::string dir = xsdtest::makeTempDir("shape");
	xsdtest::writeFile(dir + "/doc.xml", xml);
	xsdtest::writeFile(dir + "/shape.py",
		"import sys\n"
		"import xml.etree.ElementTree as E\n"
		"def f(e):\n"
		"    a = ''.join(' @' + k for k in sorted(e.attrib))\n"
		"    c = ','.join(f(x) for x in e)\n"
		"    return e.tag + a + ('[' + c + ']' if c else '')\n"
		"sys.stdout.write(f(E.parse('doc.xml').getroot()))\n");
	const CommandResult run = xsdtest::runCommand("python3 shape.py", dir);
	return 0 == run.exitCode ? run.output : std::string();
}

static std::vector<std::string> docs(const std::string& a,
                                     const std::string& b = std::string(),
                                     const std::string& c = std::string()) {
	std::vector<std::string> out;
	out.push_back(a);
	if (!b.empty())
		out.push_back(b);
	if (!c.empty())
		out.push_back(c);
	return out;
}

/* the three XML targets whose model handling these tests drive directly;
 * the Java and TS ones need their toolchains */
static std::vector<std::string> xmlTargets() {
	std::vector<std::string> out;
	out.push_back(kPythonSax);
	if (xsdtest::programAvailable("mvn") && xsdtest::programAvailable("java"))
		out.push_back(kJavaXml);
	if (xsdtest::programAvailable("node") && xsdtest::programAvailable("npm"))
		out.push_back(kTsXml);
	return out;
}

/* Every XML target echoes `doc` with the element tree `expected`. */
static void expectEchoShape(const std::string& name, const std::string& doc,
                            const std::string& expected) {
	const std::vector<std::string> targets = xmlTargets();
	for (size_t i = 0; i < targets.size(); ++i)
		EXPECT_EQ(expected,
		          shape(echo(targets[i], fixture(name), docs(doc))[0]))
			<< targets[i];
}

/* Build the json-c binding of `xsd` with `driver` and return what it prints. */
static std::string jsonDriverOutput(const std::string& target,
                                    const std::string& xsd,
                                    const std::string& driver) {
	const std::string ext = target == "cpp-json-jsonc" ? ".cpp" : ".c";
	const std::string base = xsdtest::baseName(xsd);
	const std::string dir = xsdtest::makeTempDir(base);
	try {
		XsdTools::SplitMarkedFiles(
			xsdtest::generate(TEMPLATES_DIR "/" + target, xsd), dir);
	} catch (std::exception& e) {
		ADD_FAILURE() << target << ": generation failed: " << e.what();
		return std::string();
	}
	xsdtest::writeFile(dir + "/driver" + ext, driver);
	std::vector<std::string> sources;
	sources.push_back("driver" + ext);
	sources.push_back("json_" + base + ext);
	const CommandResult cc =
		xsdtest::compileJsonC(target, dir, sources, "driver");
	if (0 != cc.exitCode) {
		ADD_FAILURE() << target << ": compile failed:\n" << cc.output;
		return std::string();
	}
	const CommandResult run = xsdtest::runCommand("./driver", dir);
	if (0 != run.exitCode)
		ADD_FAILURE() << target << ": driver failed:\n" << run.output;
	return run.output;
}

/* ---- the model the C++ core emits ---- */

/* A builtin type table carries `builtin = true`; an empty complex element,
 * which is otherwise the same empty table, does not. */
TEST(Model, BuiltinMarksLeafTypesOnly) {
	const std::string named =
		gen("test", fixture("bug_empty_child_builtin_name"));
	EXPECT_FALSE(has(blockOf(named, "gMonthDay = {"), "builtin"));
	EXPECT_TRUE(has(blockOf(named, "int = {"), "builtin = true"));
	const std::string plain = gen("test", fixture("bug_empty_child"));
	EXPECT_FALSE(has(blockOf(plain, "marker = {"), "builtin"));
	EXPECT_TRUE(has(blockOf(plain, "string = {"), "builtin = true"));
}

/* An attribute's type table is a builtin too. */
TEST(Model, BuiltinMarksAttributeTypes) {
	const std::string dump = gen("test", fixture("bug_attr_default_identity"));
	EXPECT_TRUE(has(blockOf(dump, "mode = {"), "builtin = true"));
}

/* A mixed type says so, keeps its attributes, and keeps a child element
 * named `string` instead of losing it to (or under) the mixed text entry. */
TEST(Model, MixedKeepsFlagAttributesAndStringChild) {
	const std::string dump = gen("test", fixture("bug_mixed_string_child"));
	EXPECT_TRUE(has(dump, "mixed = true"));
	EXPECT_TRUE(has(dump, "lang = {"));
	EXPECT_TRUE(has(dump, "note = {"));
	EXPECT_TRUE(anyBlockHas(dump, "string = {", "int = {"));
}

/* The existing mixed fixture: its attribute used to be dropped. */
TEST(Model, MixedTypeKeepsAttribute) {
	const std::string dump = gen("test", fixture("bug_mixed_attribute"));
	EXPECT_TRUE(has(dump, "mixed = true"));
	EXPECT_TRUE(has(dump, "class = {"));
	EXPECT_TRUE(has(dump, "emphasis = {"));
}

/* A recursive reference says how many nearer elements of the same name it
 * passes over; one to the nearest says nothing. */
TEST(Model, RecursiveRefCountsShadowingElements) {
	const std::string dump = gen("test", fixture("bug_recursive_shadowed"));
	EXPECT_TRUE(has(dump, "typeref = a"));
	EXPECT_TRUE(has(dump, "typerefSkip = 1"));
	EXPECT_FALSE(has(gen("test", fixture("bug_recursive_two_contexts")),
	                 "typerefSkip"));
}

/* Each open element holds Lua stack slots; 24 levels overran the stack. */
TEST(Model, DeeplyNestedElementsAreAllEmitted) {
	const std::string dump = gen("test", fixture("bug_deep_nesting"));
	EXPECT_TRUE(has(dump, "e23 = {"));
	EXPECT_TRUE(has(dump, "leaf = {"));
}

/* ---- generation ---- */

/* Every binding and every driver generates for every bug fixture. */
TEST(ModelBug, EveryFixtureGeneratesOnEveryTarget) {
	for (size_t f = 0; f < sizeof(kFixtures) / sizeof(*kFixtures); ++f) {
		for (size_t t = 0; t < kBindingCount; ++t) {
			const std::string binding(kBindings[t]);
			EXPECT_FALSE(gen(binding, fixture(kFixtures[f])).empty());
			EXPECT_FALSE(gen(binding + "-test",
			                 fixture(kFixtures[f])).empty());
		}
	}
}

/* ---- empty complex children ---- */

/* An empty complex child is part of every binding, and of every driver's
 * sample document, so the round-trip corpus exercises it. */
TEST(ModelBug, EmptyChildIsEmittedEverywhere) {
	for (size_t t = 0; t < kBindingCount; ++t) {
		const std::string binding(kBindings[t]);
		EXPECT_TRUE(has(gen(binding, fixture("bug_empty_child")), "marker"))
			<< binding;
		EXPECT_TRUE(has(gen(binding + "-test", fixture("bug_empty_child")),
		                "marker")) << binding << "-test";
	}
}

TEST(ModelBug, EmptyChildSurvivesXmlRoundTrip) {
	expectEchoShape("bug_empty_child",
	                "<root><marker/><label>x</label></root>",
	                "root[marker,label]");
}

/* The same when the element is named like a builtin type. */
TEST(ModelBug, EmptyChildNamedLikeBuiltinIsEmittedEverywhere) {
	const std::string xsd = fixture("bug_empty_child_builtin_name");
	for (size_t t = 0; t < kBindingCount; ++t) {
		const std::string binding(kBindings[t]);
		EXPECT_TRUE(has(gen(binding, xsd), "gMonthDay")) << binding;
		EXPECT_TRUE(has(gen(binding + "-test", xsd), "gMonthDay"))
			<< binding << "-test";
	}
}

TEST(ModelBug, EmptyChildNamedLikeBuiltinSurvivesXmlRoundTrip) {
	expectEchoShape("bug_empty_child_builtin_name",
	                "<root><gMonthDay/><count>5</count></root>",
	                "root[gMonthDay,count]");
}

/* ---- cardinality and type identity ---- */

/* What a json-c binding marshals for bug_occurs_per_parent with one `item`
 * under each of single, many, alpha/list and beta/list. */
static const char kOccursCDriver[] =
	"#include <stdio.h>\n"
	"#include <stdlib.h>\n"
	"#include <string.h>\n"
	"#include \"json_bug_occurs_per_parent.h\"\n"
	"static void* rc(struct json_marshaller* m, void* p, size_t s) {\n"
	"\t(void)m;\n"
	"\tif (0 == s) { free(p); return NULL; }\n"
	"\treturn realloc(p, s);\n"
	"}\n"
	"int main(void) {\n"
	"\tjson_marshaller m;\n"
	"\tjson_root root; json_single single; json_many many;\n"
	"\tjson_alpha alpha; json_beta beta; json_list list; json_list1 list1;\n"
	"\tjson_item item;\n"
	"\tjson_buffer out;\n"
	"\tmemset(&m, 0, sizeof(m)); memset(&root, 0, sizeof(root));\n"
	"\tmemset(&single, 0, sizeof(single)); memset(&many, 0, sizeof(many));\n"
	"\tmemset(&alpha, 0, sizeof(alpha)); memset(&beta, 0, sizeof(beta));\n"
	"\tmemset(&list, 0, sizeof(list)); memset(&list1, 0, sizeof(list1));\n"
	"\tmemset(&item, 0, sizeof(item));\n"
	"\tm.realloc = rc;\n"
	"\titem.pContent_ = (char*)\"x\";\n"
	"\tjson_marshal_bug_occurs_per_parent_xsd d = json_marshal(&m);\n"
	"\tjson_marshal_root r = d.marshal_root(&m, &root, d.pSelf);\n"
	"\tjson_marshal_single s = r.marshal_single(&m, &single, r.pSelf);\n"
	"\ts.marshal_item(&m, &item, s.pSelf);\n"
	"\tjson_marshal_many n = r.marshal_many(&m, &many, r.pSelf);\n"
	"\tn.marshal_item(&m, &item, n.pSelf);\n"
	"\tjson_marshal_alpha a = r.marshal_alpha(&m, &alpha, r.pSelf);\n"
	"\tjson_marshal_list al = a.marshal_list(&m, &list, a.pSelf);\n"
	"\tal.marshal_item(&m, &item, al.pSelf);\n"
	"\tjson_marshal_beta b = r.marshal_beta(&m, &beta, r.pSelf);\n"
	"\tjson_marshal_list1 bl = b.marshal_list1(&m, &list1, b.pSelf);\n"
	"\tbl.marshal_item(&m, &item, bl.pSelf);\n"
	"\tout = json_marshal_flush(&m, 1);\n"
	"\tfwrite(out.pBuf_, 1, out.used_, stdout);\n"
	"\treturn 0;\n"
	"}\n";

static const char kOccursCppDriver[] =
	"#include <cstdio>\n"
	"#include \"json_bug_occurs_per_parent.h\"\n"
	"int main() {\n"
	"\tjson_marshaller m;\n"
	"\tjson_root root; json_single single; json_many many;\n"
	"\tjson_alpha alpha; json_beta beta; json_list list; json_list1 list1;\n"
	"\tjson_item item;\n"
	"\titem.Content_ = \"x\";\n"
	"\tjson_marshal_bug_occurs_per_parent_xsd d = json_marshal(m);\n"
	"\tjson_marshal_root r = d.marshal_root(&m, &root, d.pSelf);\n"
	"\tjson_marshal_single s = r.marshal_single(&m, &single, r.pSelf);\n"
	"\ts.marshal_item(&m, &item, s.pSelf);\n"
	"\tjson_marshal_many n = r.marshal_many(&m, &many, r.pSelf);\n"
	"\tn.marshal_item(&m, &item, n.pSelf);\n"
	"\tjson_marshal_alpha a = r.marshal_alpha(&m, &alpha, r.pSelf);\n"
	"\tjson_marshal_list al = a.marshal_list(&m, &list, a.pSelf);\n"
	"\tal.marshal_item(&m, &item, al.pSelf);\n"
	"\tjson_marshal_beta b = r.marshal_beta(&m, &beta, r.pSelf);\n"
	"\tjson_marshal_list1 bl = b.marshal_list1(&m, &list1, b.pSelf);\n"
	"\tbl.marshal_item(&m, &item, bl.pSelf);\n"
	"\tconst json_buffer out = json_marshal_flush(m, true);\n"
	"\tstd::fwrite(out.data(), 1, out.size(), stdout);\n"
	"\treturn 0;\n"
	"}\n";

/* A child is a JSON array exactly where its own parent repeats it: `item`
 * is one type used both ways, and the two `list` elements, alike but for
 * the cardinality of `item`, are two types. */
static void expectPerParentArrays(const std::string& target,
                                  const std::string& driver) {
	const std::string json = strip(jsonDriverOutput(
		target, fixture("bug_occurs_per_parent"), driver));
	EXPECT_TRUE(has(json, "\"single\":{\"item\":")) << json;
	EXPECT_FALSE(has(json, "\"single\":{\"item\":[")) << json;
	EXPECT_TRUE(has(json, "\"many\":{\"item\":[")) << json;
	EXPECT_TRUE(has(json, "\"alpha\":{\"list\":{\"item\":[")) << json;
	EXPECT_TRUE(has(json, "\"beta\":{\"list\":{\"item\":")) << json;
	EXPECT_FALSE(has(json, "\"beta\":{\"list\":{\"item\":[")) << json;
}

TEST(ModelBug, CardinalityIsPerParentCJson) {
	expectPerParentArrays("c-json-jsonc", kOccursCDriver);
}

TEST(ModelBug, CardinalityIsPerParentCppJson) {
	expectPerParentArrays("cpp-json-jsonc", kOccursCppDriver);
}

/* Two same-named elements that differ only in an attribute default are two
 * types: every binding carries both defaults. */
TEST(ModelBug, AttributeDefaultKeepsTypesApart) {
	const std::string xsd = fixture("bug_attr_default_identity");
	for (size_t t = 0; t < kBindingCount; ++t) {
		const std::string out = gen(kBindings[t], xsd);
		EXPECT_TRUE(has(out, "fastmode")) << kBindings[t];
		EXPECT_TRUE(has(out, "slowmode")) << kBindings[t];
	}
}

/* ---- dispatch ---- */

/* A child's type is chosen by its parent, not by its name alone: each `id`
 * value is invalid for the other `id` type. */
TEST(ModelBug, SameNamedChildrenDispatchPerParent) {
	const std::string doc = "<record><alpha><id>red</id></alpha>"
	                        "<beta><id>1500</id></beta></record>";
	const std::vector<std::string> targets = xmlTargets();
	for (size_t i = 0; i < targets.size(); ++i) {
		const std::string out =
			echo(targets[i], fixture("bug_same_name_dispatch"), docs(doc))[0];
		EXPECT_EQ("record[alpha[id],beta[id]]", shape(out)) << targets[i];
		EXPECT_TRUE(has(out, "red") && has(out, "1500")) << targets[i];
	}
}

/* ---- namespaces ---- */

static const char kFormShape[] =
	"{urn:example:form}root[{urn:example:form}item,box[item]]";
static const char kLocalShape[] = "{urn:example:local}root[box[leaf]]";
static const char kShopShape[] =
	"{urn:example:shop}order[{urn:example:shop}address @city,"
	"{urn:example:shop}shipTo @{urn:example:shop}code"
	"[{urn:example:geo}address @city]]";

/* Namespace membership is per element: of two `item` elements, the
 * qualified one is written in the target namespace and the other in none. */
TEST(ModelBug, NamespaceFormIsPerElement) {
	expectEchoShape("bug_ns_mixed_form",
		"<p:root xmlns:p=\"urn:example:form\"><p:item>x</p:item>"
		"<box><item>5</item></box></p:root>", kFormShape);
}

/* Unqualified locals stay out of the target namespace. */
TEST(ModelBug, UnqualifiedLocalsStayOutOfNamespace) {
	expectEchoShape("bug_ns_unqualified_local",
		"<p:root xmlns:p=\"urn:example:local\"><box><leaf>x</leaf></box>"
		"</p:root>", kLocalShape);
}

/* A binding over two namespaces writes each element and attribute in its
 * own. */
TEST(ModelBug, TwoNamespacesStayApart) {
	expectEchoShape("bug_ns_two_namespaces",
		"<s:order xmlns:s=\"urn:example:shop\" xmlns:g=\"urn:example:geo\">"
		"<s:address city=\"A\"/><s:shipTo s:code=\"7\">"
		"<g:address city=\"B\"/></s:shipTo></s:order>", kShopShape);
}

/* Names match on namespace URI, whatever the prefix: a default-namespace
 * document reads the same, and the same names in another namespace, or a
 * local wrongly placed in the target namespace, do not. */
TEST(ModelBug, NamesMatchOnNamespaceUri) {
	const std::vector<std::string> targets = xmlTargets();
	for (size_t i = 0; i < targets.size(); ++i) {
		const std::vector<std::string> form = echo(
			targets[i], fixture("bug_ns_mixed_form"), docs(
				"<root xmlns=\"urn:example:form\"><item>x</item>"
				"<box xmlns=\"\"><item>5</item></box></root>",
				"<p:root xmlns:p=\"urn:example:wrong\"><p:item>x</p:item>"
				"<box><item>5</item></box></p:root>"));
		EXPECT_EQ(kFormShape, shape(form[0])) << targets[i];
		EXPECT_NE(kFormShape, shape(form[1])) << targets[i];
		const std::vector<std::string> local = echo(
			targets[i], fixture("bug_ns_unqualified_local"), docs(
				"<root xmlns=\"urn:example:local\"><box><leaf>x</leaf></box>"
				"</root>"));
		EXPECT_FALSE(has(shape(local[0]), "leaf")) << targets[i];
	}
}

/* ---- mixed content ---- */

/* The text, the attribute and a child element named `string` all survive. */
TEST(ModelBug, MixedContentKeepsTextAttributeAndStringChild) {
	const std::string doc =
		"<para lang=\"en\">hello<string>5</string><note>n</note></para>";
	const std::vector<std::string> targets = xmlTargets();
	for (size_t i = 0; i < targets.size(); ++i) {
		const std::string out =
			echo(targets[i], fixture("bug_mixed_string_child"), docs(doc))[0];
		EXPECT_EQ("para @lang[string,note]", shape(out)) << targets[i];
		EXPECT_TRUE(has(out, "hello")) << targets[i];
	}
}

/* ---- recursion ---- */

/* Two `item` elements of the same shape that recurse into different `wrap`
 * types are two types: each side keeps its own attribute at every depth. */
TEST(ModelBug, RecursiveTypesInTwoContextsStayApart) {
	expectEchoShape("bug_recursive_two_contexts",
		"<root><left><wrap color=\"red\"><item><wrap color=\"blue\"/></item>"
		"</wrap></left><right><wrap weight=\"5\"><item><wrap weight=\"6\"/>"
		"</item></wrap></right></root>",
		"root[left[wrap @color[item[wrap @color]]],"
		"right[wrap @weight[item[wrap @weight]]]]");
}

/* The local `a` (with `x`) refers back to the global `a` (with `b`), not to
 * itself, although it is the nearest enclosing element of that name. */
TEST(ModelBug, ShadowedRecursiveRefReachesTheOuterElement) {
	const std::string xsd = fixture("bug_recursive_shadowed");
	expectEchoShape("bug_recursive_shadowed",
	                "<a><b><a x=\"1\"><a><b/></a></a></b></a>",
	                "a[b[a @x[a[b]]]]");
	EXPECT_TRUE(has(strip(gen("python-json", xsd)),
	                "json_a1._children={\"a\":\"a\"}"));
	/* the global `a` is accepted under the local one and the document */
	EXPECT_TRUE(has(gen("c-xml-expat", xsd),
	                "parentId == XML_ELMID_a1 || parentId == XML_ELMID_document"));
	EXPECT_TRUE(has(strip(gen("java-json.org", xsd)), "privateA_a=null;"));
}

/* The reverse: a type that recurses into itself under a same-named global
 * element keeps recursing into itself (`y` at every depth). */
TEST(ModelBug, RecursiveRefIgnoresOuterNamesake) {
	const std::string xsd = fixture("bug_recursive_namesake");
	expectEchoShape("bug_recursive_namesake",
	                "<a><b><a y=\"1\"><a y=\"2\"><a y=\"3\"/></a></a></b></a>",
	                "a[b[a @y[a @y[a @y]]]]");
	EXPECT_TRUE(has(strip(gen("java-json.org", xsd)),
	                "publicclassA23implementsMarshalable{privateA23_a=null;"));
}
