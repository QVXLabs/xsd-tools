/*
 * roundtrip_util.hpp
 *
 * Helpers for the auto-generated round-trip gtest cases: generate bindings
 * in-process via libxsdb, then build/run the generated code in its target
 * language and report success. Paths to templates / toolchain bits arrive as
 * compile definitions from CMake (TEMPLATES_DIR, LIBB64_*, EXPAT_*, ...).
 *
 *  This file is part of xsd-tools.
 */
#ifndef XSDB_ROUNDTRIP_UTIL_HPP
#define XSDB_ROUNDTRIP_UTIL_HPP

#include <string>
#include <vector>
#include <gtest/gtest.h>

namespace xsdtest {
	/* xsd path -> basename without directory or extension. */
	std::string baseName(const std::string& xsdPath);

	/* True if `prog` resolves on PATH (used to GTEST_SKIP() gated legs). */
	bool programAvailable(const std::string& prog);

	/* Generate `templatePath` against `xsdPath` via libxsdb, returning the
	 * generated text. `templateArgs` are alternating key/value template
	 * arguments. Throws on generation failure. */
	std::string generate(const std::string& templatePath,
	                     const std::string& xsdPath);
	std::string generate(const std::string& templatePath,
	                     const std::string& xsdPath,
	                     const std::vector<std::string>& templateArgs);

	struct CommandResult {
		bool launched;
		int exitCode;
		std::string output;
	};

	/* Run `cmd` in `workdir`, capturing combined stdout+stderr. */
	CommandResult runCommand(const std::string& cmd,
	                         const std::string& workdir);

	void writeFile(const std::string& path, const std::string& content);

	/* A fresh /tmp/xsdb-rt-<tag>-XXXXXX directory, empty on failure. */
	std::string makeTempDir(const std::string& tag);

	/* The expat targets ("c-xml-expat", "c-xml-expat-dom", "cpp-xml-expat")
	 * for hand-written drivers. emitExpatBinding generates + splits the
	 * binding into `dir` and returns its source files (.c/.cpp);
	 * compileExpat builds `sources` (relative to `dir`) against expat +
	 * libb64 into `out`, or only syntax-checks them when `out` is empty;
	 * expatRoundtrip runs the target's generated `-test` driver. */
	std::vector<std::string> emitExpatBinding(
		const std::string& target, const std::string& xsdPath,
		const std::string& dir,
		const std::vector<std::string>& templateArgs =
			std::vector<std::string>());
	CommandResult compileExpat(const std::string& target,
	                           const std::string& dir,
	                           const std::vector<std::string>& sources,
	                           const std::string& out,
	                           const std::string& extraFlags = std::string());
	::testing::AssertionResult expatRoundtrip(
		const std::string& target, const std::string& xsdPath,
		const std::vector<std::string>& templateArgs =
			std::vector<std::string>(),
		const std::string& extraFlags = std::string());

	/* The json-c targets ("c-json-jsonc", "cpp-json-jsonc") for hand-written
	 * drivers: build `sources` (relative to `dir`) against json-c + libb64
	 * into `out`. */
	CommandResult compileJsonC(const std::string& target,
	                           const std::string& dir,
	                           const std::vector<std::string>& sources,
	                           const std::string& out);

	/* python-sax: emit binding + self-checking driver, run the driver
	 * (marshal(unmarshal(x)) == x), assert clean exit. */
	::testing::AssertionResult pythonRoundtrip(const std::string& xsdPath);

	/* python-json: emit binding + self-checking driver, run the driver
	 * (marshal(unmarshal(doc)) == doc), assert clean exit. */
	::testing::AssertionResult pythonJsonRoundtrip(const std::string& xsdPath);

	/* c-xml-expat / c-xml-expat-dom: emit + split multi-file C binding and
	 * driver, compile (libb64 + expat) and run. */
	::testing::AssertionResult cExpatRoundtrip(const std::string& xsdPath);
	::testing::AssertionResult cExpatDomRoundtrip(const std::string& xsdPath);

	/* c-json-jsonc: emit + split multi-file C binding and driver, compile
	 * (libb64 + json-c) and run. */
	::testing::AssertionResult cJsonRoundtrip(const std::string& xsdPath);

	/* cpp-xml-expat: emit + split multi-file C++11 binding and driver,
	 * compile (libb64 + expat) at -std=c++11 -pedantic -Werror and run. */
	::testing::AssertionResult cppXmlRoundtrip(const std::string& xsdPath);

	/* cpp-json-jsonc: emit + split multi-file C++11 binding and driver,
	 * compile (libb64 + json-c) at -std=c++11 and run. */
	::testing::AssertionResult cppJsonRoundtrip(const std::string& xsdPath);

	/* ts-xml: emit TS binding + driver into a pinned npm project (fast-xml-
	 * parser), tsc + node and run. GTEST_SKIPs without node/tsc. */
	::testing::AssertionResult tsXmlRoundtrip(const std::string& xsdPath);

	/* java-json.org: emit binding + driver into a Maven project, mvn package
	 * and run. Caller GTEST_SKIPs when mvn/JDK are unavailable. */
	::testing::AssertionResult javaRoundtrip(const std::string& xsdPath);

	/* java-xml-stax: emit StAX binding + driver into a Maven project (no
	 * external deps), mvn package and run. GTEST_SKIPs without mvn/JDK. */
	::testing::AssertionResult javaXmlRoundtrip(const std::string& xsdPath);
}

#endif /* XSDB_ROUNDTRIP_UTIL_HPP */
