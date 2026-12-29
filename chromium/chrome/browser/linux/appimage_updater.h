// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_LINUX_APPIMAGE_UPDATER_H_
#define CHROME_BROWSER_LINUX_APPIMAGE_UPDATER_H_

#include "base/files/file_path.h"

namespace helium {

// The AppImage this browser runs from, or an empty path.
base::FilePath GetAppImagePath();

// Keeps the AppImage up to date. Other packages are left to their package
// manager.
void StartAppImageUpdater();

}  // namespace helium

#endif  // CHROME_BROWSER_LINUX_APPIMAGE_UPDATER_H_
