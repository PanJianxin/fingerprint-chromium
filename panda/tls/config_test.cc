// Component-level test with the BoringSSL revision pinned by Chromium 148 DEPS.
#include "panda_tls_config.h"
#include <cassert>
#include <cstdio>

std::vector<uint8_t> Hello(const net::PandaTLSConfig& config) {
  bssl::UniquePtr<SSL_CTX> ctx(SSL_CTX_new(TLS_method()));
  SSL_CTX_set_grease_enabled(ctx.get(), net::PandaTLSGrease(config, 1));
  bssl::UniquePtr<SSL> ssl(SSL_new(ctx.get()));
  SSL_set_connect_state(ssl.get());
  SSL_set_permute_extensions(ssl.get(), 1);
  assert(net::ApplyPandaTLSConfig(ssl.get(), config));
  BIO* input = BIO_new(BIO_s_mem());
  BIO* output = BIO_new(BIO_s_mem());
  SSL_set_bio(ssl.get(), input, output);
  assert(SSL_do_handshake(ssl.get()) == -1);
  const uint8_t* data = nullptr;
  size_t size = 0;
  assert(BIO_mem_contents(output, &data, &size));
  assert(size > 50);
  return std::vector<uint8_t>(data, data + size);
}

int main() {
  bssl::UniquePtr<SSL_CTX> ctx(SSL_CTX_new(TLS_method()));
  bssl::UniquePtr<SSL> ssl(SSL_new(ctx.get()));
  assert(!net::ApplyPandaTLSConfig(ssl.get(), {{"mode","custom"}}));
  assert(!net::ApplyPandaTLSConfig(ssl.get(), {{"mode","custom"},{"alpn","h3"}}));
  assert(!net::ApplyPandaTLSConfig(ssl.get(), {{"mode","native"},{"grease","0"}}));
  assert(!net::ApplyPandaTLSConfig(ssl.get(), {{"mode","custom"},{"supported-groups","0xffff"}}));
  assert(!net::ApplyPandaTLSConfig(ssl.get(), {{"mode","custom"},{"signature-algorithms","0x0403,0x0403"}}));
  assert(!net::ApplyPandaTLSConfig(ssl.get(), {{"mode","custom"},{"grease","true"}}));
  assert(!net::ApplyPandaTLSConfig(ssl.get(), {{"mode","custom"},{"grease",""}}));
  assert(!net::ApplyPandaTLSConfig(ssl.get(), {{"mode",""}}));
  const net::PandaTLSConfig custom = {{"mode","custom"},{"grease","0"},
      {"permute-extensions","0"},{"alpn","http/1.1,h2"},
      {"supported-groups","0x001d,0x0017"},
      {"signature-algorithms","0x0804,0x0403"},
      {"min-version","1.2"},{"max-version","1.2"},
      {"cipher-list","ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES128-GCM-SHA256"}};
  for (const auto& config : {net::PandaTLSConfig{}, custom, custom}) {
    auto hello = Hello(config);
    for (uint8_t byte : hello) std::printf("%02x", byte);
    std::printf("\n");
  }
}
