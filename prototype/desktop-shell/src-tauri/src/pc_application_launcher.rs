//! Narrow platform-native launch adapters for entries in the verified application catalog.
//! This module accepts only a private native path produced by PcApplicationCatalog.
use std::path::Path;

#[cfg(target_os = "linux")]
fn require_desktop_app<T>(app: Option<T>) -> Result<T, String> {
    app.ok_or_else(|| "The Linux application launcher could not be loaded.".to_owned())
}

#[cfg(target_os = "linux")]
fn verify_desktop_filename(requested: &Path, actual: Option<&Path>) -> Result<(), String> {
    if actual == Some(requested) {
        Ok(())
    } else {
        Err("The Linux application launcher no longer matches the selected catalog entry.".to_owned())
    }
}

#[cfg(target_os = "linux")]
fn map_desktop_launch_result<E: std::fmt::Display>(result: Result<(), E>) -> Result<(), String> {
    result.map_err(|error| format!("The Linux application could not be launched: {error}"))
}

#[cfg(target_os = "linux")]
pub fn launch(path: &Path) -> Result<(), String> {
    use gio::prelude::AppInfoExt;
    let app = require_desktop_app(gio_unix::DesktopAppInfo::from_filename(path))?;
    verify_desktop_filename(path, app.filename().as_deref())?;
    map_desktop_launch_result(app.launch(&[], None::<&gio::AppLaunchContext>))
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
    // HINSTANCE is pointer-shaped in the windows crate; preserve its signed
    // ShellExecuteW return value so documented error values (<= 32) are handled.
    map_shell_execute_result(result.0 as isize)
}

#[cfg(target_os = "windows")]
fn map_shell_execute_result(code: isize) -> Result<(), String> {
    if code <= 32 {
        Err("Windows could not open the selected Start Menu shortcut.".to_owned())
    } else {
        Ok(())
    }
}

#[cfg(target_os = "macos")]
pub fn launch(path: &Path) -> Result<(), String> {
    use objc2::rc::autoreleasepool;
    use objc2_app_kit::NSWorkspace;
    use objc2_foundation::NSURL;

    let url = require_macos_file_url(NSURL::from_file_path(path))?;
    let opened = autoreleasepool(|_| NSWorkspace::sharedWorkspace().openURL(&url));
    map_workspace_open_result(opened)
}

#[cfg(target_os = "macos")]
fn require_macos_file_url<T>(url: Option<T>) -> Result<T, String> {
    url.ok_or_else(|| "The macOS application bundle path is not a valid file URL.".to_owned())
}

#[cfg(target_os = "macos")]
fn map_workspace_open_result(opened: bool) -> Result<(), String> {
    if opened {
        Ok(())
    } else {
        Err("macOS Launch Services could not open the selected application bundle.".to_owned())
    }
}

#[cfg(not(any(target_os = "linux", target_os = "windows", target_os = "macos")))]
pub fn launch(_path: &Path) -> Result<(), String> {
    Err("Application launching is not supported on this operating system.".to_owned())
}


#[cfg(all(test, target_os = "linux"))]
mod linux_adapter_tests {
    use super::*;
    use std::path::Path;

    #[test]
    fn rejects_missing_or_different_desktop_launcher_paths() {
        let selected = Path::new("/applications/example.desktop");
        assert!(require_desktop_app::<()>(None).unwrap_err().contains("could not be loaded"));
        assert!(verify_desktop_filename(selected, None).is_err());
        assert!(verify_desktop_filename(selected, Some(Path::new("/applications/other.desktop"))).is_err());
        assert!(verify_desktop_filename(selected, Some(selected)).is_ok());
    }

    #[test]
    fn reports_native_desktop_launch_errors_without_invoking_an_application() {
        assert!(map_desktop_launch_result::<&str>(Err("injected GIO failure"))
            .unwrap_err().contains("injected GIO failure"));
        assert!(map_desktop_launch_result::<&str>(Ok(())).is_ok());
    }
}

#[cfg(all(test, target_os = "windows"))]
mod windows_adapter_tests {
    use super::*;

    #[test]
    fn treats_all_shell_execute_error_codes_as_failures() {
        for code in [-1, 0, 2, 31, 32] {
            assert!(map_shell_execute_result(code).is_err(), "code {code} must fail");
        }
        assert!(map_shell_execute_result(33).is_ok());
    }
}

#[cfg(all(test, target_os = "macos"))]
mod macos_adapter_tests {
    use super::*;

    #[test]
    fn rejects_invalid_file_urls_without_calling_launch_services() {
        assert!(require_macos_file_url::<()>(None).unwrap_err().contains("valid file URL"));
        assert!(require_macos_file_url(Some(())).is_ok());
    }

    #[test]
    fn reports_launch_services_rejection_without_opening_an_application() {
        assert!(map_workspace_open_result(false).unwrap_err().contains("could not open"));
        assert!(map_workspace_open_result(true).is_ok());
    }
}
