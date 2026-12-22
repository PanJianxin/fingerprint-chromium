// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_DEVTOOLS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_DEVTOOLS_H_

#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_socket_factory.h"
#include "net/base/net_errors.h"
#include "net/log/net_log_source.h"
#include "net/socket/tcp_server_socket.h"

class PandaProfileDevToolsSocketFactory final
    : public content::DevToolsSocketFactory {
 public:
  explicit PandaProfileDevToolsSocketFactory(int port) : port_(port) {}
 private:
  std::unique_ptr<net::ServerSocket> CreateForHttpServer() override {
    auto socket = std::make_unique<net::TCPServerSocket>(nullptr, net::NetLogSource());
    if (socket->ListenWithAddressAndPort("127.0.0.1", port_, 10) == net::OK)
      return socket;
    return nullptr;
  }
  std::unique_ptr<net::ServerSocket> CreateForTethering(std::string*) override {
    return nullptr;
  }
  const int port_;
};

inline void PandaStartProfileEndpoint(Profile* profile, int requested_port) {
  if (requested_port <= 0 || requested_port > 65535) return;
  content::DevToolsAgentHost::StartRemoteDebuggingServerForBrowserContext(
      std::make_unique<PandaProfileDevToolsSocketFactory>(requested_port),
      profile, profile->GetPath());
}
#endif
