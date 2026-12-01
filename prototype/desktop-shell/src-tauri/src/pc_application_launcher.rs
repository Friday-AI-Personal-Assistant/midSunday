//! Narrow platform-native launch adapters for entries in the verified application catalog.
//! This module accepts only a private native path produced by PcApplicationCatalog.
use std::path::Path;

#[cfg(target_os = "linux")]
pub fn launch(path: &Path) -> Result<(), String> {
    use gio::prelude::AppInfoExtManual;
    let app = gio_unix::DesktopAppInfo::from_filename(path)
        .ok_or_else(|| "The Linux application launcher could not be loaded.".to_owned())?;
    if app.filename().as_deref() != Some(path) {
        return Err("The Linux application launcher no longer matches the selected catalog entry.".to_owned());
    }
    app.launch(&[], None::<&gio::AppLaunchContext>)
        .map_err(|error| format!("The Linux application could not be launched: {error}"))
}

#[cfg(target_os = "windows")]
pub fn launch(path: &Path) -> Result<(), String> {
    use std::os::windows::ffi::OsStrExt;
    use windows::core::PCWSTR;
    use windows::Win32::UI::Shell::ShellExecuteW;
    use windows::Win32::UI::WindowsAndMessaging::SW_SHOWNORMAL;

    let wide_path: Vec<u16> = path.as_os_str().encode_wide().chain(std::iter::once(0)).collect();
    let verb: Vec<u16> = "open".encode_utf16().chain(std::iter::once(0)).collect();
    // Delegate the exact discovered .lnk file to Windows Shell; supply no parameters or directory.
    let result = unsafe {
        ShellExecuteW(
            None,
            PCWSTR::from_raw(verb.as_ptr()),
            PCWSTR::from_raw(wide_path.as_ptr()),
            PCWSTR::null(),
            PCWSTR::null(),
            SW_SHOWNORMAL,
        )
    };
    if result.0 as usize <= 32 {
        return Err("Windows could not open the selected Start Menu shortcut.".to_owned());
    }
    Ok(())
}

#[cfg(target_os = "macos")]
pub fn launch(path: &Path) -> Result<(), String> {
    use objc2::rc::autoreleasepool;
    use objc2_app_kit::NSWorkspace;
    use objc2_foundation::NSURL;

    let url = NSURL::from_file_path(path)
        .ok_or_else(|| "The macOS application bundle path is not a valid file URL.".to_owned())?;
    let opened = autoreleasepool(|_| NSWorkspace::sharedWorkspace().openURL(&url));
    if !opened {
        return Err("macOS Launch Services could not open the selected application bundle.".to_owned());
    }
    Ok(())
}

#[cfg(not(any(target_os = "linux", target_os = "windows", target_os = "macos")))]
pub fn launch(_path: &Path) -> Result<(), String> {
    Err("Application launching is not supported on this operating system.".to_owned())
}
