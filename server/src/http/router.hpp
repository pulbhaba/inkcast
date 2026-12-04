#pragma once

#include <string_view>

#include <boost/beast/http.hpp>

#include "collect/drawing_store.hpp"
#include "image/image.hpp"

namespace inkcast::http {

using Request = boost::beast::http::request<boost::beast::http::string_body>;
using Response = boost::beast::http::response<boost::beast::http::string_body>;

/**
 * Answers one plain request: `/health`, `/frame.jpg` (the last accepted page, or 404 while `frame` is
 * null), a file of the embedded web viewer, or 404. With `drawings` (`--collect`), also the labelling
 * page at `/label` and the `/api/drawings` endpoints of `protocol/drawings.md`; without, those are 404.
 */
Response respond(const Request& request, const image::Bytes* frame, const collect::DrawingStore* drawings = nullptr);

/** The request's path without the query string. */
std::string_view request_path(const Request& request);

}  // namespace inkcast::http
