#pragma once

namespace inkcast {

/**
 * Builds one visitor from several lambdas, for std::visit. A variant alternative with no matching
 * lambda is a compile error, so every visit handles every case.
 */
template <class... Handlers>
struct Overloaded : Handlers... {
  using Handlers::operator()...;
};

}  // namespace inkcast
