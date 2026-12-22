// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef NET_SSL_PANDA_TLS_CONFIG_H_
#define NET_SSL_PANDA_TLS_CONFIG_H_

#include <algorithm>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "openssl/ssl.h"

namespace net {
using PandaTLSConfig = std::map<std::string, std::string>;

inline std::string PandaTLSValue(const PandaTLSConfig& config, const char* key) {
  auto it = config.find(key);
  return it == config.end() ? "" : it->second;
}
inline int PandaTLSGrease(const PandaTLSConfig& config, int native_value) {
  if (PandaTLSValue(config, "mode") != "custom" ||
      PandaTLSValue(config, "grease").empty()) return native_value;
  return PandaTLSValue(config, "grease") == "1";
}
inline bool PandaTLSList(const std::string& value,
                         std::initializer_list<uint16_t> allowed,
                         std::vector<uint16_t>* output) {
  size_t start = 0;
  std::set<uint16_t> seen;
  while (start < value.size()) {
    size_t end = value.find(',', start);
    std::string item = value.substr(start, end - start);
    if (item.size() != 6 || item.substr(0, 2) != "0x") return false;
    uint16_t id = 0;
    for (size_t i = 2; i < item.size(); ++i) {
      char c = item[i];
      int digit = c >= '0' && c <= '9' ? c - '0' :
                  c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
      if (digit < 0) return false;
      id = (id << 4) | digit;
    }
    if (std::find(allowed.begin(), allowed.end(), id) == allowed.end() ||
        !seen.insert(id).second) return false;
    output->push_back(id);
    if (end == std::string::npos) break;
    start = end + 1;
    if (start == value.size()) return false;
  }
  return !output->empty();
}

// Applies only before the first handshake. It does not modify certificates,
// install a TLS interceptor, or claim to emulate another browser family.
inline bool ApplyPandaTLSConfig(SSL* ssl, const PandaTLSConfig& config) {
  const std::string mode = PandaTLSValue(config, "mode");
  if (mode.empty()) return config.empty();
  if (mode == "native") return config.size() == 1;
  if (mode != "custom" || config.size() <= 1) return false;
  for (const auto& item : config) if (item.second.empty()) return false;
  for (const char* key : {"grease", "permute-extensions"}) {
    const auto value = PandaTLSValue(config, key);
    if (!value.empty() && value != "0" && value != "1") return false;
  }
  const auto grease = PandaTLSValue(config, "grease");
  if (!grease.empty()) SSL_set_grease_enabled(ssl, grease == "1");
  const auto preference = PandaTLSValue(config, "cipher-preference");
  if (!preference.empty()) {
    if (preference != "aes" && preference != "chacha") return false;
    bssl::SSL_set_aes_hw_override_for_testing(ssl, preference == "aes");
  }
  const auto permute = PandaTLSValue(config, "permute-extensions");
  if (!permute.empty()) SSL_set_permute_extensions(ssl, permute == "1");
  for (const char* key : {"min-version", "max-version"}) {
    const auto value = PandaTLSValue(config, key);
    if (value.empty()) continue;
    uint16_t version = value == "1.2" ? TLS1_2_VERSION :
                       value == "1.3" ? TLS1_3_VERSION : 0;
    if (!version || !(std::string(key) == "min-version" ?
          SSL_set_min_proto_version(ssl, version) :
          SSL_set_max_proto_version(ssl, version))) return false;
  }
  if (PandaTLSValue(config, "min-version") == "1.3" &&
      PandaTLSValue(config, "max-version") == "1.2") return false;
  auto groups = PandaTLSValue(config, "supported-groups");
  if (!groups.empty()) {
    std::vector<uint16_t> ids;
    if (!PandaTLSList(groups, {0x11ec, 0x001d, 0x0017, 0x0018, 0x0019}, &ids) ||
        !SSL_set1_group_ids(ssl, ids.data(), ids.size()) ||
        !SSL_set1_client_key_shares(ssl, ids.data(), 1)) return false;
  }
  auto signatures = PandaTLSValue(config, "signature-algorithms");
  if (!signatures.empty()) {
    std::vector<uint16_t> ids;
    if (!PandaTLSList(signatures, {0x0403, 0x0804, 0x0401, 0x0503, 0x0805,
                                 0x0501, 0x0806, 0x0601}, &ids) ||
        !SSL_set_verify_algorithm_prefs(ssl, ids.data(), ids.size())) return false;
  }
  auto alpn = PandaTLSValue(config, "alpn");
  if (!alpn.empty()) {
    std::vector<uint8_t> wire;
    std::set<std::string> seen;
    size_t start = 0;
    while (start < alpn.size()) {
      size_t end = alpn.find(',', start);
      auto protocol = alpn.substr(start, end - start);
      if ((protocol != "h2" && protocol != "http/1.1") ||
          !seen.insert(protocol).second) return false;
      wire.push_back(static_cast<uint8_t>(protocol.size()));
      wire.insert(wire.end(), protocol.begin(), protocol.end());
      if (end == std::string::npos) break;
      start = end + 1;
      if (start == alpn.size()) return false;
    }
    if (SSL_set_alpn_protos(ssl, wire.data(), wire.size()) != 0) return false;
  }
  const auto cipher_list = PandaTLSValue(config, "cipher-list");
  // BoringSSL's cipher-list API configures TLS <= 1.2; TLS 1.3 remains native.
  if (!cipher_list.empty() && !SSL_set_strict_cipher_list(ssl, cipher_list.c_str()))
    return false;
  return true;
}
}  // namespace net
#endif  // NET_SSL_PANDA_TLS_CONFIG_H_
