#pragma once

#include <string>

namespace inkcast::protocol {

/** A short, URL-safe id (1 to 64 of A-Z, a-z, 0-9, '_' and '-'). The tag keeps the kinds of id apart. */
template <class Tag>
struct Id {
  std::string value;
};

using ObjectId = Id<struct ObjectIdTag>;
using ConnectionId = Id<struct ConnectionIdTag>;
/** The label the server draws next to a region of new ink on the image it sends to the model. */
using RegionId = Id<struct RegionIdTag>;

}  // namespace inkcast::protocol
