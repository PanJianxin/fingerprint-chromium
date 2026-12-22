// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_PROFILE_LIFECYCLE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_PANDA_SPACE_PROFILE_LIFECYCLE_H_
#include "base/functional/bind.h"
#include "chrome/browser/autocomplete/shortcuts_backend_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/omnibox/browser/shortcuts_backend.h"
#include "content/public/browser/panda_space_config.h"

inline void PandaCloseManagedProfile(const base::FilePath& path,
                                    base::OnceCallback<void(bool)> callback) {
  auto* manager = g_browser_process->profile_manager();
  if (!manager) {
    std::move(callback).Run(false);
    return;
  }
  // Capture the existing keyed service before Profile destruction. Do not
  // create a database for a cancelled open that never had an omnibox.
  scoped_refptr<ShortcutsBackend> shortcuts;
  if (auto* profile = manager->GetProfileByPath(path)) {
    shortcuts = ShortcutsBackendFactory::GetForProfileIfExists(profile);
  }
  manager->UnloadPandaProfile(
      path,
      base::BindOnce(
          [](ProfileManager* profile_manager, const base::FilePath& profile_path,
             scoped_refptr<ShortcutsBackend> backend,
             base::OnceCallback<void(bool)> completion, bool closed) {
            if (closed) {
              // Remove the host registration after Profile destruction.
              // The manager still owns the directory and any reuse policy.
              auto& storage = profile_manager->GetProfileAttributesStorage();
              if (storage.GetProfileAttributesWithPath(profile_path))
                storage.RemoveProfile(profile_path);
              content::panda::SpaceConfigs().erase(profile_path);
              if (backend) {
                backend->NotifyAfterDatabaseRelease(
                    base::BindOnce(std::move(completion), true));
                return;
              }
            }
            std::move(completion).Run(closed);
          },
          base::Unretained(manager), path, std::move(shortcuts),
          std::move(callback)));
}
#endif
