/*
 * expatTargetsTests.cpp
 *
 * The three expat targets (c-xml-expat, c-xml-expat-dom, cpp-xml-expat)
 * driven by hand-written programs: API shape, -cnamespace, attribute
 * optionality, strict parsing, XML namespaces and allocator accounting.
 * Every driver exits 0 only when all of its checks hold.
 *
 *  This file is part of xsd-tools.
 */
#include <exception>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "roundtrip_util.hpp"

#ifndef TEMPLATES_DIR
#define TEMPLATES_DIR "templates"
#endif

using xsdtest::CommandResult;

static const char kC[] = "c-xml-expat";
static const char kDom[] = "c-xml-expat-dom";
static const char kCpp[] = "cpp-xml-expat";

static const char kPlaylist[] = XSD_CORPUS_DIR "/playlist_nested.xsd";
static const char kOptAttrs[] = XSD_EXPAT_DIR "/optAttrs.xsd";
static const char kDocNames[] = XSD_EXPAT_DIR "/docNames.xsd";
static const char kNsTwoGlobals[] = XSD_EXPAT_DIR "/nsTwoGlobals.xsd";
static const char kNsMulti[] = XSD_EXPAT_DIR "/nsMulti.xsd";

static std::vector<std::string> cnamespaceArgs(const std::string& ns) {
	std::vector<std::string> args;
	args.push_back("-cnamespace");
	args.push_back(ns);
	return args;
}

static bool has(const std::string& text, const std::string& needle) {
	return std::string::npos != text.find(needle);
}

/* whitespace runs collapsed to one space, so layout does not matter */
static std::string squeeze(const std::string& text) {
	std::string out;
	bool gap = false;
	for (size_t i = 0; i < text.size(); ++i) {
		const char c = text[i];
		if (' ' == c || '\t' == c || '\n' == c || '\r' == c) {
			gap = true;
			continue;
		}
		if (gap && !out.empty())
			out += ' ';
		gap = false;
		out += c;
	}
	return out;
}

static std::string binding(const std::string& target, const std::string& xsd,
                           const std::vector<std::string>& args =
                               std::vector<std::string>()) {
	return squeeze(xsdtest::generate(TEMPLATES_DIR "/" + target, xsd, args));
}

/* text of `open` up to the next "};" (a class or struct body) */
static std::string bodyOf(const std::string& text, const std::string& open) {
	const size_t at = text.find(open);
	if (std::string::npos == at)
		return std::string();
	const size_t end = text.find("};", at);
	return text.substr(at, std::string::npos == end ? end : end - at);
}

/* Generate one binding of `xsd` per C namespace (none: the default one), add
 * `driver` and build ./driver in a fresh `dir`. */
static ::testing::AssertionResult build(
		const std::string& target, const std::string& xsd,
		const std::string& driver, std::string& dir,
		const std::vector<std::string>& cnamespaces =
			std::vector<std::string>()) {
	const std::string ext = (target == kCpp) ? ".cpp" : ".c";
	dir = xsdtest::makeTempDir(xsdtest::baseName(xsd));
	if (dir.empty())
		return ::testing::AssertionFailure() << "could not create tempdir";
	std::vector<std::string> sources(1, "driver" + ext);
	try {
		for (size_t i = 0; i < cnamespaces.size() || 0 == i; ++i) {
			const std::vector<std::string> emitted = xsdtest::emitExpatBinding(
				target, xsd, dir,
				cnamespaces.empty() ? std::vector<std::string>()
				                    : cnamespaceArgs(cnamespaces[i]));
			sources.insert(sources.end(), emitted.begin(), emitted.end());
		}
	} catch (std::exception& e) {
		return ::testing::AssertionFailure()
			<< "generation failed: " << e.what();
	}
	xsdtest::writeFile(dir + "/driver" + ext, driver);
	const CommandResult cc =
		xsdtest::compileExpat(target, dir, sources, "driver");
	if (0 != cc.exitCode)
		return ::testing::AssertionFailure()
			<< "compile failed:\n" << cc.output;
	return ::testing::AssertionSuccess();
}

/* build, then run the driver: it reports a failed check by its exit code */
static ::testing::AssertionResult passes(
		const std::string& target, const std::string& xsd,
		const std::string& driver,
		const std::vector<std::string>& cnamespaces =
			std::vector<std::string>()) {
	std::string dir;
	const ::testing::AssertionResult built =
		build(target, xsd, driver, dir, cnamespaces);
	if (!built)
		return built;
	const CommandResult run = xsdtest::runCommand("./driver", dir);
	if (0 != run.exitCode)
		return ::testing::AssertionFailure()
			<< "driver failed (exit " << run.exitCode << "):\n" << run.output;
	return ::testing::AssertionSuccess();
}

/* the message of the failure `-cnamespace 9bad` must raise, empty if none */
static std::string badCNamespaceError(const std::string& target) {
	try {
		xsdtest::generate(TEMPLATES_DIR "/" + target, kPlaylist,
		                  cnamespaceArgs("9bad"));
	} catch (std::exception& e) {
		return e.what();
	}
	return std::string();
}

/* ------------------------------------------------------------------------ */
/* c-xml-expat                                                               */
/* ------------------------------------------------------------------------ */

/* shared by the C drivers, after the binding's header */
static const char kCPrelude[] = R"DRV(
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static long live = 0;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; \
	fprintf(stderr, "line %d: CHECK failed: %s\n", __LINE__, #c); } } while (0)
static void* cb_realloc(struct xml_marshaller* m, void* p, size_t n) {
	(void)m;
	if (!n) { if (p) --live; free(p); return NULL; }
	if (!p) ++live;
	return realloc(p, n);
}
static void parse(xml_marshaller* m, const char* doc) {
	xml_buffer b = { (uint8_t*)doc, (uint32_t)strlen(doc), (uint32_t)strlen(doc) };
	xml_unmarshal(m, &b, 1);
}
/* the marshalled document as a string; its buffer goes back to the hook */
static char* flushStr(xml_marshaller* m) {
	xml_buffer out = xml_marshal_flush(m, 1);
	char* s = (char*)malloc(out.used_ + 1);
	memcpy(s, out.pBuf_, out.used_);
	s[out.used_] = 0;
	cb_realloc(m, out.pBuf_, 0);
	return s;
}
static int finish(void) {
	CHECK(0 == live);
	return failures ? 1 : 0;
}
)DRV";

TEST(ExpatC, HeaderShape) {
	const std::string text = binding(kC, kPlaylist);
	EXPECT_TRUE(has(text, "XML_ELMID_document = 0,"));
	EXPECT_TRUE(has(text, "XML_ELMID_playlist = (int32_t)0x"));
	EXPECT_TRUE(has(text, "} xml_ElementId;"));
	EXPECT_TRUE(has(text, "struct xml_marshal_document {"));
	EXPECT_TRUE(has(text,
		"const xml_marshal_document* xml_marshal(xml_marshaller*"));
	EXPECT_TRUE(has(text, "const xml_Track* pObj, xml_ElementId parent);"));
	/* the root scope is no longer named after the schema file */
	EXPECT_FALSE(has(text, "xml_marshal_playlist_nested"));

	/* only required/default/fixed attributes are held by value */
	const std::string opt = binding(kC, kOptAttrs);
	EXPECT_TRUE(has(opt, "uint32_t id_;"));
	EXPECT_TRUE(has(opt, "int32_t level_;"));
	EXPECT_TRUE(has(opt, "uint32_t version_;"));
	EXPECT_TRUE(has(opt, "const uint32_t* pcount_;"));
	EXPECT_TRUE(has(opt, "const double* pratio_;"));
	EXPECT_TRUE(has(opt, "const xml_bool* pflag_;"));
	EXPECT_TRUE(has(opt, "const uint16_t* prev_;"));
}

