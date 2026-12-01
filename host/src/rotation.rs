//! Rotating the virtual display: landscape, portrait, or following the tablet.
//!
//! Rotation belongs to each tablet's session, not to the process: the choice
//! and the tablet's last turn travel in `EncoderSettings` (see `capture.rs`),
//! and a session builds its virtual display at `display_size()`. Portrait is
//! made by giving the display a portrait size, so the desktop is upright and
//! nothing is stretched. The compositor's output is never rotated, so the
//! picture keeps its shape.

use tracing::{info, warn};

/// The choice as the tablet and the config spell it. "inverted" is no longer
/// offered, so it means landscape; anything unknown means landscape too.
pub fn normalize_mode(mode: &str) -> &'static str {
    match mode.trim().to_ascii_lowercase().as_str() {
        "auto" => "auto",
        "portrait" => "portrait",
        "inverted" => {
            warn!("display_rotation \"inverted\" is no longer supported; using landscape");
            "landscape"
        }
        _ => "landscape",
    }
}

/// Whether the virtual display should be upright for this choice and this
/// tablet turn: portrait always, auto only when the tablet is on its side.
pub fn wants_portrait_in(mode: &str, degrees: u32) -> bool {
    match mode {
        "portrait" => true,
        "auto" => matches!(degrees % 360, 90 | 270),
        _ => false,
    }
}

/// The size the virtual display is built at. Portrait puts the short side first;
/// landscape keeps the size as it was given.
pub fn oriented_size(width: u32, height: u32, portrait: bool) -> (u32, u32) {
    if portrait {
        (width.min(height), width.max(height))
    } else {
        (width, height)
    }
}

/// Put the EVDI output back to no turn. The output is never turned now, but a
/// daemon that ran an older build may have left one behind. Does nothing off KDE.
pub async fn reset_output_turn() {
    if let Some(output) = active_virtual_output().await {
        apply(&output, "none").await;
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn unknown_and_retired_words_mean_landscape() {
        assert_eq!(normalize_mode("Auto"), "auto");
        assert_eq!(normalize_mode(" portrait "), "portrait");
        assert_eq!(normalize_mode("inverted"), "landscape");
        assert_eq!(normalize_mode("sideways"), "landscape");
    }

    #[test]
    fn auto_turns_the_display_when_the_tablet_is_on_its_side() {
        assert!(wants_portrait_in("portrait", 0));
        assert!(!wants_portrait_in("landscape", 90));
        assert!(wants_portrait_in("auto", 90));
        assert!(wants_portrait_in("auto", 270));
        assert!(!wants_portrait_in("auto", 0));
        assert!(!wants_portrait_in("auto", 180));
    }

    #[test]
    fn portrait_turns_the_display_size_and_landscape_keeps_it() {
        assert_eq!(oriented_size(2560, 1600, false), (2560, 1600));
        assert_eq!(oriented_size(2560, 1600, true), (1600, 2560));
        assert_eq!(oriented_size(1600, 2560, true), (1600, 2560));
        // A landscape size stored the other way round is left as it was given.
        assert_eq!(oriented_size(1200, 1920, false), (1200, 1920));
    }
}
