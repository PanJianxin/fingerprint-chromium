// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef CHROME_BROWSER_PANDA_NATIVE_CONTROL_H_
#define CHROME_BROWSER_PANDA_NATIVE_CONTROL_H_

#include "build/build_config.h"
#if BUILDFLAG(IS_WIN)
#include <windows.h>
#include "base/win/scoped_handle.h"
#else
#include <sys/socket.h>
#include <unistd.h>
#include <errno.h>
#endif
#include <atomic>
#include <array>
#include <map>
#include <set>
#include "ui/base/base_window.h"
#include "base/command_line.h"
#include "base/files/scoped_file.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/process/process_handle.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "chrome/browser/browser_process.h"
#if BUILDFLAG(IS_MAC)
#include "chrome/browser/chrome_browser_application_mac.h"
#include "chrome/browser/download/download_core_service.h"
#endif
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_navigator.h"
#include "chrome/browser/ui/browser_navigator_params.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/panda_space_profile_lifecycle.h"
#include "chrome/browser/ui/views/frame/panda_space_ui.h"
#include "chrome/browser/ui/views/frame/panda_space_window_display.h"
#include "components/keep_alive_registry/keep_alive_types.h"
#include "components/keep_alive_registry/scoped_keep_alive.h"
#include "content/public/browser/panda_space_config.h"