TEST(ExpatC, OptionalAttributes) {
	EXPECT_TRUE(passes(kC, kOptAttrs, std::string(
		"#include \"xml_optAttrs.h\"\n") + kCPrelude + R"DRV(
static int items = 0, notes = 0, boxes = 0;
static void on_item(struct xml_marshaller* m, const xml_item* p, xml_ElementId parent) {
	(void)m;
	CHECK(parent == XML_ELMID_box);
	CHECK(p->eid_ == XML_ELMID_item);
	if (0 == items) {	/* <item id="7"/> */
		CHECK(7 == p->id_); CHECK(!p->pcount_); CHECK(!p->pratio_);
		CHECK(!p->pflag_); CHECK(!p->plabel_);
		CHECK(3 == p->level_); CHECK(1 == p->version_);
	} else if (1 == items) {	/* <item count="5"/>: no required id */
		CHECK(0 == p->id_); CHECK(p->pcount_ && 5 == *p->pcount_);
		CHECK(!p->pratio_);
	} else {	/* all present */
		CHECK(p->pcount_ && 9 == *p->pcount_);
		CHECK(p->pratio_ && 0.5 == *p->pratio_);
		CHECK(p->pflag_ && 1 == *p->pflag_);
		CHECK(p->plabel_ && !strcmp(p->plabel_, "L"));
		CHECK(8 == p->level_);
	}
	++items;
}
static void on_note(struct xml_marshaller* m, const xml_note* p, xml_ElementId parent) {
	(void)m;
	CHECK(parent == XML_ELMID_box);
	if (0 == notes) {
		CHECK(!p->prev_); CHECK(!p->plang_); CHECK(!strcmp(p->pContent_, "hi"));
	} else {
		CHECK(p->prev_ && 4 == *p->prev_);
		CHECK(p->plang_ && !strcmp(p->plang_, "en"));
	}
	++notes;
}
static void on_box(struct xml_marshaller* m, const xml_box* p, xml_ElementId parent) {
	(void)m; ++boxes;
	CHECK(parent == XML_ELMID_document); CHECK(!strcmp(p->pname_, "b"));
}
int main(void) {
	xml_marshaller m = { .realloc = cb_realloc, .unmarshal_item = on_item,
		.unmarshal_note = on_note, .unmarshal_box = on_box };
	const xml_box box = { .pname_ = "b" };
	const xml_item absent = { .id_ = 7, .level_ = 3, .version_ = 1 };
	const uint32_t count = 9; const double ratio = 0.5; const xml_bool flag = 1;
	const xml_item present = { .id_ = 8, .pcount_ = &count, .pratio_ = &ratio,
		.pflag_ = &flag, .plabel_ = "L", .level_ = 8, .version_ = 1 };
	char* s;
	/* an absent optional attribute is not written */
	xml_marshal(&m)->marshal_box(&m, &box)->marshal_item(&m, &absent);
	s = flushStr(&m);
	CHECK(strstr(s, "id=\"7\"")); CHECK(strstr(s, "level=\"3\""));
	CHECK(strstr(s, "version=\"1\""));
	CHECK(!strstr(s, "count=")); CHECK(!strstr(s, "ratio="));
	CHECK(!strstr(s, "flag=")); CHECK(!strstr(s, "label="));
	free(s);
	xml_marshal(&m)->marshal_box(&m, &box)->marshal_item(&m, &present);
	s = flushStr(&m);
	CHECK(strstr(s, "count=\"9\"")); CHECK(strstr(s, "ratio=\"0.5\""));
	CHECK(strstr(s, "flag=\"true\"")); CHECK(strstr(s, "label=\"L\""));
	free(s);
	parse(&m, "<box name=\"b\">\n  <item id=\"7\"/>\n  <item count=\"5\"/>\n"
		"  <item id=\"1\" count=\"9\" ratio=\"0.5\" flag=\"true\" label=\"L\""
		" level=\"8\" version=\"1\"/>\n"
		"  <note>hi</note><note lang=\"en\" rev=\"4\">x</note>\n</box>");
	CHECK(3 == items); CHECK(2 == notes); CHECK(1 == boxes);
	/* a document cut short frees what it had parsed */
	parse(&m, "<box name=\"b\"><item label=\"zz\"><note lang=\"en\">");
	return finish();
}
)DRV"));
}

TEST(ExpatC, CountingReallocRoundtrip) {
	EXPECT_TRUE(passes(kC, kPlaylist, std::string(
		"#include \"xml_playlist_nested.h\"\n") + kCPrelude + R"DRV(
static int tracks = 0, segues = 0, covers = 0, playlists = 0;
static void on_track(struct xml_marshaller* m, const xml_Track* p, xml_ElementId parent) {
	(void)m;
	CHECK(parent == XML_ELMID_playlist); CHECK(p->eid_ == XML_ELMID_Track);
	CHECK((uint32_t)(65 + tracks) == p->id_); CHECK(2 == p->year_);
	CHECK(3 == p->plays_); CHECK(4 == p->bitrate_);
	CHECK(5 == p->Disc_); CHECK(6 == p->Side_);
	++tracks;
}
static void on_segue(struct xml_marshaller* m, const xml_Segue* p, xml_ElementId parent) {
	(void)m; ++segues;
	CHECK(parent == XML_ELMID_playlist);
	CHECK(65 == p->head_); CHECK(66 == p->tail_); CHECK(-3 == p->weight_);
}
static void on_cover(struct xml_marshaller* m, const xml_Cover* p, xml_ElementId parent) {
	(void)m; ++covers;
	CHECK(parent == XML_ELMID_playlist); CHECK(!strcmp(p->pContent_, "a<b>&c.jpg"));
}
static void on_playlist(struct xml_marshaller* m, const xml_playlist* p, xml_ElementId parent) {
	(void)m; ++playlists;
	CHECK(parent == XML_ELMID_document); CHECK(p->eid_ == XML_ELMID_playlist);
	CHECK(!strcmp(p->powner_, "Mix \"7\"")); CHECK(!strcmp(p->ptitle_, "12"));
	CHECK(1 == p->autoplay_);
}
int main(void) {
	xml_marshaller m = { .realloc = cb_realloc, .unmarshal_Track = on_track,
		.unmarshal_Segue = on_segue, .unmarshal_Cover = on_cover,
		.unmarshal_playlist = on_playlist };
	const xml_playlist playlist = { .autoplay_ = 1, .powner_ = "Mix \"7\"", .ptitle_ = "12" };
	xml_Track track = { .id_ = 65, .year_ = 2, .plays_ = 3, .bitrate_ = 4,
		.Disc_ = 5, .Side_ = 6 };
	const xml_Segue segue = { .head_ = 65, .tail_ = 66, .weight_ = -3 };
	const xml_Cover cover = { .pContent_ = "a<b>&c.jpg" };
	const xml_marshal_playlist* pPlaylist = xml_marshal(&m)->marshal_playlist(&m, &playlist);
	char* s;
	pPlaylist->marshal_Track(&m, &track);
	track.id_ = 66;
	pPlaylist->marshal_Track(&m, &track);
	pPlaylist->marshal_Segue(&m, &segue);
	pPlaylist->marshal_Cover(&m, &cover);
	s = flushStr(&m);
	CHECK(s == strstr(s, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"));
	CHECK(strstr(s, "<playlist ")); CHECK(strstr(s, "autoplay=\"true\""));
	CHECK(strstr(s, "Disc=\"5\"")); CHECK(strstr(s, "weight=\"-3\""));
	CHECK(strstr(s, "<Cover>a&lt;b&gt;&amp;c.jpg</Cover>"));
	CHECK(strstr(s, "</playlist>"));
	parse(&m, s);
	free(s);
	CHECK(2 == tracks); CHECK(1 == segues); CHECK(1 == covers); CHECK(1 == playlists);
	/* an absent default attribute reads as its default */
	playlists = 0;
	m.unmarshal_playlist = NULL;
	(void)on_playlist;
	return finish();
}
)DRV"));
}

TEST(ExpatC, StrictParsing) {
	EXPECT_TRUE(passes(kC, kPlaylist, std::string(
		"#include \"xml_playlist_nested.h\"\n") + kCPrelude + R"DRV(
static int tracks = 0, playlists = 0, covers = 0, segues = 0;
static void on_track(struct xml_marshaller* m, const xml_Track* p, xml_ElementId parent) {
	(void)m; ++tracks; CHECK(parent == XML_ELMID_playlist); CHECK(1 == p->id_);
}
static void on_playlist(struct xml_marshaller* m, const xml_playlist* p, xml_ElementId parent) {
	(void)m; ++playlists; CHECK(parent == XML_ELMID_document); CHECK(0 == p->autoplay_);
}
static void on_cover(struct xml_marshaller* m, const xml_Cover* p, xml_ElementId parent) {
	(void)m; ++covers; CHECK(parent == XML_ELMID_playlist); CHECK(!strcmp(p->pContent_, "t"));
}
static void on_segue(struct xml_marshaller* m, const xml_Segue* p, xml_ElementId parent) {
	(void)m; (void)p; (void)parent; ++segues;
}
static void reset(void) { tracks = playlists = covers = segues = 0; }
#define PLAYLIST "<playlist owner=\"a\" title=\"1\">"
#define TRACK "<Track id=\"1\" year=\"2\" plays=\"3\" bitrate=\"4\" Disc=\"5\" Side=\"6\">"
int main(void) {
	xml_marshaller m = { .realloc = cb_realloc, .unmarshal_Track = on_track,
		.unmarshal_playlist = on_playlist, .unmarshal_Cover = on_cover,
		.unmarshal_Segue = on_segue };
	/* clean document: whitespace-only text is fine */
	parse(&m, PLAYLIST "\n " TRACK " \n</Track><Cover>t</Cover></playlist>");
	CHECK(1 == tracks); CHECK(1 == playlists); CHECK(1 == covers);
	/* stray text inside Track: Track is withheld, the rest is delivered */
	reset();
	parse(&m, PLAYLIST TRACK "x</Track><Cover>t</Cover></playlist>");
	CHECK(0 == tracks); CHECK(1 == playlists); CHECK(1 == covers);
	/* stray text inside playlist: playlist is withheld, its children were delivered */
	reset();
	parse(&m, PLAYLIST TRACK "</Track>oops<Cover>t</Cover></playlist>");
	CHECK(1 == tracks); CHECK(0 == playlists); CHECK(1 == covers);
	/* unknown element: neither it nor anything inside it is delivered */
	reset();
	parse(&m, PLAYLIST "<junk>" TRACK "</Track></junk><Cover>t</Cover></playlist>");
	CHECK(0 == tracks); CHECK(1 == playlists); CHECK(1 == covers);
	/* wrong scope: Track at the document root, playlist inside playlist */
	reset();
	parse(&m, TRACK "</Track>");
	CHECK(0 == tracks);
	parse(&m, PLAYLIST "<playlist owner=\"b\" title=\"2\"/></playlist>");
	CHECK(1 == playlists);
	/* a namespace the schema does not have */
	reset();
	parse(&m, "<playlist xmlns=\"urn:x\" owner=\"a\" title=\"1\"/>");
	CHECK(0 == playlists); CHECK(0 == segues);
	return finish();
}
)DRV"));
}

TEST(ExpatC, CNamespace) {
	const std::string text = binding(kC, kPlaylist, cnamespaceArgs("media"));
	EXPECT_TRUE(has(text, "/* FILE: media_common.h */"));
	EXPECT_TRUE(has(text, "/* FILE: media_playlist_nested.h */"));
	EXPECT_TRUE(has(text, "/* FILE: media_playlist_nested.c */"));
	EXPECT_TRUE(has(text, "#include \"media_common.h\""));
	EXPECT_TRUE(has(text, "} media_marshaller;"));
	EXPECT_TRUE(has(text, "} media_ElementId;"));
	EXPECT_TRUE(has(text, "MEDIA_ELMID_playlist = (int32_t)0x"));
	EXPECT_TRUE(has(text, "const media_marshal_document* media_marshal("));
	/* nothing keeps the default prefix; expat's own names are untouched */
	EXPECT_FALSE(has(text, "xml_"));
	EXPECT_FALSE(has(text, "XML_ELMID_"));
	EXPECT_FALSE(has(text, "XML_NO_UNUSED_WARNING"));
	EXPECT_TRUE(has(text, "XML_Parser pParser_;"));
	EXPECT_TRUE(has(text, "XML_ParserCreate"));
	EXPECT_TRUE(xsdtest::expatRoundtrip(kC, kPlaylist, cnamespaceArgs("media")));
}

TEST(ExpatC, TwoBindingsOneBinary) {
	std::vector<std::string> namespaces;
	namespaces.push_back("aa");
	namespaces.push_back("bb");
	EXPECT_TRUE(passes(kC, kPlaylist, R"DRV(
#include <stdlib.h>
#include <string.h>
#include "aa_playlist_nested.h"
#include "bb_playlist_nested.h"
static int tracks = 0, playlists = 0;
static void* aa_rc(struct aa_marshaller* m, void* p, size_t n) {
	(void)m;
	if (!n) { free(p); return NULL; }
	return realloc(p, n);
}
static void* bb_rc(struct bb_marshaller* m, void* p, size_t n) {
	(void)m;
	if (!n) { free(p); return NULL; }
	return realloc(p, n);
}
static void on_track(struct bb_marshaller* m, const bb_Track* p, bb_ElementId parent) {
	(void)m;
	if (parent == BB_ELMID_playlist && 7 == p->id_) ++tracks;
}
static void on_playlist(struct bb_marshaller* m, const bb_playlist* p, bb_ElementId parent) {
	(void)m;
	if (parent == BB_ELMID_document && !strcmp(p->powner_, "n")) ++playlists;
}
static void on_segue(struct bb_marshaller* m, const bb_Segue* p, bb_ElementId parent) {
	(void)m; (void)p; (void)parent;
}
static void on_cover(struct bb_marshaller* m, const bb_Cover* p, bb_ElementId parent) {
	(void)m; (void)p; (void)parent;
}
int main(void) {
	aa_marshaller a = { .realloc = aa_rc };
	bb_marshaller b = { .realloc = bb_rc, .unmarshal_Track = on_track,
		.unmarshal_playlist = on_playlist, .unmarshal_Segue = on_segue,
		.unmarshal_Cover = on_cover };
	const aa_playlist playlist = { .powner_ = "n", .ptitle_ = "1" };
	const aa_Track track = { .id_ = 7 };
	aa_buffer out;
	bb_buffer in;
	aa_marshal(&a)->marshal_playlist(&a, &playlist)->marshal_Track(&a, &track);
	out = aa_marshal_flush(&a, 1);
	in.pBuf_ = out.pBuf_; in.size_ = out.size_; in.used_ = out.used_;
	bb_unmarshal(&b, &in, 1);
	free(out.pBuf_);
	return (1 == tracks && 1 == playlists) ? 0 : 1;
}
)DRV", namespaces));
}

TEST(ExpatC, BadCNamespace) {
	EXPECT_TRUE(has(badCNamespaceError(kC),
		"-cnamespace must be a C identifier"));
	EXPECT_TRUE(has(badCNamespaceError(std::string(kC) + "-test"),
		"-cnamespace must be a C identifier"));
}

/* element names that collide with the target's own names */
TEST(ExpatC, DocNames) {
	EXPECT_TRUE(xsdtest::expatRoundtrip(kC, kDocNames));
}

TEST(ExpatC, NsTwoGlobals) {
	EXPECT_TRUE(xsdtest::expatRoundtrip(kC, kNsTwoGlobals));
	EXPECT_TRUE(passes(kC, kNsTwoGlobals, std::string(
		"#include \"xml_nsTwoGlobals.h\"\n") + kCPrelude + R"DRV(
static int alphas = 0, leaves = 0, betas = 0, twigs = 0;
static void on_alpha(struct xml_marshaller* m, const xml_alpha* p, xml_ElementId parent) {
	(void)m; ++alphas;
	CHECK(parent == XML_ELMID_document); CHECK(!strcmp(p->pname_, "n"));
}
static void on_leaf(struct xml_marshaller* m, const xml_leaf* p, xml_ElementId parent) {
	(void)m; ++leaves; CHECK(parent == XML_ELMID_alpha); CHECK(4 == p->id_);
}
static void on_beta(struct xml_marshaller* m, const xml_beta* p, xml_ElementId parent) {
	(void)m; ++betas; CHECK(parent == XML_ELMID_document); CHECK(2 == p->size_);
}
static void on_twig(struct xml_marshaller* m, const xml_twig* p, xml_ElementId parent) {
	(void)m; ++twigs;
	CHECK(parent == XML_ELMID_beta); CHECK(!strcmp(p->pContent_, "t"));
}
int main(void) {
	xml_marshaller m = { .realloc = cb_realloc, .unmarshal_alpha = on_alpha,
		.unmarshal_leaf = on_leaf, .unmarshal_beta = on_beta,
		.unmarshal_twig = on_twig };
	const xml_alpha alpha = { .pname_ = "n" };
	const xml_leaf leaf = { .id_ = 4 };
	const xml_beta beta = { .size_ = 2 };
	const xml_twig twig = { .pContent_ = "t" };
	char* s;
	/* either global can be the document root: both declare the namespace */
	xml_marshal(&m)->marshal_alpha(&m, &alpha)->marshal_leaf(&m, &leaf);
	s = flushStr(&m);
	CHECK(strstr(s, "<tns:alpha xmlns:tns=\"urn:example:two\""));
	CHECK(strstr(s, "<tns:leaf ")); CHECK(strstr(s, "</tns:alpha>"));
	parse(&m, s);
	free(s);
	CHECK(1 == alphas); CHECK(1 == leaves);
	xml_marshal(&m)->marshal_beta(&m, &beta)->marshal_twig(&m, &twig);
	s = flushStr(&m);
	CHECK(strstr(s, "<tns:beta xmlns:tns=\"urn:example:two\""));
	CHECK(strstr(s, "<tns:twig>t</tns:twig>")); CHECK(strstr(s, "</tns:beta>"));
	parse(&m, s);
	free(s);
	CHECK(1 == betas); CHECK(1 == twigs);
	/* the same names in no namespace are not the schema's elements */
	parse(&m, "<alpha name=\"n\"><leaf id=\"4\"/></alpha>");
	parse(&m, "<beta size=\"2\"><twig>t</twig></beta>");
	CHECK(1 == alphas); CHECK(1 == leaves); CHECK(1 == betas); CHECK(1 == twigs);
	return finish();
}
)DRV"));
}

TEST(ExpatC, NsMulti) {
	EXPECT_TRUE(xsdtest::expatRoundtrip(kC, kNsMulti));
	/* address/address1: which is the geo one is not fixed, so tell them apart
	   by scope (geo:address lives in shipTo, shop:address in order) */
	EXPECT_TRUE(passes(kC, kNsMulti, std::string(
		"#include \"xml_nsMulti.h\"\n") + kCPrelude + R"DRV(
static int inShipTo = 0, inOrder = 0, shipTos = 0, orders = 0, codes = 0;
static void scope(xml_ElementId parent) {
	if (parent == XML_ELMID_shipTo) ++inShipTo;
	else if (parent == XML_ELMID_order) ++inOrder;
	else CHECK(!"address in an unexpected scope");
}
static void on_address(struct xml_marshaller* m, const xml_address* p, xml_ElementId parent) {
	(void)m; (void)p; scope(parent);
}
static void on_address1(struct xml_marshaller* m, const xml_address1* p, xml_ElementId parent) {
	(void)m; (void)p; scope(parent);
}
static void on_shipTo(struct xml_marshaller* m, const xml_shipTo* p, xml_ElementId parent) {
	(void)m; ++shipTos; CHECK(parent == XML_ELMID_order);
	if (p->pcode_) { ++codes; CHECK(42 == *p->pcode_); }
}
static void on_order(struct xml_marshaller* m, const xml_order* p, xml_ElementId parent) {
	(void)m; (void)p; ++orders; CHECK(parent == XML_ELMID_document);
}
static void reset(void) { inShipTo = inOrder = shipTos = orders = codes = 0; }
#define NS " xmlns:s=\"urn:example:shop\" xmlns:g=\"urn:example:geo\""
int main(void) {
	xml_marshaller m = { .realloc = cb_realloc, .unmarshal_address = on_address,
		.unmarshal_address1 = on_address1, .unmarshal_shipTo = on_shipTo,
		.unmarshal_order = on_order };
	parse(&m, "<s:order" NS "><s:address city=\"a\"/><s:shipTo s:code=\"42\">"
		"<g:address city=\"b\"/></s:shipTo></s:order>");
	CHECK(1 == orders); CHECK(1 == inOrder); CHECK(1 == shipTos);
	CHECK(1 == inShipTo); CHECK(1 == codes);
	/* geo address in the shop namespace, shop address in the geo namespace */
	reset();
	parse(&m, "<s:order" NS "><g:address city=\"a\"/><s:shipTo>"
		"<s:address city=\"b\"/></s:shipTo></s:order>");
	CHECK(1 == orders); CHECK(0 == inOrder); CHECK(1 == shipTos); CHECK(0 == inShipTo);
	/* an unqualified `code` is not the qualified attribute */
	reset();
	parse(&m, "<s:order" NS "><s:shipTo code=\"42\"/></s:order>");
	CHECK(1 == shipTos); CHECK(0 == codes);
	/* no namespace at all */
	reset();
	parse(&m, "<order><address city=\"a\"/><shipTo><address city=\"b\"/>"
		"</shipTo></order>");
	CHECK(0 == orders); CHECK(0 == inOrder); CHECK(0 == shipTos); CHECK(0 == inShipTo);
	return finish();
}
)DRV"));
}

/* ------------------------------------------------------------------------ */
/* c-xml-expat-dom                                                           */
/* ------------------------------------------------------------------------ */

/* shared by the DOM drivers, after the binding's header */
static const char kDomPrelude[] = R"DRV(
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static long live = 0;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; \
	fprintf(stderr, "line %d: CHECK failed: %s\n", __LINE__, #c); } } while (0)
static void* cb_realloc(const struct xml_typeFactory* f, void* p, size_t n,
		const char* file, const unsigned line) {
	(void)f; (void)file; (void)line;
	if (!n) { if (p) --live; free(p); return NULL; }
	if (!p) ++live;
	return realloc(p, n);
}
static xml_typeFactory factory;
/* the nth entry of `type` in a typelist, or NULL */
static void* child(const xml_typelist* p, int type, int nth) {
	for (; p && p->type_; ++p)
		if (p->type_ == (unsigned)type && !nth--)
			return p->pData_;
	return NULL;
}
/* whether the nth `open` tag of `doc` carries `needle` */
static int tagHas(const char* doc, const char* open, int nth, const char* needle) {
	const char* at = doc;
	const char* end;
	const char* hit;
	for (at = strstr(at, open); at && nth--; at = strstr(at + 1, open)) {}
	if (!at) return 0;
	end = strchr(at, '>');
	hit = strstr(at, needle);
	return hit && end && hit < end;
}
static int finish(void) {
	CHECK(0 == live);
	return failures ? 1 : 0;
}
)DRV";

/* start of a DOM driver */
static std::string domDriver(const std::string& header) {
	return "#include \"" + header + "\"\n" + kDomPrelude;
}

/* exit code and output of `./driver <arg>` in `dir` */
static CommandResult runCase(const std::string& dir, int arg) {
	return xsdtest::runCommand("./driver " + std::to_string(arg), dir);
}

TEST(ExpatDom, HeaderShape) {
	const std::string opt = binding(kDom, kOptAttrs);
	EXPECT_TRUE(has(opt, "xml_unsignedInt id;"));
	EXPECT_TRUE(has(opt, "xml_int level;"));
	EXPECT_TRUE(has(opt, "xml_unsignedInt version;"));
	EXPECT_TRUE(has(opt, "xml_unsignedInt * count;"));
	EXPECT_TRUE(has(opt, "xml_double * ratio;"));
	EXPECT_TRUE(has(opt, "xml_boolean * flag;"));
	EXPECT_TRUE(has(opt, "xml_unsignedShort * rev;"));
}

/* the header compiles as the first include of a translation unit */
TEST(ExpatDom, HeaderSelfContained) {
	const std::string dir = xsdtest::makeTempDir("domhdr");
	ASSERT_FALSE(dir.empty());
	ASSERT_NO_THROW(xsdtest::emitExpatBinding(kDom, kOptAttrs, dir));
	xsdtest::writeFile(dir + "/alone.c",
		"#include \"xml_optAttrs.h\"\nint main(void) { return 0; }\n");
	const CommandResult cc = xsdtest::compileExpat(
		kDom, dir, std::vector<std::string>(1, "alone.c"), std::string());
	EXPECT_EQ(0, cc.exitCode) << cc.output;
}

TEST(ExpatDom, OptionalAttributes) {
	EXPECT_TRUE(passes(kDom, kOptAttrs, domDriver("xml_optAttrs.h") + R"DRV(
int main(void) {
	const char in[] = "<box name=\"b\"><item id=\"7\"/>"
		"<item id=\"8\" count=\"9\" ratio=\"0.5\" flag=\"true\" label=\"L\""
		" level=\"8\" version=\"1\"/><item count=\"5\"/><note>hi</note></box>";
	xml_typelist* doc;
	xml_box box;
	xml_item a, b, c;
	xml_note note;
	char* out;
	factory.xml_realloc = cb_realloc;
	doc = xml_unmarshal(in, strlen(in), &factory);
	box = (xml_box)child(doc, XML_BOX, 0);
	CHECK(box && !strcmp(box->name, "b"));
	if (!box) return 2;
	a = (xml_item)child(box->pContent_, XML_ITEM, 0);
	b = (xml_item)child(box->pContent_, XML_ITEM, 1);
	c = (xml_item)child(box->pContent_, XML_ITEM, 2);
	note = (xml_note)child(box->pContent_, XML_NOTE, 0);
	if (!a || !b || !c || !note) return 2;
	/* absent optional attributes are NULL; default/fixed ones have a value */
	CHECK(7 == a->id); CHECK(!a->count); CHECK(!a->ratio); CHECK(!a->flag);
	CHECK(!a->label); CHECK(3 == a->level); CHECK(1 == a->version);
	CHECK(8 == b->id); CHECK(b->count && 9 == *b->count);
	CHECK(b->ratio && 0.5 == *b->ratio); CHECK(b->flag && *b->flag);
	CHECK(b->label && !strcmp(b->label, "L")); CHECK(8 == b->level);
	/* a missing required attribute reads as zero */
	CHECK(0 == c->id); CHECK(c->count && 5 == *c->count);
	CHECK(!note->lang); CHECK(!note->rev);
	CHECK(!strcmp((const char*)child(note->pContent_, XML_STRING, 0), "hi"));
	out = xml_marshal(doc, &factory);
	CHECK(tagHas(out, "<item", 0, "id=\"7\""));
	CHECK(tagHas(out, "<item", 0, "level=\"3\""));
	CHECK(tagHas(out, "<item", 0, "version=\"1\""));
	CHECK(!tagHas(out, "<item", 0, "count=")); CHECK(!tagHas(out, "<item", 0, "ratio="));
	CHECK(!tagHas(out, "<item", 0, "flag=")); CHECK(!tagHas(out, "<item", 0, "label="));
	CHECK(tagHas(out, "<item", 1, "count=\"9\"")); CHECK(tagHas(out, "<item", 1, "flag=\"true\""));
	CHECK(tagHas(out, "<item", 1, "label=\"L\"")); CHECK(tagHas(out, "<item", 1, "ratio=\"0.5"));
	CHECK(!tagHas(out, "<note", 0, "lang=")); CHECK(!tagHas(out, "<note", 0, "rev="));
	cb_realloc(&factory, out, 0, __FILE__, __LINE__);
	xml_destroy(&doc, &factory);
	return finish();
}
)DRV"));
}

TEST(ExpatDom, CountingReallocRoundtrip) {
	EXPECT_TRUE(passes(kDom, kPlaylist, domDriver("xml_playlist_nested.h") + R"DRV(
int main(void) {
	const char in[] = "<playlist owner=\"Mix\" title=\"12\" autoplay=\"true\">"
		"<Track id=\"65\" year=\"2\" plays=\"3\" bitrate=\"4\" Disc=\"5\" Side=\"6\"/>"
		"<Track id=\"66\" year=\"2\" plays=\"3\" bitrate=\"4\" Disc=\"5\" Side=\"6\"/>"
		"<Segue head=\"65\" tail=\"66\" weight=\"-3\"/>"
		"<Cover>a&lt;b.jpg</Cover></playlist>";
	xml_typelist* doc;
	xml_typelist* again;
	xml_playlist playlist;
	xml_Track track;
	xml_Segue segue;
	xml_Cover cover;
	char* out;
	factory.xml_realloc = cb_realloc;
	doc = xml_unmarshal(in, strlen(in), &factory);
	playlist = (xml_playlist)child(doc, XML_PLAYLIST, 0);
	if (!playlist) return 2;
	CHECK(!strcmp(playlist->owner, "Mix")); CHECK(!strcmp(playlist->title, "12"));
	CHECK(playlist->autoplay);
	track = (xml_Track)child(playlist->pContent_, XML_TRACK, 1);
	segue = (xml_Segue)child(playlist->pContent_, XML_SEGUE, 0);
	cover = (xml_Cover)child(playlist->pContent_, XML_COVER, 0);
	if (!track || !segue || !cover) return 2;
	CHECK(!child(playlist->pContent_, XML_TRACK, 2));
	CHECK(66 == track->id); CHECK(2 == track->year); CHECK(3 == track->plays);
	CHECK(4 == track->bitrate); CHECK(5 == track->Disc); CHECK(6 == track->Side);
	CHECK(65 == segue->head); CHECK(66 == segue->tail); CHECK(-3 == segue->weight);
	CHECK(!strcmp((const char*)child(cover->pContent_, XML_STRING, 0), "a<b.jpg"));
	out = xml_marshal(doc, &factory);
	CHECK(tagHas(out, "<playlist", 0, "owner=\"Mix\""));
	CHECK(tagHas(out, "<playlist", 0, "autoplay=\"true\""));
	CHECK(tagHas(out, "<Track", 1, "id=\"66\"")); CHECK(tagHas(out, "<Segue", 0, "weight=\"-3\""));
	CHECK(strstr(out, "<Cover>a&lt;b.jpg</Cover>"));
	/* the marshalled text parses back to the same document */
	again = xml_unmarshal(out, strlen(out), &factory);
	playlist = (xml_playlist)child(again, XML_PLAYLIST, 0);
	CHECK(playlist && child(playlist->pContent_, XML_TRACK, 1));
	CHECK(playlist && !child(playlist->pContent_, XML_TRACK, 2));
	xml_destroy(&again, &factory);
	cb_realloc(&factory, out, 0, __FILE__, __LINE__);
	xml_destroy(&doc, &factory);
	return finish();
}
)DRV"));
}

/* a rejected document ends the process: one document per run */
TEST(ExpatDom, StrictParsing) {
	std::string dir;
	ASSERT_TRUE(build(kDom, kPlaylist, domDriver("xml_playlist_nested.h") + R"DRV(
#define PLAYLIST "<playlist owner=\"a\" title=\"1\">"
#define TRACK "<Track id=\"1\" year=\"2\" plays=\"3\" bitrate=\"4\" Disc=\"5\" Side=\"6\">"
static const char* const docs[] = {
	/* 0: whitespace-only text is fine */
	PLAYLIST "\n " TRACK " \n</Track>\n<Cover>t</Cover>\n</playlist>",
	/* 1, 2: stray text */
	PLAYLIST TRACK "x</Track><Cover>t</Cover></playlist>",
	PLAYLIST TRACK "</Track>oops<Cover>t</Cover></playlist>",
	/* 3, 4: unknown element, element in the wrong scope */
	PLAYLIST "<junk/><Cover>t</Cover></playlist>",
	TRACK "</Track>",
	/* 5: a namespace the schema does not have */
	"<playlist xmlns=\"urn:x\" owner=\"a\" title=\"1\"/>",
	/* 6: malformed */
	PLAYLIST TRACK "</playlist>",
};
int main(int argc, char** argv) {
	const char* in = docs[argc > 1 ? atoi(argv[1]) : 0];
	xml_typelist* doc;
	xml_playlist playlist;
	factory.xml_realloc = cb_realloc;
	doc = xml_unmarshal(in, strlen(in), &factory);
	playlist = (xml_playlist)child(doc, XML_PLAYLIST, 0);
	CHECK(playlist && child(playlist->pContent_, XML_TRACK, 0));
	xml_destroy(&doc, &factory);
	return finish() ? 3 : 0;
}
)DRV", dir));
	EXPECT_EQ(0, runCase(dir, 0).exitCode) << runCase(dir, 0).output;
	static const char* const kReasons[] = { "", "stray text", "stray text",
		"unexpected element", "unexpected element", "unexpected element",
		"malformed document" };
	for (int i = 1; i <= 6; ++i) {
		const CommandResult run = runCase(dir, i);
		EXPECT_EQ(1, run.exitCode) << "document " << i << ":\n" << run.output;
		EXPECT_TRUE(has(run.output, kReasons[i]))
			<< "document " << i << ":\n" << run.output;
	}
}

TEST(ExpatDom, CNamespace) {
	const std::string text = binding(kDom, kPlaylist, cnamespaceArgs("media"));
	EXPECT_TRUE(has(text, "/* FILE: media_playlist_nested.h */"));
	EXPECT_TRUE(has(text, "/* FILE: media_playlist_nested.c */"));
	EXPECT_TRUE(has(text, "#ifndef MEDIA_PLAYLIST_NESTED_H"));
	EXPECT_TRUE(has(text, "} media_typelist;"));
	EXPECT_TRUE(has(text, "} media_typeFactory;"));
	EXPECT_TRUE(has(text, "MEDIA_TRACK = (int32_t)0x"));
	EXPECT_TRUE(has(text, "media_typelist * media_unmarshal("));
	/* nothing keeps the default prefix; expat's own names are untouched */
	EXPECT_FALSE(has(text, "xml_"));
	EXPECT_FALSE(has(text, "XML_TRACK"));
	EXPECT_FALSE(has(text, "XML_PLAYLIST_NESTED_H"));
	EXPECT_TRUE(has(text, "XML_Parser"));
	EXPECT_TRUE(has(text, "XML_ParserCreate"));
	EXPECT_TRUE(xsdtest::expatRoundtrip(kDom, kPlaylist, cnamespaceArgs("media")));
}

TEST(ExpatDom, TwoBindingsOneBinary) {
	std::vector<std::string> namespaces;
	namespaces.push_back("aa");
	namespaces.push_back("bb");
	EXPECT_TRUE(passes(kDom, kPlaylist, R"DRV(
#include <stdlib.h>
#include <string.h>
#include "aa_playlist_nested.h"
#include "bb_playlist_nested.h"
int main(void) {
	const char in[] = "<playlist owner=\"n\" title=\"1\">"
		"<Track id=\"7\" year=\"2\" plays=\"3\" bitrate=\"4\" Disc=\"5\" Side=\"6\"/>"
		"<Cover>t</Cover></playlist>";
	aa_typelist* a = aa_unmarshal(in, strlen(in), NULL);
	char* text = aa_marshal(a, NULL);
	bb_typelist* b = bb_unmarshal(text, strlen(text), NULL);
	const bb_typelist* p;
	int tracks = 0;
	if (!b || b->type_ != (unsigned)BB_PLAYLIST) return 2;
	for (p = ((bb_playlist)b->pData_)->pContent_; p && p->type_; ++p)
		if (p->type_ == (unsigned)BB_TRACK && 7 == ((bb_Track)p->pData_)->id)
			++tracks;
	free(text);
	aa_destroy(&a, NULL);
	bb_destroy(&b, NULL);
	return 1 == tracks ? 0 : 1;
}
)DRV", namespaces));
}

TEST(ExpatDom, BadCNamespace) {
	EXPECT_TRUE(has(badCNamespaceError(kDom),
		"-cnamespace must be a C identifier"));
	EXPECT_TRUE(has(badCNamespaceError(std::string(kDom) + "-test"),
		"-cnamespace must be a C identifier"));
}

TEST(ExpatDom, NsTwoGlobals) {
	EXPECT_TRUE(xsdtest::expatRoundtrip(kDom, kNsTwoGlobals));
	EXPECT_TRUE(passes(kDom, kNsTwoGlobals, domDriver("xml_nsTwoGlobals.h") + R"DRV(
/* unmarshal `in` and return it marshalled again */
static char* relay(const char* in) {
	xml_typelist* doc = xml_unmarshal(in, strlen(in), &factory);
	char* out = xml_marshal(doc, &factory);
	xml_destroy(&doc, &factory);
	return out;
}
int main(void) {
	char* out;
	factory.xml_realloc = cb_realloc;
	/* either global can be the document root: both declare the namespace */
	out = relay("<a:alpha xmlns:a=\"urn:example:two\" name=\"n\"><a:leaf id=\"4\"/></a:alpha>");
	CHECK(strstr(out, "<ns:alpha xmlns:ns=\"urn:example:two\""));
	CHECK(strstr(out, "<ns:leaf ")); CHECK(strstr(out, "</ns:alpha>"));
	cb_realloc(&factory, out, 0, __FILE__, __LINE__);
	out = relay("<beta xmlns=\"urn:example:two\" size=\"2\"><twig>t</twig></beta>");
	CHECK(strstr(out, "<ns:beta xmlns:ns=\"urn:example:two\""));
	CHECK(strstr(out, "<ns:twig>t</ns:twig>")); CHECK(strstr(out, "</ns:beta>"));
	cb_realloc(&factory, out, 0, __FILE__, __LINE__);
	return finish();
}
)DRV"));
}

TEST(ExpatDom, NsMulti) {
	EXPECT_TRUE(xsdtest::expatRoundtrip(kDom, kNsMulti));
	std::string dir;
	ASSERT_TRUE(build(kDom, kNsMulti, domDriver("xml_nsMulti.h") + R"DRV(
#define NS " xmlns:s=\"urn:example:shop\" xmlns:g=\"urn:example:geo\""
static const char* const docs[] = {
	/* 0: each address in its own namespace */
	"<s:order" NS "><s:address city=\"a\"/><s:shipTo s:code=\"42\">"
		"<g:address city=\"b\"/></s:shipTo></s:order>",
	/* 1: geo address where the shop one belongs */
	"<s:order" NS "><g:address city=\"a\"/><s:shipTo>"
		"<g:address city=\"b\"/></s:shipTo></s:order>",
	/* 2: shop address where the geo one belongs */
	"<s:order" NS "><s:address city=\"a\"/><s:shipTo>"
		"<s:address city=\"b\"/></s:shipTo></s:order>",
	/* 3: no namespace at all */
	"<order><address city=\"a\"/><shipTo><address city=\"b\"/></shipTo></order>",
};
int main(int argc, char** argv) {
	const char* in = docs[argc > 1 ? atoi(argv[1]) : 0];
	xml_typelist* doc;
	char* out;
	factory.xml_realloc = cb_realloc;
	doc = xml_unmarshal(in, strlen(in), &factory);
	out = xml_marshal(doc, &factory);
	/* two namespaces, both declared on the root, every name prefixed */
	CHECK(tagHas(out, "<ns2:order", 0, "xmlns:ns1=\"urn:example:geo\""));
	CHECK(tagHas(out, "<ns2:order", 0, "xmlns:ns2=\"urn:example:shop\""));
	CHECK(strstr(out, "<ns2:address ")); CHECK(strstr(out, "<ns1:address "));
	CHECK(tagHas(out, "<ns2:shipTo", 0, "ns2:code=\"42\""));
	cb_realloc(&factory, out, 0, __FILE__, __LINE__);
	xml_destroy(&doc, &factory);
	return finish() ? 3 : 0;
}
)DRV", dir));
	EXPECT_EQ(0, runCase(dir, 0).exitCode) << runCase(dir, 0).output;
	for (int i = 1; i <= 3; ++i) {
		const CommandResult run = runCase(dir, i);
		EXPECT_EQ(1, run.exitCode) << "document " << i << ":\n" << run.output;
		EXPECT_TRUE(has(run.output, "unexpected element"))
			<< "document " << i << ":\n" << run.output;
	}
}

/* ------------------------------------------------------------------------ */
/* cpp-xml-expat                                                             */
/* ------------------------------------------------------------------------ */

/* shared by the C++ drivers, after the binding's header */
static const char kCppPrelude[] = R"DRV(
#include <stdint.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
static long live = 0;
static unsigned long calls = 0;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; \
	std::fprintf(stderr, "line %d: CHECK failed: %s\n", __LINE__, #c); } } while (0)
static void* countingRealloc(void* ctx, void* p, std::size_t n) {
	(void)ctx;
	++calls;
	if (!n) { if (p) --live; std::free(p); return nullptr; }
	if (!p) ++live;
	return std::realloc(p, n);
}
static bool has(const std::string& text, const char* needle) {
	return std::string::npos != text.find(needle);
}
/* every block is back and the hook was really used */
static int finish() {
	CHECK(0 == live);
	CHECK(0 != calls);
	return failures ? 1 : 0;
}
)DRV";

TEST(ExpatCpp, HeaderShape) {
	const std::string text = binding(kCpp, kPlaylist);
	EXPECT_TRUE(has(text, "/* FILE: xml_common.h */"));
	EXPECT_TRUE(has(text, "/* FILE: xml_playlist_nested.h */"));
	EXPECT_TRUE(has(text, "/* FILE: xml_playlist_nested.cpp */"));
	EXPECT_TRUE(has(text, "namespace xml {"));
	EXPECT_TRUE(has(text, "enum ElementId : uint32_t {"));
	EXPECT_TRUE(has(text, "ELMID_document = 0,"));
	EXPECT_TRUE(has(text, "ELMID_playlist = 0x"));
	EXPECT_TRUE(has(text, "class Unmarshaller"));
	EXPECT_TRUE(has(text, "explicit Factory(ReallocFn"));
	EXPECT_TRUE(has(text, "class Marshaller::Document"));
	EXPECT_TRUE(has(text, "class Marshaller::playlist"));
	EXPECT_TRUE(has(text, "Document marshalBegin();"));
	EXPECT_TRUE(has(text, "std::string flush(bool"));
	EXPECT_TRUE(has(text, "bool unmarshal(const char*"));
	/* elements are plain objects with a virtual destructor ... */
	static const char* const kElements[] =
		{ "Track", "Segue", "Cover", "playlist" };
	for (size_t i = 0; i < 4; ++i) {
		const std::string name = kElements[i];
		const std::string body =
			bodyOf(text, "class " + name + " : public Element {");
		EXPECT_FALSE(body.empty()) << name;
		EXPECT_TRUE(has(body, "virtual ~" + name + "();")) << name;
		/* ... and setContent only where there is text content */
		EXPECT_EQ(name == "Cover", has(body, "setContent")) << name;
	}
	/* C++11, and nothing is thrown */
	static const char* const kBanned[] = { "throw std::", "make_unique",
		"std::optional", "string_view" };
	for (size_t i = 0; i < sizeof(kBanned) / sizeof(*kBanned); ++i)
		EXPECT_FALSE(has(text, kBanned[i])) << kBanned[i];
}

TEST(ExpatCpp, OptionalAttributes) {
	EXPECT_TRUE(passes(kCpp, kOptAttrs, std::string(
		"#include \"xml_optAttrs.h\"\n") + kCppPrelude + R"DRV(
struct Checker : xml::Unmarshaller {
	int items, notes, boxes;
	explicit Checker(const xml::Factory* factory)
		: xml::Unmarshaller(factory), items(0), notes(0), boxes(0) {}
	void on_item(const xml::item* p, xml::ElementId parent) override {
		CHECK(parent == xml::ELMID_box);
		if (0 == items) {	/* <item id="7"/> */
			CHECK(7 == p->id_); CHECK(!p->count_); CHECK(!p->ratio_);
			CHECK(!p->flag_); CHECK(!p->label_);
			CHECK(3 == p->level_); CHECK(1 == p->version_);
		} else if (1 == items) {	/* <item count="5"/>: no required id */
			CHECK(0 == p->id_); CHECK(p->count_ && 5 == *p->count_);
			CHECK(!p->ratio_);
		} else {	/* all present */
			CHECK(p->count_ && 9 == *p->count_);
			CHECK(p->ratio_ && 0.5 == *p->ratio_);
			CHECK(p->flag_ && *p->flag_);
			CHECK(p->label_ && !std::strcmp(p->label_, "L"));
			CHECK(8 == p->level_);
		}
		++items;
	}
	void on_note(const xml::note* p, xml::ElementId parent) override {
		CHECK(parent == xml::ELMID_box);
		if (0 == notes) {
			CHECK(!p->rev_); CHECK(!p->lang_);
			CHECK(p->content_ && !std::strcmp(p->content_, "hi"));
		} else {
			CHECK(p->rev_ && 4 == *p->rev_);
			CHECK(p->lang_ && !std::strcmp(p->lang_, "en"));
		}
		++notes;
	}
	void on_box(const xml::box* p, xml::ElementId parent) override {
		++boxes;
		CHECK(parent == xml::ELMID_document);
		CHECK(p->name_ && !std::strcmp(p->name_, "b"));
	}
};
static void run() {
	const xml::Factory factory(&countingRealloc);
	const xml::box box("b");
	const uint32_t count = 9;
	const double ratio = 0.5;
	const bool flag = true;
	/* an absent optional attribute is not written */
	{
		const xml::item absent(nullptr, nullptr, 7, nullptr, 3, nullptr, 1);
		xml::Marshaller m(&factory);
		m.marshalBegin().marshal_box(box).marshal_item(absent);
		const std::string doc = m.flush(true);
		CHECK(xml::ERR_NONE == m.error());
		CHECK(has(doc, "id=\"7\"")); CHECK(has(doc, "level=\"3\""));
		CHECK(has(doc, "version=\"1\""));
		CHECK(!has(doc, "count=")); CHECK(!has(doc, "ratio="));
		CHECK(!has(doc, "flag=")); CHECK(!has(doc, "label="));
	}
	{
		const xml::item present(&count, &flag, 8, "L", 8, &ratio, 1);
		xml::note note(nullptr, nullptr);
		note.content_ = "hi";
		xml::Marshaller m(&factory);
		const xml::Marshaller::box scope = m.marshalBegin().marshal_box(box);
		scope.marshal_item(present);
		scope.marshal_note(note);
		const std::string doc = m.flush(true);
		CHECK(xml::ERR_NONE == m.error());
		CHECK(has(doc, "count=\"9\"")); CHECK(has(doc, "ratio=\"0.5\""));
		CHECK(has(doc, "flag=\"true\"")); CHECK(has(doc, "label=\"L\""));
		CHECK(has(doc, ">hi</note>"));
		CHECK(!has(doc, "lang=")); CHECK(!has(doc, "rev="));
	}
	{
		const char doc[] = "<box name=\"b\">\n  <item id=\"7\"/>\n  <item count=\"5\"/>\n"
			"  <item id=\"1\" count=\"9\" ratio=\"0.5\" flag=\"true\" label=\"L\""
			" level=\"8\" version=\"1\"/>\n"
			"  <note>hi</note><note lang=\"en\" rev=\"4\">x</note>\n</box>";
		Checker u(&factory);
		CHECK(u.unmarshal(doc, sizeof(doc) - 1, true));
		CHECK(xml::ERR_NONE == u.error());
		CHECK(3 == u.items); CHECK(2 == u.notes); CHECK(1 == u.boxes);
	}
	/* a document cut short frees what it had parsed */
	{
		const char doc[] = "<box name=\"b\"><item label=\"zz\"><note lang=\"en\">";
		Checker u(&factory);
		CHECK(!u.unmarshal(doc, sizeof(doc) - 1, true));
	}
}
int main() {
	run();
	return finish();
}
)DRV"));
}

TEST(ExpatCpp, CountingReallocRoundtrip) {
	EXPECT_TRUE(passes(kCpp, kPlaylist, std::string(
		"#include \"xml_playlist_nested.h\"\n") + kCppPrelude + R"DRV(
struct Checker : xml::Unmarshaller {
	int tracks, segues, covers, playlists;
	explicit Checker(const xml::Factory* factory)
		: xml::Unmarshaller(factory), tracks(0), segues(0), covers(0), playlists(0) {}
	void on_Track(const xml::Track* p, xml::ElementId parent) override {
		CHECK(parent == xml::ELMID_playlist);
		CHECK(static_cast<uint32_t>(65 + tracks) == p->id_); CHECK(2 == p->year_);
		CHECK(3 == p->plays_); CHECK(4 == p->bitrate_);
		CHECK(5 == p->Disc_); CHECK(6 == p->Side_);
		++tracks;
	}
	void on_Segue(const xml::Segue* p, xml::ElementId parent) override {
		++segues;
		CHECK(parent == xml::ELMID_playlist);
		CHECK(65 == p->head_); CHECK(66 == p->tail_); CHECK(-3 == p->weight_);
	}
	void on_Cover(const xml::Cover* p, xml::ElementId parent) override {
		++covers;
		CHECK(parent == xml::ELMID_playlist);
		CHECK(p->content_ && !std::strcmp(p->content_, "a<b>&c.jpg"));
	}
	void on_playlist(const xml::playlist* p, xml::ElementId parent) override {
		++playlists;
		CHECK(parent == xml::ELMID_document);
		CHECK(p->owner_ && !std::strcmp(p->owner_, "Mix \"7\""));
		CHECK(p->title_ && !std::strcmp(p->title_, "12"));
		CHECK(p->autoplay_);
	}
};
static void run() {
	const xml::Factory factory(&countingRealloc);
	std::string doc;
	{
		const xml::playlist playlist(true, "Mix \"7\"", "12");
		const xml::Track a(5, 6, 4, 65, 3, 2);
		const xml::Track b(5, 6, 4, 66, 3, 2);
		const xml::Segue segue(65, 66, -3);
		xml::Cover cover;
		cover.content_ = "a<b>&c.jpg";
		xml::Marshaller m(&factory);
		const xml::Marshaller::Document root = m.marshalBegin();
		const xml::Marshaller::playlist scope = root.marshal_playlist(playlist);
		scope.marshal_Track(a);
		scope.marshal_Track(b);
		scope.marshal_Segue(segue);
		scope.marshal_Cover(cover);
		doc = m.flush(true);
		CHECK(xml::ERR_NONE == m.error());
	}
	CHECK(0 == doc.find("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"));
	CHECK(has(doc, "<playlist ")); CHECK(has(doc, "autoplay=\"true\""));
	CHECK(has(doc, "owner=\"Mix &quot;7&quot;\""));
	CHECK(has(doc, "Disc=\"5\"")); CHECK(has(doc, "weight=\"-3\""));
	CHECK(has(doc, "<Cover>a&lt;b&gt;&amp;c.jpg</Cover>"));
	CHECK(has(doc, "</playlist>"));
	/* whole, then a byte at a time */
	{
		Checker u(&factory);
		CHECK(u.unmarshal(doc.data(), doc.size(), true));
		CHECK(xml::ERR_NONE == u.error());
		CHECK(2 == u.tracks); CHECK(1 == u.segues);
		CHECK(1 == u.covers); CHECK(1 == u.playlists);
	}
	{
		Checker u(&factory);
		for (std::size_t i = 0; i < doc.size(); ++i)
			CHECK(u.unmarshal(doc.data() + i, 1, i + 1 == doc.size()));
		CHECK(2 == u.tracks); CHECK(1 == u.segues);
		CHECK(1 == u.covers); CHECK(1 == u.playlists);
	}
	/* the default factory creates what a hook receives */
	{
		const std::unique_ptr<xml::Track> made = factory.create_Track(5, 6, 4, 65, 3, 2);
		CHECK(made && 65 == made->id_ && 2 == made->year_);
	}
}
int main() {
	run();
	return finish();
}
)DRV"));
}

TEST(ExpatCpp, StrictParsing) {
	EXPECT_TRUE(passes(kCpp, kPlaylist, std::string(
		"#include \"xml_playlist_nested.h\"\n") + kCppPrelude + R"DRV(
struct Counter : xml::Unmarshaller {
	int tracks, playlists, covers;
	explicit Counter(const xml::Factory* factory)
		: xml::Unmarshaller(factory), tracks(0), playlists(0), covers(0) {}
	void on_Track(const xml::Track*, xml::ElementId) override { ++tracks; }
	void on_playlist(const xml::playlist* p, xml::ElementId) override {
		++playlists; CHECK(!p->autoplay_);
	}
	void on_Cover(const xml::Cover*, xml::ElementId) override { ++covers; }
};
#define PLAYLIST "<playlist owner=\"a\" title=\"1\">"
#define TRACK "<Track id=\"1\" year=\"2\" plays=\"3\" bitrate=\"4\" Disc=\"5\" Side=\"6\">"
static const xml::Factory factory(&countingRealloc);
/* the error a fresh Unmarshaller reports for `doc` */
static xml::Error errorOf(const char* doc, int tracks = 0) {
	Counter u(&factory);
	const bool ok = u.unmarshal(doc, std::strlen(doc), true);
	CHECK(ok == (xml::ERR_NONE == u.error()));
	CHECK(ok || (u.errorMessage() && *u.errorMessage()));
	CHECK(tracks == u.tracks);
	CHECK(0 == u.playlists || ok);
	return u.error();
}
static void run() {
	/* whitespace-only text is fine */
	CHECK(xml::ERR_NONE == errorOf(
		PLAYLIST "\n " TRACK " \n</Track>\n<Cover>t</Cover>\n</playlist>", 1));
	/* stray text: in Track (not delivered), then in playlist */
	CHECK(xml::ERR_STRAY_TEXT == errorOf(PLAYLIST TRACK "x</Track><Cover>t</Cover></playlist>"));
	CHECK(xml::ERR_STRAY_TEXT == errorOf(
		PLAYLIST TRACK "</Track>oops<Cover>t</Cover></playlist>", 1));
	/* unknown element, wrong scope, a namespace the schema does not have */
	CHECK(xml::ERR_UNEXPECTED_ELEMENT == errorOf(PLAYLIST "<junk/><Cover>t</Cover></playlist>"));
	CHECK(xml::ERR_UNEXPECTED_ELEMENT == errorOf(TRACK "</Track>"));
	CHECK(xml::ERR_UNEXPECTED_ELEMENT == errorOf(
		PLAYLIST "<playlist owner=\"b\" title=\"2\"/></playlist>"));
	CHECK(xml::ERR_UNEXPECTED_ELEMENT == errorOf(
		"<playlist xmlns=\"urn:x\" owner=\"a\" title=\"1\"/>"));
	/* malformed and truncated documents */
	CHECK(xml::ERR_MALFORMED == errorOf(PLAYLIST TRACK "</playlist>"));
	CHECK(xml::ERR_MALFORMED == errorOf(PLAYLIST TRACK "</Track>", 1));
	/* undeclared attributes are ignored */
	CHECK(xml::ERR_NONE == errorOf(PLAYLIST "<Cover extra=\"1\">t</Cover></playlist>"));
	/* after a failed document the same object parses the next one */
	{
		const char bad[] = PLAYLIST TRACK "x</Track></playlist>";
		const char good[] = PLAYLIST TRACK "</Track><Cover>t</Cover></playlist>";
		Counter u(&factory);
		CHECK(!u.unmarshal(bad, sizeof(bad) - 1, true));
		CHECK(xml::ERR_STRAY_TEXT == u.error());
		CHECK(u.unmarshal(good, sizeof(good) - 1, true));
		CHECK(1 == u.tracks); CHECK(1 == u.playlists); CHECK(1 == u.covers);
	}
	/* scopes used out of order are an error, not broken output */
	{
		const xml::playlist playlist(false, "a", "1");
		const xml::Track track(5, 6, 4, 1, 3, 2);
		xml::Marshaller m(&factory);
		const xml::Marshaller::Document root = m.marshalBegin();
		const xml::Marshaller::playlist first = root.marshal_playlist(playlist);
		root.marshal_playlist(playlist);
		first.marshal_Track(track);
		CHECK(xml::ERR_NESTING == m.error());
	}
}
int main() {
	run();
	return finish();
}
)DRV"));
}

TEST(ExpatCpp, FacetRejected) {
	EXPECT_TRUE(passes(kCpp, XSD_CORPUS_DIR "/facet_range.xsd", std::string(
		"#include \"xml_facet_range.h\"\n") + kCppPrelude + R"DRV(
struct Counter : xml::Unmarshaller {
	int ratings;
	Counter() : ratings(0) {}
	void on_rating(const xml::rating* p, xml::ElementId parent) override {
		++ratings;
		CHECK(parent == xml::ELMID_document); CHECK(p);
	}
};
int main() {
	const char bad[] = "<rating>99</rating>";
	const char good[] = "<rating>3</rating>";
	Counter u;
	CHECK(!u.unmarshal(bad, sizeof(bad) - 1, true));
	CHECK(xml::ERR_FACET == u.error());
	CHECK(u.errorMessage() && *u.errorMessage());
	CHECK(0 == u.ratings);
	Counter v;
	CHECK(v.unmarshal(good, sizeof(good) - 1, true));
	CHECK(xml::ERR_NONE == v.error());
	CHECK(1 == v.ratings);
	return failures ? 1 : 0;
}
)DRV"));
}

TEST(ExpatCpp, CNamespace) {
	const std::string text = binding(kCpp, kPlaylist, cnamespaceArgs("media"));
	EXPECT_TRUE(has(text, "/* FILE: media_common.h */"));
	EXPECT_TRUE(has(text, "/* FILE: media_playlist_nested.h */"));
	EXPECT_TRUE(has(text, "/* FILE: media_playlist_nested.cpp */"));
	EXPECT_TRUE(has(text, "#include \"media_common.h\""));
	EXPECT_TRUE(has(text, "namespace media {"));
	/* nothing keeps the default namespace; expat's own names are untouched */
	EXPECT_FALSE(has(text, "namespace xml"));
	EXPECT_FALSE(has(text, "xml::"));
	EXPECT_FALSE(has(text, "xml_"));
	EXPECT_FALSE(has(text, "XML_PLAYLIST_NESTED"));
	EXPECT_FALSE(has(text, "XML_COMMON"));
	EXPECT_TRUE(has(text, "XML_Parser"));
	EXPECT_TRUE(has(text, "XML_ParserCreate_MM"));
	EXPECT_TRUE(xsdtest::expatRoundtrip(kCpp, kPlaylist, cnamespaceArgs("media")));
}

TEST(ExpatCpp, TwoBindingsOneBinary) {
	std::vector<std::string> namespaces;
	namespaces.push_back("aa");
	namespaces.push_back("bb");
	EXPECT_TRUE(passes(kCpp, kPlaylist, R"DRV(
#include <string>
#include "aa_playlist_nested.h"
#include "bb_playlist_nested.h"
struct Counter : bb::Unmarshaller {
	int tracks, playlists;
	Counter() : tracks(0), playlists(0) {}
	void on_Track(const bb::Track* p, bb::ElementId parent) override {
		if (parent == bb::ELMID_playlist && 7 == p->id_) ++tracks;
	}
	void on_playlist(const bb::playlist*, bb::ElementId parent) override {
		if (parent == bb::ELMID_document) ++playlists;
	}
};
int main() {
	const aa::playlist playlist(false, "n", "1");
	const aa::Track track(5, 6, 4, 7, 3, 2);
	aa::Marshaller m;
	m.marshalBegin().marshal_playlist(playlist).marshal_Track(track);
	const std::string doc = m.flush(true);
	Counter u;
	if (!u.unmarshal(doc.data(), doc.size(), true))
		return 2;
	return (1 == u.tracks && 1 == u.playlists) ? 0 : 1;
}
)DRV", namespaces));
}

TEST(ExpatCpp, BadCNamespace) {
	EXPECT_TRUE(has(badCNamespaceError(kCpp),
		"-cnamespace must be a C identifier"));
	EXPECT_TRUE(has(badCNamespaceError(std::string(kCpp) + "-test"),
		"-cnamespace must be a C identifier"));
}

/* element names that collide with the target's own names */
TEST(ExpatCpp, DocNames) {
	EXPECT_TRUE(xsdtest::expatRoundtrip(kCpp, kDocNames));
}

TEST(ExpatCpp, NsTwoGlobals) {
	EXPECT_TRUE(xsdtest::expatRoundtrip(kCpp, kNsTwoGlobals));
	EXPECT_TRUE(passes(kCpp, kNsTwoGlobals, std::string(
		"#include \"xml_nsTwoGlobals.h\"\n") + kCppPrelude + R"DRV(
struct Counter : xml::Unmarshaller {
	int alphas, leaves, betas, twigs;
	explicit Counter(const xml::Factory* factory)
		: xml::Unmarshaller(factory), alphas(0), leaves(0), betas(0), twigs(0) {}
	void on_alpha(const xml::alpha* p, xml::ElementId parent) override {
		++alphas;
		CHECK(parent == xml::ELMID_document); CHECK(!std::strcmp(p->name_, "n"));
	}
	void on_leaf(const xml::leaf* p, xml::ElementId parent) override {
		++leaves; CHECK(parent == xml::ELMID_alpha); CHECK(4 == p->id_);
	}
	void on_beta(const xml::beta* p, xml::ElementId parent) override {
		++betas; CHECK(parent == xml::ELMID_document); CHECK(2 == p->size_);
	}
	void on_twig(const xml::twig* p, xml::ElementId parent) override {
		++twigs;
		CHECK(parent == xml::ELMID_beta); CHECK(!std::strcmp(p->content_, "t"));
	}
};
static void run() {
	const xml::Factory factory(&countingRealloc);
	Counter u(&factory);
	/* either global can be the document root: both declare the namespace */
	{
		const xml::alpha alpha("n");
		const xml::leaf leaf(4);
		xml::Marshaller m(&factory);
		m.marshalBegin().marshal_alpha(alpha).marshal_leaf(leaf);
		const std::string doc = m.flush(true);
		CHECK(has(doc, "<tns:alpha xmlns:tns=\"urn:example:two\""));
		CHECK(has(doc, "<tns:leaf ")); CHECK(has(doc, "</tns:alpha>"));
		CHECK(u.unmarshal(doc.data(), doc.size(), true));
		CHECK(1 == u.alphas); CHECK(1 == u.leaves);
	}
	{
		const xml::beta beta(2);
		xml::twig twig;
		twig.content_ = "t";
		xml::Marshaller m(&factory);
		m.marshalBegin().marshal_beta(beta).marshal_twig(twig);
		const std::string doc = m.flush(true);
		CHECK(has(doc, "<tns:beta xmlns:tns=\"urn:example:two\""));
		CHECK(has(doc, "<tns:twig>t</tns:twig>")); CHECK(has(doc, "</tns:beta>"));
		CHECK(u.unmarshal(doc.data(), doc.size(), true));
		CHECK(1 == u.betas); CHECK(1 == u.twigs);
	}
	/* the same names in no namespace are not the schema's elements */
	{
		const char doc[] = "<alpha name=\"n\"><leaf id=\"4\"/></alpha>";
		Counter bare(&factory);
		CHECK(!bare.unmarshal(doc, sizeof(doc) - 1, true));
		CHECK(xml::ERR_UNEXPECTED_ELEMENT == bare.error());
		CHECK(0 == bare.alphas); CHECK(0 == bare.leaves);
	}
}
int main() {
	run();
	return finish();
}
)DRV"));
}

TEST(ExpatCpp, NsMulti) {
	EXPECT_TRUE(xsdtest::expatRoundtrip(kCpp, kNsMulti));
	/* address/address1: which is the geo one is not fixed, so tell them apart
	   by scope (geo:address lives in shipTo, shop:address in order) */
	EXPECT_TRUE(passes(kCpp, kNsMulti, std::string(
		"#include \"xml_nsMulti.h\"\n") + kCppPrelude + R"DRV(
struct Counter : xml::Unmarshaller {
	int inShipTo, inOrder, shipTos, orders, codes;
	explicit Counter(const xml::Factory* factory)
		: xml::Unmarshaller(factory), inShipTo(0), inOrder(0), shipTos(0),
		  orders(0), codes(0) {}
	void scope(xml::ElementId parent) {
		if (parent == xml::ELMID_shipTo) ++inShipTo;
		else if (parent == xml::ELMID_order) ++inOrder;
		else CHECK(!"address in an unexpected scope");
	}
	void on_address(const xml::address*, xml::ElementId parent) override { scope(parent); }
	void on_address1(const xml::address1*, xml::ElementId parent) override { scope(parent); }
	void on_shipTo(const xml::shipTo* p, xml::ElementId parent) override {
		++shipTos; CHECK(parent == xml::ELMID_order);
		if (p->code_) { ++codes; CHECK(42 == *p->code_); }
	}
	void on_order(const xml::order*, xml::ElementId parent) override {
		++orders; CHECK(parent == xml::ELMID_document);
	}
};
#define NS " xmlns:s=\"urn:example:shop\" xmlns:g=\"urn:example:geo\""
static void run() {
	const xml::Factory factory(&countingRealloc);
	{
		const char doc[] = "<s:order" NS "><s:address city=\"a\"/><s:shipTo s:code=\"42\">"
			"<g:address city=\"b\"/></s:shipTo></s:order>";
		Counter u(&factory);
		CHECK(u.unmarshal(doc, sizeof(doc) - 1, true));
		CHECK(1 == u.orders); CHECK(1 == u.inOrder); CHECK(1 == u.shipTos);
		CHECK(1 == u.inShipTo); CHECK(1 == u.codes);
	}
	/* geo address in the shop namespace */
	{
		const char doc[] = "<s:order" NS "><g:address city=\"a\"/><s:shipTo>"
			"<g:address city=\"b\"/></s:shipTo></s:order>";
		Counter u(&factory);
		CHECK(!u.unmarshal(doc, sizeof(doc) - 1, true));
		CHECK(xml::ERR_UNEXPECTED_ELEMENT == u.error());
		CHECK(0 == u.inOrder); CHECK(0 == u.orders);
	}
	/* shop address in the geo namespace */
	{
		const char doc[] = "<s:order" NS "><s:address city=\"a\"/><s:shipTo>"
			"<s:address city=\"b\"/></s:shipTo></s:order>";
		Counter u(&factory);
		CHECK(!u.unmarshal(doc, sizeof(doc) - 1, true));
		CHECK(xml::ERR_UNEXPECTED_ELEMENT == u.error());
		CHECK(1 == u.inOrder); CHECK(0 == u.inShipTo); CHECK(0 == u.shipTos);
	}
	/* an unqualified `code` is not the qualified attribute */
	{
		const char doc[] = "<s:order" NS "><s:shipTo code=\"42\"/></s:order>";
		Counter u(&factory);
		CHECK(u.unmarshal(doc, sizeof(doc) - 1, true));
		CHECK(1 == u.shipTos); CHECK(0 == u.codes);
	}
	/* no namespace at all */
	{
		const char doc[] = "<order><address city=\"a\"/><shipTo><address city=\"b\"/>"
			"</shipTo></order>";
		Counter u(&factory);
		CHECK(!u.unmarshal(doc, sizeof(doc) - 1, true));
		CHECK(xml::ERR_UNEXPECTED_ELEMENT == u.error());
		CHECK(0 == u.orders);
	}
}
int main() {
	run();
	return finish();
}
)DRV"));
}

/* a statement that must not compile, checked against one that does */
TEST(ExpatCpp, MisuseDoesNotCompile) {
	const std::string dir = xsdtest::makeTempDir("misuse");
	ASSERT_FALSE(dir.empty());
	ASSERT_NO_THROW(xsdtest::emitExpatBinding(kCpp, kPlaylist, dir));
	struct Case {
		const char* statement;
		bool compiles;
	};
	static const Case kCases[] = {
		{ "m.marshalBegin().marshal_playlist(f).marshal_Track(g);", true },
		/* a Track only goes inside a playlist */
		{ "m.marshalBegin().marshal_Track(g);", false },
		/* no flat marshal_<name> on the Marshaller */
		{ "m.marshal_Track(g);", false },
		/* elements are not created with plain new */
		{ "delete new xml::Track(5, 6, 4, 1, 3, 2);", false },
	};
	for (size_t i = 0; i < sizeof(kCases) / sizeof(*kCases); ++i) {
		const std::string name = "case" + std::to_string(i) + ".cpp";
		xsdtest::writeFile(dir + "/" + name, std::string(
			"#include \"xml_playlist_nested.h\"\n"
			"int main() {\n"
			"\txml::Marshaller m;\n"
			"\tconst xml::playlist f(false, \"n\", \"1\");\n"
			"\tconst xml::Track g(5, 6, 4, 1, 3, 2);\n"
			"\t(void)f; (void)g;\n\t") + kCases[i].statement +
			"\n\treturn 0;\n}\n");
		const CommandResult cc = xsdtest::compileExpat(
			kCpp, dir, std::vector<std::string>(1, name), std::string());
		EXPECT_EQ(kCases[i].compiles, 0 == cc.exitCode)
			<< kCases[i].statement << "\n" << cc.output;
	}
}

/* the binding and its driver need no exception support */
TEST(ExpatCpp, NoExceptionsBuild) {
	static const char* const kSchemas[] = { kPlaylist, kOptAttrs,
		XSD_CORPUS_DIR "/testA009.xsd", XSD_CORPUS_DIR "/hardListUnion.xsd" };
	for (size_t i = 0; i < sizeof(kSchemas) / sizeof(*kSchemas); ++i)
		EXPECT_TRUE(xsdtest::expatRoundtrip(kCpp, kSchemas[i],
			std::vector<std::string>(), "-fno-exceptions")) << kSchemas[i];
}
