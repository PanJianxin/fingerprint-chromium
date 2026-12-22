// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CONTENT_PUBLIC_BROWSER_PANDA_SPACE_CONFIG_H_
#define CONTENT_PUBLIC_BROWSER_PANDA_SPACE_CONFIG_H_

#include <map>
#include <set>
#include <string>
#include <string_view>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/json/json_reader.h"
#include "base/no_destructor.h"
#include "base/values.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"

namespace content::panda {

inline bool IsNativeSpaceHost() {
  return base::CommandLine::ForCurrentProcess()->HasSwitch("panda-native-space");
}

inline bool IsManagedSpaceProfileKey(std::string_view key) {
  return key.starts_with("Panda-");
}

inline bool IsManagedSpaceProfilePath(const base::FilePath& path,
                                      const base::FilePath& user_data_dir) {
  return IsNativeSpaceHost() && !path.ReferencesParent() &&
         path.DirName() == user_data_dir &&
         IsManagedSpaceProfileKey(path.BaseName().AsUTF8Unsafe());
}

// A managed Profile is immutable while running. Each renderer and NetworkContext
// obtains its own Profile's configuration, never another instance's launch flags.
// This opt-in native-host experiment does not affect ordinary Chromium launches.
struct SpaceConfig {
  bool enabled = false;
  int debug_port = 0;
  std::string template_id;
  std::string template_name;
  std::string instance_id;
  std::string name;
  std::string exit_ip;
  std::string proxy_server;
  std::string proxy_bypass_list;
  base::DictValue switches;
};

inline auto& ActiveAgentInstances() {
  static base::NoDestructor<std::set<std::string>> active;
  return *active;
}

inline auto& SpaceConfigs() {
  static base::NoDestructor<std::map<base::FilePath, SpaceConfig>> configs;
  return *configs;
}

inline void InitializeSpaceConfig(const base::FilePath& profile_path,
                                  const std::string& json) {
  SpaceConfig config;
  auto root = base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (root) {
    auto string = [&](const char* key) {
      const auto* value = root->FindString(key);
      return value ? *value : std::string();
    };
    config.debug_port = root->FindInt("debugPort").value_or(0);
    config.template_id = string("templateId");
    config.template_name = string("templateName");
    config.instance_id = string("instanceId");
    config.name = string("name");
    config.exit_ip = string("exitIp");
    config.proxy_server = string("proxyServer");
    config.proxy_bypass_list = string("proxyBypassList");
    if (const auto* switches = root->FindDict("switches"))
      config.switches = switches->Clone();
    config.enabled = !config.template_id.empty() && !config.instance_id.empty();
  }
  SpaceConfigs().insert_or_assign(profile_path, std::move(config));
}

inline const SpaceConfig& GetSpaceConfig(const base::FilePath& profile_path) {
  static base::NoDestructor<SpaceConfig> disabled;
  const auto it = SpaceConfigs().find(profile_path);
  return it == SpaceConfigs().end() ? *disabled : it->second;
}

inline bool IsEnvironmentSwitch(const std::string& key) {
  return key.starts_with("fingerprint") || key == "disable-spoofing" ||
         key == "user-agent" || key == "lang" || key == "accept-lang" ||
         key == "panda-canvas-seed" || key == "panda-webgl-seed" ||
         key == "panda-audio-seed" || key == "panda-client-rects-seed";
}

inline void ApplyRendererConfig(const base::FilePath& profile_path,
                                base::CommandLine* command) {
  const auto& config = GetSpaceConfig(profile_path);
  if (!config.enabled) return;
  const auto inherited = command->GetSwitches();
  for (const auto& [key, value] : inherited)
    if (IsEnvironmentSwitch(key)) command->RemoveSwitch(key);
  for (const auto [key, value] : config.switches)
    if (IsEnvironmentSwitch(key) && value.is_string())
      command->AppendSwitchASCII(key, value.GetString());
}

inline void ApplyUserAgentMetadata(const SpaceConfig& config,
                                    blink::UserAgentMetadata* metadata) {
  if (!config.enabled) return;
  if (const auto* platform = config.switches.FindString("fingerprint-platform")) {
    metadata->platform = *platform == "windows" ? "Windows" :
        *platform == "macos" ? "macOS" : "Linux";
    metadata->architecture = *platform == "macos" ? "arm" : "x86";
    metadata->bitness = "64";
    metadata->mobile = false;
    metadata->model.clear();
  }
  if (const auto* version = config.switches.FindString("fingerprint-platform-version"))
    metadata->platform_version = *version;
  if (const auto* version = config.switches.FindString("fingerprint-brand-version")) {
    metadata->full_version = *version;
    const auto major = version->substr(0, version->find('.'));
    bool has_chrome = false;
    for (auto& brand : metadata->brand_version_list) {
      if (brand.brand == "Chromium" || brand.brand == "Google Chrome")
        brand.version = major;
      has_chrome |= brand.brand == "Google Chrome";
    }
    for (auto& brand : metadata->brand_full_version_list)
      if (brand.brand == "Chromium" || brand.brand == "Google Chrome")
        brand.version = *version;
    const auto* brand = config.switches.FindString("fingerprint-brand");
    if (!has_chrome && brand && *brand == "chrome") {
      metadata->brand_version_list.push_back({"Google Chrome", major});
      metadata->brand_full_version_list.push_back({"Google Chrome", *version});
    }
  }
}

}  // namespace content::panda
#endif
