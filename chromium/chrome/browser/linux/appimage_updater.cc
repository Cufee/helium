// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/linux/appimage_updater.h"

#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/base_paths.h"
#include "base/callback_list.h"
#include "base/containers/span.h"
#include "base/environment.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/files/memory_mapped_file.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "base/version.h"
#include "base/version_info/version_info.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/net/system_network_context_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/webui/help/version_updater.h"
#include "chrome/browser/upgrade_detector/build_state.h"
#include "components/helium_services/helium_services_helpers.h"
#include "crypto/hash.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/boringssl/src/include/openssl/curve25519.h"
#include "url/gurl.h"

namespace helium {

namespace {

constexpr base::TimeDelta kCheckInterval = base::Hours(1);
constexpr size_t kMaxFeedSize = 64 * 1024;
constexpr int64_t kMaxAppImageSize = int64_t{512} * 1024 * 1024;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("helium_appimage_update", R"(
        semantics {
          sender: "Helium AppImage updater"
          description:
            "Looks for a newer Helium AppImage and downloads it."
          trigger:
            "Every hour while Helium runs from an AppImage, and when the "
            "About page is opened."
          data: "None."
          destination: OTHER
          destination_other: "The server that hosts Helium releases."
        }
        policy {
          cookies_allowed: NO
          setting:
            "Can be disabled in Settings > Privacy and security > "
            "Helium services."
          policy_exception_justification: "Not implemented."
        })");

const PrefService* GetUpdatePrefs() {
  for (Profile* profile :
       g_browser_process->profile_manager()->GetLoadedProfiles()) {
    if (ShouldAccessUpdateService(*profile->GetPrefs())) {
      return profile->GetPrefs();
    }
  }
  return nullptr;
}

// The signature covers the version too, so that an old release can't be offered
// as a newer one.
bool IsSignatureValid(const base::FilePath& path,
                      const std::string& version,
                      const std::string& signature_b64) {
  const std::optional<std::vector<uint8_t>> signature =
      base::Base64Decode(signature_b64);
  const std::optional<std::vector<uint8_t>> key =
      base::Base64Decode(HELIUM_UPDATE_ED_KEY);
  base::MemoryMappedFile file;
  if (!signature || signature->size() != ED25519_SIGNATURE_LEN || !key ||
      key->size() != ED25519_PUBLIC_KEY_LEN || !file.Initialize(path)) {
    return false;
  }
  const std::string message = base::StrCat(
      {version, " ", base::HexEncodeLower(crypto::hash::Sha256(file.bytes()))});
  return ED25519_verify(base::as_byte_span(message).data(), message.size(),
                        signature->data(), key->data());
}

// The running browser keeps using the old file, which stays mounted.
bool InstallAppImage(const base::FilePath& download,
                     const base::FilePath& appimage,
                     const std::string& version,
                     const std::string& signature) {
  base::FilePath staged;
  int mode;
  const bool installed =
      base::CreateTemporaryFileInDir(appimage.DirName(), &staged) &&
      base::CopyFile(download, staged) &&
      IsSignatureValid(staged, version, signature) &&
      base::File(staged, base::File::FLAG_OPEN | base::File::FLAG_WRITE)
          .Flush() &&
      base::GetPosixFilePermissions(appimage, &mode) &&
      base::SetPosixFilePermissions(staged, mode) &&
      base::ReplaceFile(staged, appimage, nullptr);
  base::DeleteFile(download);
  if (!installed && !staged.empty()) {
    base::DeleteFile(staged);
  }
  return installed;
}

class AppImageUpdater {
 public:
  using StatusCallbackList =
      base::RepeatingCallbackList<void(VersionUpdater::Status,
                                       int progress,
                                       const std::u16string& message)>;

  static AppImageUpdater& Get() {
    static base::NoDestructor<AppImageUpdater> instance;
    return *instance;
  }

  void Start() {
    if (appimage_.empty() || timer_.IsRunning()) {
      return;
    }
    timer_.Start(FROM_HERE, kCheckInterval, this,
                 &AppImageUpdater::CheckForUpdate);
    CheckForUpdate();
  }

  void CheckForUpdate() {
    // Report again, for an About page that was just opened.
    if (loader_ || status_ == VersionUpdater::UPDATING ||
        status_ == VersionUpdater::NEARLY_UPDATED) {
      SetStatus(status_, progress_, message_);
      return;
    }

    const PrefService* prefs = appimage_.empty() ? nullptr : GetUpdatePrefs();
    if (!prefs) {
      SetStatus(VersionUpdater::DISABLED);
      return;
    }

    SetStatus(VersionUpdater::CHECKING);
    CreateLoader(GetBrowserUpdateURL(*prefs));
    loader_->DownloadToString(
        GetURLLoaderFactory(),
        base::BindOnce(&AppImageUpdater::OnFeed, base::Unretained(this)),
        kMaxFeedSize);
  }

  base::CallbackListSubscription AddStatusCallback(
      StatusCallbackList::CallbackType callback) {
    return status_callbacks_.Add(std::move(callback));
  }

 private:
  friend class base::NoDestructor<AppImageUpdater>;

  AppImageUpdater() : appimage_(GetAppImagePath()) {}