namespace panda_native_control {
inline constexpr size_t kMaxMessageBytes = 1024 * 1024;

// The inherited private socket carries lifecycle/Agent metadata only. Readers
// and writers block exclusively on background sequences, never the UI thread.
#if BUILDFLAG(IS_WIN)
using ControlEndpoint = base::win::ScopedHandle;
#else
using ControlEndpoint = base::ScopedFD;
#endif
class Channel : public base::RefCountedThreadSafe<Channel> {
 public:
  explicit Channel(ControlEndpoint descriptor)
      : descriptor_(std::move(descriptor)), writer_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN})) {
#if !BUILDFLAG(IS_WIN)
    int yes = 1;
    setsockopt(descriptor_.get(), SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
    timeval timeout{2,0};
    setsockopt(descriptor_.get(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#endif
  }
  void Start(scoped_refptr<base::SingleThreadTaskRunner> ui,
             base::RepeatingCallback<void(std::string)> receive,
             base::OnceClosure disconnected) {
    base::ThreadPool::PostTask(FROM_HERE,
        {base::MayBlock(), base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
        base::BindOnce(&Channel::Read, base::RetainedRef(this), std::move(ui),
                       std::move(receive), std::move(disconnected)));
  }
  void Send(base::DictValue message) {
    auto json = base::WriteJson(message);
    if (!json || json->size() > kMaxMessageBytes) return;
    json->push_back('\n');
    writer_->PostTask(FROM_HERE, base::BindOnce(&Channel::Write,
        base::RetainedRef(this), std::move(*json)));
  }
  void Disconnect() {
    disconnected_ = true;
#if BUILDFLAG(IS_WIN)
    CancelIoEx(descriptor_.get(), nullptr);
#else
    shutdown(descriptor_.get(), SHUT_RDWR);
#endif
  }
 private:
  friend class base::RefCountedThreadSafe<Channel>;
  ~Channel() = default;
#if BUILDFLAG(IS_WIN)
  int Transfer(void* data, DWORD size, bool writing) {
    base::win::ScopedHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event.is_valid() || disconnected_) return -1;
    OVERLAPPED operation{};
    operation.hEvent = event.get();
    DWORD count = 0;
    const BOOL complete = writing
        ? WriteFile(descriptor_.get(), data, size, &count, &operation)
        : ReadFile(descriptor_.get(), data, size, &count, &operation);
    if (!complete && GetLastError() != ERROR_IO_PENDING) return -1;
    if (disconnected_ || (!complete && WaitForSingleObject(event.get(),
        writing ? 2000 : INFINITE) != WAIT_OBJECT_0)) {
      CancelIoEx(descriptor_.get(), &operation);
      GetOverlappedResult(descriptor_.get(), &operation, &count, TRUE);
      return -1;
    }
    return GetOverlappedResult(descriptor_.get(), &operation, &count, TRUE)
        ? static_cast<int>(count) : -1;
  }
#endif
  void Write(std::string data) {
    size_t offset = 0;
    while (offset < data.size()) {
#if BUILDFLAG(IS_WIN)
      const auto count = Transfer(data.data()+offset,
                                  static_cast<DWORD>(data.size()-offset), true);
#else
      const auto count = send(descriptor_.get(), data.data()+offset,
                              data.size()-offset, 0);
      if (count < 0 && errno == EINTR) continue;
#endif
      if (count <= 0) { Disconnect(); return; }
      offset += count;
    }
  }
  void Read(scoped_refptr<base::SingleThreadTaskRunner> ui,
            base::RepeatingCallback<void(std::string)> receive,
            base::OnceClosure disconnected) {
    std::array<char,16384> bytes;
    std::string pending;
    while (true) {
#if BUILDFLAG(IS_WIN)
      const auto count = Transfer(bytes.data(), static_cast<DWORD>(bytes.size()), false);
#else
      const auto count = recv(descriptor_.get(),bytes.data(),bytes.size(),0);
      if (count < 0 && errno == EINTR) continue;
#endif
      if (count <= 0) break;
      pending.append(bytes.data(),count);
      size_t newline;
      while ((newline=pending.find('\n')) != std::string::npos) {
        if (newline > kMaxMessageBytes) { Disconnect(); return; }
        auto line=pending.substr(0,newline);
        pending.erase(0,newline+1);
        ui->PostTask(FROM_HERE,base::BindOnce(receive,std::move(line)));
      }
      if (pending.size() > kMaxMessageBytes) { Disconnect(); break; }
    }
    ui->PostTask(FROM_HERE,std::move(disconnected));
  }
  ControlEndpoint descriptor_;
  std::atomic<bool> disconnected_{false};
  scoped_refptr<base::SequencedTaskRunner> writer_;
};

// Go may attach only after the initial blank renderer has committed. Attaching
// during OpenEmptyWindow's first navigation can bind the same renderer agent
// twice, crashing it before Page.enable receives a response.
class InitialDocumentReady : public content::WebContentsObserver {
 public:
  InitialDocumentReady(content::WebContents* contents,
                       base::OnceCallback<void(bool)> callback)
      : content::WebContentsObserver(contents), callback_(std::move(callback)) {
    timeout_.Start(FROM_HERE, base::Seconds(10), base::BindOnce(
        &InitialDocumentReady::Finish, weak_.GetWeakPtr(), false));
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
        base::BindOnce(&InitialDocumentReady::Check, weak_.GetWeakPtr()));
  }
  void DidStopLoading() override { Check(); }
  void WebContentsDestroyed() override { Finish(false); }
 private:
  void Check() {
    auto* contents = web_contents();
    if (contents && !contents->IsLoading() &&
        contents->GetPrimaryMainFrame()->IsRenderFrameLive()) Finish(true);
  }
  void Finish(bool ready) {
    Observe(nullptr);
    auto callback = std::move(callback_);
    delete this;
    std::move(callback).Run(ready);
  }
  base::OnceCallback<void(bool)> callback_;
  base::OneShotTimer timeout_;
  base::WeakPtrFactory<InitialDocumentReady> weak_{this};
};

class Controller : public BrowserCollectionObserver {
 public:
  explicit Controller(ControlEndpoint descriptor)
      : keep_alive_(std::make_unique<ScopedKeepAlive>(
          KeepAliveOrigin::BROWSER, KeepAliveRestartOption::DISABLED)),
        channel_(base::MakeRefCounted<Channel>(std::move(descriptor))) {
#if BUILDFLAG(IS_MAC)
    // Keep the descriptor and the host alive, but let the socket buffer early
    // requests. Neither profile work nor shutdown (including EOF) may run
    // inside AppKit's launch loop, where a quit can stop just the inner loop.
    chrome_browser_application_mac::PostAfterSpaceLaunch(
        base::BindOnce(&Controller::Start, weak_.GetWeakPtr()));
#else
    Start();
#endif
  }

 private:
  void Start() {
    observation_.Observe(GlobalBrowserCollection::GetInstance());
    PandaSetSpaceActionHandler(base::BindRepeating(&Controller::Event,
                                                  weak_.GetWeakPtr()));
    Event("hostReady",base::DictValue().Set("protocolVersion",1));
    channel_->Start(base::SingleThreadTaskRunner::GetCurrentDefault(),
        base::BindRepeating(&Controller::Receive,weak_.GetWeakPtr()),
        base::BindOnce(&Controller::Shutdown,weak_.GetWeakPtr()));
  }

  void OnBrowserClosed(BrowserWindowInterface* browser) override {
    const auto& config=content::panda::GetSpaceConfig(browser->GetProfile()->GetPath());
    if (!config.enabled || stopping_) return;
    ScheduleRetirement(config.instance_id);
  }
  BrowserWindowInterface* FindBrowser(const std::string& id) {
    BrowserWindowInterface* found=nullptr;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          const auto& config=content::panda::GetSpaceConfig(browser->GetProfile()->GetPath());
          if (config.enabled && config.instance_id == id) {
            if (browser->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
              found=browser; return false;
            }
            if (!found) found=browser;
          }
          return true;
        });
    return found;
  }
  BrowserWindowInterface* EnsureHomeBrowser(Profile* profile) {
    if (!profile || !g_browser_process->profile_manager() ||
        profile->GetPath() != g_browser_process->profile_manager()
                                  ->user_data_dir().AppendASCII("Default"))
      return nullptr;
    BrowserWindowInterface* home=nullptr;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (browser->GetProfile() == profile &&
              browser->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
            home=browser; return false;
          }
          return true;
        });
    if (!home) home=chrome::OpenEmptyWindow(profile,false);
    // Mount the unproxied host's overview before returning to the event loop.
    // The display manager may present the first home host inactive; managed
    // instance creation never selects a different environment.
    if (home) PandaShowSpaceOverview(home);
    return home;
  }
  void PresentOverview(base::Value request_id,BrowserWindowInterface* browser) {
    if (!browser) { Error(std::move(request_id),"hostWindowUnavailable"); return; }
    PandaShowSpaceOverview(browser);
    if (!PandaSelectSpaceBrowser(browser)) {
      Error(std::move(request_id),"windowSelectionFailed"); return;
    }
    Reply(std::move(request_id),base::DictValue());
  }
  void HomeLoadedForOverview(base::Value request_id,Profile* profile) {
    if (stopping_) return;
    PresentOverview(std::move(request_id),EnsureHomeBrowser(profile));
  }
  void ShowOverview(base::Value request_id) {
    if (auto* selected=PandaGetSelectedSpaceBrowser()) {
      PresentOverview(std::move(request_id),selected); return;
    }
    auto* manager=g_browser_process->profile_manager();
    if (!manager) { Error(std::move(request_id),"hostWindowUnavailable"); return; }
    const auto home_path=manager->user_data_dir().AppendASCII("Default");
    if (auto* home=manager->GetProfileByPath(home_path)) {
      PresentOverview(std::move(request_id),EnsureHomeBrowser(home)); return;
    }
    manager->CreateProfileAsync(home_path,base::BindOnce(
        &Controller::HomeLoadedForOverview,weak_.GetWeakPtr(),
        std::move(request_id)));
  }
  std::vector<BrowserWindowInterface*> FindBrowsers(const std::string& id) {
    std::vector<BrowserWindowInterface*> result;
    GlobalBrowserCollection::GetInstance()->ForEach([&](BrowserWindowInterface* browser) {
      const auto& config=content::panda::GetSpaceConfig(browser->GetProfile()->GetPath());
      if (config.enabled && config.instance_id == id) result.push_back(browser);
      return true;
    });
    return result;
  }
  void Reply(base::Value id,base::DictValue result) {
    channel_->Send(base::DictValue().Set("id",std::move(id)).Set("result",std::move(result)));
  }
  void Error(base::Value id,const std::string& code) {
    channel_->Send(base::DictValue().Set("id",std::move(id)).Set("error",
        base::DictValue().Set("code",code)));
  }
  void Event(std::string event,base::DictValue params) {
    if (!stopping_) channel_->Send(base::DictValue().Set("event",std::move(event))
                                    .Set("params",std::move(params)));
  }
  void Receive(std::string text) {
    if (stopping_ || shutdown_requested_) return;
    auto request=base::JSONReader::ReadDict(text,base::JSON_PARSE_RFC);
    if (!request) { Shutdown(); return; }
    auto* id=request->Find("id");
    const auto* method=request->FindString("method");
    const auto* params=request->FindDict("params");
    base::DictValue empty;
    if (!params) params=&empty;
    if (!id || !method) { Shutdown(); return; }
    if (*method == "openInstance") { Open(id->Clone(),*params); return; }
    if (*method == "shutdown") {
      shutdown_requested_ = true;
      Reply(id->Clone(),base::DictValue());
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,base::BindOnce(&Controller::Shutdown,weak_.GetWeakPtr()),
          base::Milliseconds(30));
      return;
    }
    if (*method == "showOverview") {
      ShowOverview(id->Clone()); return;
    }
    const auto* instance_id=params->FindString("instanceId");
    if (!instance_id) { Error(id->Clone(),"instanceRequired"); return; }
    if (*method == "closeInstance") {
      if (!instances_.contains(*instance_id)) {
        Reply(id->Clone(),base::DictValue()); return;
      }
      close_requests_[*instance_id].push_back(id->Clone());
      if (opening_.contains(*instance_id)) { cancelled_.insert(*instance_id); return; }
      const auto windows=FindBrowsers(*instance_id);
      for (auto* browser:windows) chrome::CloseWindow(browser);
      ScheduleRetirement(*instance_id);
      return;
    }
    auto* browser=FindBrowser(*instance_id);
    if (!browser) { Error(id->Clone(),"instanceNotRunning"); return; }
    if (*method == "setInstanceMetadata") {
      auto entry = content::panda::SpaceConfigs().find(browser->GetProfile()->GetPath());
      if (entry != content::panda::SpaceConfigs().end()) {
        if (const auto* ip = params->FindString("exitIp")) entry->second.exit_ip = ip->substr(0,64);
        if (const auto* name = params->FindString("templateName")) entry->second.template_name = name->substr(0,160);
      }
      for (auto* window : FindBrowsers(*instance_id)) PandaRefreshSpaceIdentity(window);
      Reply(id->Clone(),base::DictValue()); return;
    }
    if (*method == "focusInstance") {
      if (!PandaSelectSpaceBrowser(browser)) {
        Error(id->Clone(),"windowSelectionFailed"); return;
      }
      Reply(id->Clone(),base::DictValue()); return;
    }
    if (*method == "setAgentState") {
      const auto coordinate = [&](const char* key) {
        const auto* value = params->Find(key);
        return value && value->is_int() ? value->GetInt() :
            value && value->is_double() ? static_cast<int>(value->GetDouble()) : -1;
      };
      for (auto* window : FindBrowsers(*instance_id))
        PandaSetSpaceAgentState(window,params->FindBool("active").value_or(false),
            params->FindString("action")?*params->FindString("action"):"",
            coordinate("x"),coordinate("y"));
      Reply(id->Clone(),base::DictValue()); return;
    }
    Error(id->Clone(),"unknownMethod");
  }
  void Open(base::Value request_id,const base::DictValue& params) {
    const auto* instance_id=params.FindString("instanceId");
    const auto* profile_path=params.FindString("profilePath");
    if (!instance_id || !profile_path || instance_id->empty()) {
      Error(std::move(request_id),"invalidInstance"); return;
    }
    if (auto* browser=FindBrowser(*instance_id)) {
      const auto& config=content::panda::GetSpaceConfig(browser->GetProfile()->GetPath());
      Reply(std::move(request_id),base::DictValue().Set("instanceId",*instance_id)
          .Set("debugPort",config.debug_port).Set("pid",static_cast<int>(base::GetCurrentProcId())));
      return;
    }
    if (opening_.contains(*instance_id) || instances_.contains(*instance_id)) {
      Error(std::move(request_id),"instanceClosing"); return;
    }
    auto* manager=g_browser_process->profile_manager();
    const base::FilePath path = base::FilePath::FromUTF8Unsafe(*profile_path);
    if (!manager || path.ReferencesParent() ||
        path.DirName() != manager->user_data_dir() ||
        !path.BaseName().AsUTF8Unsafe().starts_with("Panda-")) {
      Error(std::move(request_id),"invalidProfilePath"); return;
    }
    opening_.insert(*instance_id);
    instances_[*instance_id]=path;
    manager->CreateProfileAsync(path,base::BindOnce(&Controller::Opened,
        weak_.GetWeakPtr(),std::move(request_id),*instance_id,params.Clone()));
  }
  void Opened(base::Value request_id,std::string id,base::DictValue params,
               Profile* profile) {
    opening_.erase(id);
    if (!profile) {
      instances_.erase(id); cancelled_.erase(id);
      auto requests = close_requests_.extract(id);
      if (!requests.empty()) for (auto& request : requests.mapped()) Reply(std::move(request),base::DictValue());
      Error(std::move(request_id),"profileLoadFailed"); return;
    }
    if (cancelled_.erase(id)) {
      Error(std::move(request_id),"openCancelled"); ScheduleRetirement(id); return;
    }
    const auto& config=content::panda::GetSpaceConfig(profile->GetPath());
    if (!config.enabled || config.instance_id != id || config.debug_port <= 0) {
      Error(std::move(request_id),"profileConfigurationMismatch"); ScheduleRetirement(id); return;
    }
    // Retain the home host for the display manager's last-instance fallback.
    // Its first presentation may be inactive; managed instances stay hidden.
    auto* manager=g_browser_process->profile_manager();
    const auto home_path=manager->user_data_dir().AppendASCII("Default");
    auto* home=manager->GetProfileByPath(home_path);
    if (!home) {
      // Keep ownership pending while Default loads. A concurrent close must
      // cancel opening, not unload the managed Profile under this callback.
      opening_.insert(id);
      manager->CreateProfileAsync(home_path,base::BindOnce(
          &Controller::HomeLoadedForInstance,weak_.GetWeakPtr(),
          std::move(request_id),std::move(id),std::move(params)));
      return;
    }
    if (!EnsureHomeBrowser(home)) {
      Error(std::move(request_id),"hostWindowUnavailable");
      ScheduleRetirement(id); return;
    }
    OpenInstanceBrowser(std::move(request_id),std::move(id),
                        std::move(params),profile);
  }
  void HomeLoadedForInstance(base::Value request_id,std::string id,
                             base::DictValue params,Profile* home) {
    if (stopping_) return;
    opening_.erase(id);
    if (cancelled_.erase(id)) {
      Error(std::move(request_id),"openCancelled"); ScheduleRetirement(id); return;
    }
    auto* manager=g_browser_process->profile_manager();
    auto item=instances_.find(id);
    auto* profile=manager && item != instances_.end()
        ? manager->GetProfileByPath(item->second) : nullptr;
    if (!profile || !EnsureHomeBrowser(home)) {
      Error(std::move(request_id),"hostWindowUnavailable");
      ScheduleRetirement(id); return;
    }
    OpenInstanceBrowser(std::move(request_id),std::move(id),
                        std::move(params),profile);
  }
  void OpenInstanceBrowser(base::Value request_id,std::string id,
                           base::DictValue params,Profile* profile) {
    const auto& config=content::panda::GetSpaceConfig(profile->GetPath());
    auto* browser=chrome::OpenEmptyWindow(profile,false);
    if (!browser) { Error(std::move(request_id),"windowCreationFailed"); ScheduleRetirement(id); return; }
    instances_[id]=profile->GetPath();
    if (const auto* urls=params.FindList("startupUrls")) {
      bool first=true;
      for (const auto& value:*urls) {
        if (!value.is_string()) continue;
        GURL url(value.GetString());
        if (!url.is_valid()) continue;
        if (first && url == GURL("about:blank") &&
            browser->GetTabStripModel()->GetActiveWebContents() &&
            browser->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL() == url) {
          first=false;
          continue;
        }
        NavigateParams navigation(browser,url,ui::PAGE_TRANSITION_TYPED);
        navigation.disposition=first?WindowOpenDisposition::CURRENT_TAB:
            WindowOpenDisposition::NEW_BACKGROUND_TAB;
        navigation.window_action=NavigateParams::WindowAction::kNoAction;
        Navigate(&navigation); first=false;
      }
    }
    new InitialDocumentReady(browser->GetTabStripModel()->GetActiveWebContents(),
        base::BindOnce(&Controller::InitialDocumentLoaded, weak_.GetWeakPtr(),
                       std::move(request_id), std::move(id), config.debug_port));
  }
  void InitialDocumentLoaded(base::Value request_id, std::string id,
                             int debug_port, bool ready) {
    if (stopping_) return;
    if (!ready || !FindBrowser(id)) {
      Error(std::move(request_id), "initialDocumentNotReady");
      return;
    }
    Reply(std::move(request_id),base::DictValue().Set("instanceId",id)
        .Set("debugPort",debug_port).Set("pid",static_cast<int>(base::GetCurrentProcId())));
  }
  void ScheduleRetirement(std::string id, int attempt = 0,
                          base::TimeDelta delay = base::TimeDelta()) {
    // CreateProfileAsync's callback runs inside ProfileImpl::DoFinalInit.
    // Even a nested UI loop must not unload a Profile still on that stack.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostNonNestableDelayedTask(
        FROM_HERE,
        base::BindOnce(&Controller::RetireIfClosed, weak_.GetWeakPtr(),
                       std::move(id), attempt),
        delay);
  }
  void RetireIfClosed(std::string id,int attempt) {
    if (stopping_ || opening_.contains(id) || !instances_.contains(id) ||
        retiring_.contains(id)) return;
    if (FindBrowser(id)) return;
    retiring_.insert(id);
    PandaCloseManagedProfile(instances_.at(id),base::BindOnce(
        &Controller::Retired,weak_.GetWeakPtr(),id,attempt));
  }
  void Retired(std::string id,int attempt,bool closed) {
    retiring_.erase(id);
    if (!closed && attempt < 100) {
      ScheduleRetirement(id, attempt + 1, base::Milliseconds(100));
      return;
    }
    if (closed) {
      instances_.erase(id);
      content::panda::ActiveAgentInstances().erase(id);
      // Queue the close event before its reply on the same writer sequence.
      // The manager must retire this generation before a same-ID reopen.
      Event("instanceClosed",base::DictValue().Set("instanceId",id));
    }
    auto requests=close_requests_.extract(id);
    if (!requests.empty()) for (auto& request:requests.mapped()) {
      if (closed) Reply(std::move(request),base::DictValue());
      else Error(std::move(request),"profileStillInUse");
    }

  }
  void Shutdown() {
    if (stopping_) return;
    stopping_=true;
    PandaSetSpaceActionHandler({});
    channel_->Disconnect();
    observation_.Reset();
#if BUILDFLAG(IS_MAC)
    // AppController asks synchronously about blocking downloads even in a
    // silent quit. The private channel is already closed, so no controller can
    // answer that modal. Only the explicit whole-host shutdown requests this.
    if (shutdown_requested_ && g_browser_process &&
        g_browser_process->profile_manager()) {
      DownloadCoreService::CancelAllDownloads(
          DownloadCoreService::CancelDownloadsTrigger::kShutdown);
    }
#endif
    keep_alive_.reset();
    chrome::ExitIgnoreUnloadHandlers();
  }
  bool shutdown_requested_ = false;
  bool stopping_=false;
  std::unique_ptr<ScopedKeepAlive> keep_alive_;
  scoped_refptr<Channel> channel_;
  std::map<std::string,base::FilePath> instances_;
  std::set<std::string> opening_,retiring_,cancelled_;
  std::map<std::string,std::vector<base::Value>> close_requests_;
  base::ScopedObservation<GlobalBrowserCollection,BrowserCollectionObserver>
      observation_{this};
  base::WeakPtrFactory<Controller> weak_{this};
};

inline void Initialize() {
  const auto* command=base::CommandLine::ForCurrentProcess();
  if (!command->HasSwitch("panda-native-space")) return;
#if BUILDFLAG(IS_WIN)
  const auto pipe = command->GetSwitchValueNative("panda-control-pipe");
  if (!pipe.starts_with(LR"(\\.\pipe\PandaBrowser-native-)")) return;
  ControlEndpoint endpoint(CreateFileW(pipe.c_str(), GENERIC_READ | GENERIC_WRITE,
      0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr));
  if (!endpoint.is_valid()) return;
#else
  int fd=0;
  if (!base::StringToInt(command->GetSwitchValueASCII("panda-control-fd"),&fd) || fd<3)
    return;
  ControlEndpoint endpoint(fd);
#endif
  static base::NoDestructor<std::unique_ptr<Controller>> controller;
  if (!*controller) *controller=std::make_unique<Controller>(std::move(endpoint));
}
}  // namespace panda_native_control
#endif
