#pragma once

#include <boost/beast/http.hpp>

namespace inkcast::http {

using Request = boost::beast::http::request<boost::beast::http::string_body>;
using Response = boost::beast::http::response<boost::beast::http::string_body>;

/** Answers one request: `/health`, or a file of the embedded web viewer, or 404. */
Response respond(const Request& request);

}  // namespace inkcast::http
