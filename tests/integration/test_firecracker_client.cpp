#include "brick64/vmm/firecracker_client.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int main() {
  char directory[] = "/tmp/brick64-fc-test-XXXXXX";
  if (::mkdtemp(directory) == nullptr) return 1;
  const std::string path = std::string(directory) + "/api.sock";

  const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (listener < 0) return 2;
  struct sockaddr_un address {};
  address.sun_family = AF_UNIX;
  if (path.size() >= sizeof(address.sun_path)) return 3;
  std::memcpy(address.sun_path, path.c_str(), path.size() + 1U);
  const auto length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + path.size() + 1U);
  if (::bind(listener, reinterpret_cast<const sockaddr*>(&address), length) != 0 ||
      ::listen(listener, 1) != 0) return 4;

  std::thread server([listener]() {
    const int peer = ::accept(listener, nullptr, nullptr);
    if (peer >= 0) {
      char request[2048]{};
      (void)::recv(peer, request, sizeof(request), 0);
      static constexpr char response[] =
          "HTTP/1.1 204 No Content\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      (void)::send(peer, response, sizeof(response) - 1U, MSG_NOSIGNAL);
      (void)::close(peer);
    }
    (void)::close(listener);
  });

  bricks64::vmm::FirecrackerClient client(path);
  bricks64::vmm::HttpResponse response{};
  const auto ec = client.start_instance(response);
  server.join();
  (void)::unlink(path.c_str());
  (void)::rmdir(directory);
  if (ec || response.status_code != 204 || !response.body.empty()) return 5;

  const auto bad = client.send_request("PUT\r\nX: y", "/actions", "{}", response);
  if (bad != std::make_error_code(std::errc::invalid_argument)) return 6;
  return 0;
}
