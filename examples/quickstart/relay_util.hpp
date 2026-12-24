// Shared helper for the C++ quickstart endpoint (cpp-xml-expat bindings).
//
// The generated `Unmarshaller` reports each element through an `on_<name>` hook
// that fires at the element's END tag — i.e. post-order, children before their
// parent — and frees the element when the hook returns. So to relay a <message>
// we copy out the values as they arrive, bundle each <hop>'s <endpoint>/<lang>
// into it, then re-emit everything in schema order through the generated
// `Marshaller` scopes with one extra <hop> appended for this endpoint.
#ifndef RELAY_UTIL_HPP
#define RELAY_UTIL_HPP

#include <cstdint>
#include <string>
#include <vector>
#include "xml_message.h"

// An optional string attribute: absent in the document is NULL in the binding.
struct OptionalText {
	bool present = false;
	std::string text;
	void set(const char* p) { present = p != nullptr; text = p ? p : ""; }
	const char* get() const { return present ? text.c_str() : nullptr; }
};

class MessageCapture : public xml::Unmarshaller {
public:
	struct Hop {
		bool hasSeq;
		int32_t seq;
		std::string endpoint;
		std::string lang;
	};
	std::string subject_;
	int priority_ = 0;
	bool hasHeader_ = false;
	OptionalText id_;
	OptionalText kind_;
	std::vector<Hop> hops_;

private:
	std::string pendingEndpoint_;
	std::string pendingLang_;
	// text content is NULL only when the factory ran out of memory
	static std::string text(const char* p) { return p ? p : ""; }
	void on_subject(const xml::subject* o, xml::ElementId) override {
		subject_ = text(o->content_);
	}
	void on_priority(const xml::priority* o, xml::ElementId) override {
		priority_ = o->content_;
	}
	void on_header(const xml::header* o, xml::ElementId) override {
		hasHeader_ = true;
		id_.set(o->id_);
		kind_.set(o->kind_);
	}
	void on_endpoint(const xml::endpoint* o, xml::ElementId) override {
		pendingEndpoint_ = text(o->content_);
	}
	void on_lang(const xml::lang* o, xml::ElementId) override {
		pendingLang_ = text(o->content_);
	}
	// seq is an optional attribute -> a pointer, NULL when absent
	void on_hop(const xml::hop* o, xml::ElementId) override {
		hops_.push_back({o->seq_ != nullptr, o->seq_ ? *o->seq_ : 0,
		                 pendingEndpoint_, pendingLang_});
	}
};

// Marshal one <hop> with its two children under the open <message>.
inline void marshalHop(const xml::Marshaller::message& message,
                       const int32_t* seq, const std::string& endpointName,
                       const std::string& langName) {
	const xml::Marshaller::hop hop = message.marshal_hop(xml::hop(seq));
	xml::endpoint endpoint;
	endpoint.content_ = endpointName.c_str();
	hop.marshal_endpoint(endpoint);
	xml::lang lang;
	lang.content_ = langName.c_str();
	hop.marshal_lang(lang);
}

// Re-marshal the captured message in schema order, appending one <hop> for this
// endpoint; returns the XML document text. The header is reproduced unchanged.
// Each marshal_<child> exists only on the scope of its parent, so a misplaced
// call does not compile; the open tags close as the scopes are left behind.
inline std::string appendHopAndMarshal(const MessageCapture& cap,
                                       const std::string& endpointName,
                                       const std::string& langName) {
	xml::Marshaller out;
	const xml::Marshaller::message message =
		out.marshalBegin().marshal_message(xml::message());

	const xml::Marshaller::header header =
		message.marshal_header(xml::header(cap.id_.get(), cap.kind_.get()));
	xml::subject subject;
	subject.content_ = cap.subject_.c_str();
	header.marshal_subject(subject);
	xml::priority priority;
	priority.content_ = static_cast<uint8_t>(cap.priority_);
	header.marshal_priority(priority);

	for (const auto& h : cap.hops_)
		marshalHop(message, h.hasSeq ? &h.seq : nullptr, h.endpoint, h.lang);
	const int32_t seq = static_cast<int32_t>(cap.hops_.size() + 1);
	marshalHop(message, &seq, endpointName, langName);
	return out.flush(true);
}

#endif // RELAY_UTIL_HPP
