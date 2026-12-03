// Sends photos to a running server over the phone protocol, as the phone app would:
// `fake-phone [--interval <ms>] <ws://host:port/phone> <photo.jpg>...`

#include <charconv>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/websocket.hpp>

#include "protocol/frame_message.hpp"
#include "protocol/json.hpp"

namespace {

namespace asio = boost::asio;
namespace websocket = boost::beast::websocket;
namespace protocol = inkcast::protocol;
using tcp = asio::ip::tcp;

constexpr std::string_view usage = "Usage: fake-phone [--interval <ms>] <ws://host:port/phone> <photo.jpg>...\n";

struct Options {
  std::chrono::milliseconds interval{2000};
  std::string url;
  std::vector<std::filesystem::path> photos;
};

std::optional<Options> parse_options(std::span<char* const> args) {
  Options options;
  for (std::size_t i = 1; i < args.size(); ++i) {
    const std::string_view arg = args[i];
    if (arg == "--interval" && i + 1 < args.size()) {
      const std::string_view value = args[++i];
      int ms = 0;
      const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), ms);
      if (error != std::errc{} || end != value.data() + value.size() || ms < 0) {
        return std::nullopt;
      }
      options.interval = std::chrono::milliseconds(ms);
    } else if (options.url.empty()) {
      options.url = arg;
    } else {
      options.photos.emplace_back(arg);
    }
  }
  if (options.url.empty() || options.photos.empty()) {
    return std::nullopt;
  }
  return options;
}

struct Url {
  std::string host;
  std::string port;
  std::string path;
};

/** Only plain `ws://host[:port][/path]`: TLS arrives in milestone 5. */
std::optional<Url> parse_url(std::string_view url) {
  constexpr std::string_view scheme = "ws://";
  if (!url.starts_with(scheme)) {
    return std::nullopt;
  }
  url.remove_prefix(scheme.size());
  const auto slash = url.find('/');
  const std::string_view authority = url.substr(0, slash);
  const std::string_view path = slash == std::string_view::npos ? "/phone" : url.substr(slash);
  const auto colon = authority.rfind(':');
  if (authority.empty() || colon == 0) {
    return std::nullopt;
  }
  return Url{.host = std::string(authority.substr(0, colon)),
             .port = colon == std::string_view::npos ? "80" : std::string(authority.substr(colon + 1)),
             .path = std::string(path)};
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("cannot read " + path.string());
  }
  return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void send_text(websocket::stream<tcp::socket>& socket, const protocol::PhoneMessage& message) {
  socket.text(true);
  socket.write(asio::buffer(protocol::serialise(message)));
}

int run(const Options& options, const Url& url) {
  asio::io_context io;
  tcp::resolver resolver(io);
  websocket::stream<tcp::socket> socket(io);
  asio::connect(socket.next_layer(), resolver.resolve(url.host, url.port));
  socket.handshake(url.host + ":" + url.port, url.path);
  send_text(socket, protocol::HelloMessage{"lan"});
  for (std::size_t i = 0; i < options.photos.size(); ++i) {
    if (i > 0) {
      std::this_thread::sleep_for(options.interval);
    }
    // A heartbeat before each frame keeps the phone connected at intervals up to the 15 s timeout.
    send_text(socket, protocol::HeartbeatMessage{now_ms()});
    const auto jpeg = read_file(options.photos[i]);
    const auto seq = static_cast<std::int64_t>(i + 1);
    const auto message = protocol::encode_frame({.seq = seq, .captured_at = now_ms()}, jpeg);
    socket.binary(true);
    socket.write(asio::buffer(message));
    std::cout << "sent frame " << seq << ": " << options.photos[i].filename().string() << " (" << message.size() << " bytes)"
              << std::endl;
  }
  socket.close(websocket::close_code::normal);
  return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
  const auto options = parse_options(std::span<char* const>(argv, static_cast<std::size_t>(argc)));
  const auto url = options ? parse_url(options->url) : std::nullopt;
  if (!options || !url) {
    std::cerr << usage;
    return 2;
  }
  try {
    return run(*options, *url);
  } catch (const std::exception& failure) {
    std::cerr << "fake-phone: " << failure.what() << "\n";
    return 1;
  }
}
