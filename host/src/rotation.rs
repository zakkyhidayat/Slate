//! Rotating the virtual display: landscape, portrait, or following the tablet.
//!
//! The mode comes from `display_rotation` in the config. KDE/KWin is the only
//! backend that can rotate the virtual output here, through `kscreen-doctor`.
//! Other compositors keep the picture as it is.
//!
//! Only the 180 degree flip ("inverted") is offered. A quarter turn changes the
//! output's shape, but the EVDI virtual mode stays 2560x1600, so the desktop is
//! squeezed into it and the tablet shows it stretched. A flip keeps the shape.

use std::sync::OnceLock;
use tracing::{info, warn};

/// Set once at start from the config: "landscape", "inverted" or "auto".
static MODE: OnceLock<&'static str> = OnceLock::new();

/// Remember the configured mode. "portrait" from older configs means landscape,
/// since a quarter turn cannot be shown without stretching.
pub fn set_mode(mode: &str) {
    let m = match mode.trim().to_ascii_lowercase().as_str() {
        "inverted" => "inverted",
        "auto" => "auto",
        "portrait" => {
            warn!("display_rotation \"portrait\" is not supported (it stretches the picture); using landscape");
            "landscape"
        }
        _ => "landscape",
    };
    let _ = MODE.set(m);
}

pub fn mode() -> &'static str {
    MODE.get().copied().unwrap_or("landscape")
}

/// kscreen-doctor's rotation word for the clockwise angle the tablet reports.
/// Only the upside-down case changes the picture; quarter turns stay landscape.
pub fn kwin_word(degrees: u32) -> &'static str {
    match degrees % 360 {
        180 => "inverted",
        _ => "none",
    }
}

/// Rotate one virtual output with kscreen-doctor. Does nothing off KDE.
pub async fn apply(output: &str, word: &str) {
    if !crate::kwin::in_kde_session() {
        return;
    }
    let arg = format!("output.{}.rotation.{}", output, word);
    match tokio::process::Command::new("kscreen-doctor").arg(&arg).output().await {
        Ok(o) if o.status.success() => info!("Display {} rotation: {}", output, word),
        Ok(o) => warn!(
            "kscreen-doctor {} failed: {}",
            arg,
            String::from_utf8_lossy(&o.stderr).trim()
        ),
        Err(e) => warn!("kscreen-doctor error: {}", e),
    }
}

/// Called once the virtual output exists. Portrait turns it; landscape and
/// auto start in landscape, and auto turns when the tablet reports its turn.
pub async fn apply_configured() {
    let word = if mode() == "inverted" { "inverted" } else { "none" };
    if let Some(output) = active_virtual_output().await {
        apply(&output, word).await;
    }
}

/// The EVDI output that is enabled right now. The connector list has every
/// EVDI connector, but only the one the daemon turned on is the tablet's.
pub async fn active_virtual_output() -> Option<String> {
    let names: Vec<String> = crate::vdisplay::evdi_connectors()
        .into_iter()
        .map(|c| c.name)
        .collect();
    let out = tokio::process::Command::new("kscreen-doctor")
        .arg("-j")
        .output()
        .await
        .ok()?;
    let v: serde_json::Value = serde_json::from_slice(&out.stdout).ok()?;
    v.get("outputs")?
        .as_array()?
        .iter()
        .find_map(|o| {
            let name = o.get("name")?.as_str()?;
            let enabled = o.get("enabled").and_then(|e| e.as_bool()).unwrap_or(false);
            (enabled && names.iter().any(|n| n == name)).then(|| name.to_string())
        })
}

/// The tablet reported its orientation. Only auto mode follows it.
pub fn on_tablet_orientation(degrees: u32) {
    if mode() != "auto" {
        return;
    }
    let word = kwin_word(degrees);
    tokio::spawn(async move {
        if let Some(name) = active_virtual_output().await {
            apply(&name, word).await;
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_the_flip_changes_the_picture() {
        assert_eq!(kwin_word(0), "none");
        assert_eq!(kwin_word(90), "none");
        assert_eq!(kwin_word(180), "inverted");
        assert_eq!(kwin_word(270), "none");
        assert_eq!(kwin_word(540), "inverted");
    }
}