  static network::mojom::URLLoaderFactory* GetURLLoaderFactory() {
    return g_browser_process->system_network_context_manager()
        ->GetURLLoaderFactory();
  }

  void CreateLoader(const GURL& url) {
    auto request = std::make_unique<network::ResourceRequest>();
    request->url = url;
    request->load_flags = net::LOAD_DISABLE_CACHE;
    request->credentials_mode = network::mojom::CredentialsMode::kOmit;
    loader_ = network::SimpleURLLoader::Create(std::move(request),
                                               kTrafficAnnotation);
  }

  void OnFeed(std::optional<std::string> body) {
    loader_.reset();
    const std::optional<base::DictValue> feed =
        body ? base::JSONReader::ReadDict(*body, base::JSON_PARSE_RFC)
             : std::nullopt;
    const std::string* version = feed ? feed->FindString("version") : nullptr;
    const std::string* url = feed ? feed->FindString("url") : nullptr;
    const std::string* signature =
        feed ? feed->FindString("signature") : nullptr;
    if (!version || !url || !signature || !base::Version(*version).IsValid()) {
      Fail(u"Helium couldn't check for updates.");
      return;
    }

    if (base::Version(*version) <=
        base::Version(version_info::GetHeliumVersionNumber())) {
      SetStatus(VersionUpdater::UPDATED);
      return;
    }

    if (access(appimage_.DirName().value().c_str(), W_OK) != 0) {
      timer_.Stop();
      Fail(u"Helium can't replace its AppImage file.");
      return;
    }

    SetStatus(VersionUpdater::UPDATING);
    CreateLoader(GURL(*url));
    loader_->SetOnDownloadProgressCallback(base::BindRepeating(
        &AppImageUpdater::OnProgress, base::Unretained(this)));
    loader_->DownloadToTempFile(
        GetURLLoaderFactory(),
        base::BindOnce(&AppImageUpdater::OnDownloaded, base::Unretained(this),
                       *version, *signature),
        kMaxAppImageSize);
  }

  void OnProgress(uint64_t received) {
    const int64_t total = loader_->ResponseInfo()->content_length;
    if (total > 0) {
      SetStatus(VersionUpdater::UPDATING, static_cast<int>(std::min<int64_t>(
                                              received * 100 / total, 100)));
    }
  }

  void OnDownloaded(const std::string& version,
                    const std::string& signature,
                    base::FilePath path) {
    loader_.reset();
    if (path.empty()) {
      Fail(u"Helium couldn't download the update.");
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&InstallAppImage, path, appimage_, version, signature),
        base::BindOnce(&AppImageUpdater::OnInstalled, base::Unretained(this),
                       version));
  }

  void OnInstalled(const std::string& version, bool installed) {
    // Trying again would only repeat the whole download.
    timer_.Stop();
    if (!installed) {
      Fail(u"Helium couldn't verify or save the update.");
      return;
    }
    SetStatus(VersionUpdater::NEARLY_UPDATED);
    g_browser_process->GetBuildState()->SetUpdate(
        BuildState::UpdateType::kNormalUpdate, base::Version(version),
        std::nullopt);
  }

  void Fail(const std::u16string& message) {
    LOG(ERROR) << message;
    SetStatus(VersionUpdater::FAILED, 0, message);
  }

  void SetStatus(VersionUpdater::Status status,
                 int progress = 0,
                 const std::u16string& message = {}) {
    status_ = status;
    progress_ = progress;
    message_ = message;
    status_callbacks_.Notify(status_, progress_, message_);
  }

  const base::FilePath appimage_;
  base::RepeatingTimer timer_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  VersionUpdater::Status status_ = VersionUpdater::DISABLED;
  int progress_ = 0;
  std::u16string message_;
  StatusCallbackList status_callbacks_;
};

class VersionUpdaterAppImage : public VersionUpdater {
 public:
  void CheckForUpdate(StatusCallback status_callback,
                      PromoteCallback promote_callback) override {
    subscription_ =
        AppImageUpdater::Get().AddStatusCallback(base::BindRepeating(
            [](const StatusCallback& callback, Status status, int progress,
               const std::u16string& message) {
              callback.Run(status, progress, /*rollback=*/false,
                           /*powerwash=*/false, /*version=*/std::string(),
                           /*update_size=*/0, message);
            },
            std::move(status_callback)));
    AppImageUpdater::Get().CheckForUpdate();
  }

 private:
  base::CallbackListSubscription subscription_;
};

}  // namespace

base::FilePath GetAppImagePath() {
  // Another AppImage may have started this browser, with its own environment.
  const std::unique_ptr<base::Environment> env = base::Environment::Create();
  char mount[PATH_MAX];
  base::FilePath exe;
  if (!realpath(env->GetVar("APPDIR").value_or("").c_str(), mount) ||
      !base::PathService::Get(base::FILE_EXE, &exe) ||
      !base::FilePath(mount).IsParent(exe)) {
    return base::FilePath();
  }
  return base::FilePath(env->GetVar("APPIMAGE").value_or(std::string()));
}

void StartAppImageUpdater() {
  AppImageUpdater::Get().Start();
}

}  // namespace helium

std::unique_ptr<VersionUpdater> VersionUpdater::Create(
    content::WebContents* web_contents) {
  return std::make_unique<helium::VersionUpdaterAppImage>();
}
