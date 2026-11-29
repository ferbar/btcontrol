#ifndef BASE64_H
#define BASE64_H
/**
 * base64 (RFC 4648, mit padding), header only, dünner wrapper um boost::beast::detail::base64
 * (Boost >= 1.71, "detail" = keine Stabilitätsgarantie von Boost -> nur hier verwendet)
 * - jsonmessage.cpp: binäre strings (GETIMAGE_REPLY.img) in json
 * - websocketclient.cpp: Sec-WebSocket-Accept
 */
#include <string>
#include <stddef.h>
#include <boost/beast/core/detail/base64.hpp>

inline std::string base64Encode(const void *data, size_t n)
{
	std::string ret(boost::beast::detail::base64::encoded_size(n), '\0');
	ret.resize(boost::beast::detail::base64::encode(&ret[0], data, n));
	return ret;
}

/**
 * strikt (beast ist großzügig und hört bei ungültigen zeichen einfach auf):
 * länge % 4 == 0, '=' nur (max. 2x) am ende, keine fremden zeichen/whitespaces
 * @return false bei ungültigem input
 */
inline bool base64Decode(const std::string &in, std::string &out)
{
	out.clear();
	if(in.size() % 4 != 0) return false;
	size_t pad=0;
	while(pad < 2 && pad < in.size() && in[in.size()-1-pad] == '=') pad++;
	const size_t expected=in.size()/4*3 - pad;
	std::string tmp(boost::beast::detail::base64::decoded_size(in.size()), '\0');
	std::pair<size_t, size_t> r=boost::beast::detail::base64::decode(&tmp[0], in.data(), in.size());
	// r.second = gelesene zeichen (ohne padding), r.first = geschriebene bytes
	if(r.second != in.size() - pad || r.first != expected) return false;
	tmp.resize(r.first);
	out.swap(tmp);
	return true;
}

#endif
