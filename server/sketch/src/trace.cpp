#include "sketch/sketch.hpp"

namespace inkcast::sketch {

// The contract for stroke recovery; the method comes with milestone 8.
Tracing Tracer::trace(const Bitmap& /*ink*/) const { return {}; }

}  // namespace inkcast::sketch
