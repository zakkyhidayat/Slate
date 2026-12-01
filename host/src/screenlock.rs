//! Whether the desktop's screen is locked, so the tablet can lock with it.
//!
//! The desktop screensaver (KDE's kscreenlocker, GNOME, anything that
//! implements `org.freedesktop.ScreenSaver`) says when it goes active and when
//! it is dismissed. The input server forwards that to the tablet, which then
//! asks for its own fingerprint or screen PIN before showing anything again.
//! Nothing here touches the stream: the picture keeps flowing underneath.

use futures_util::StreamExt;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Once, OnceLock};
use std::time::Duration;
use tokio::sync::watch;
use tracing::{info, warn};

static STATE: OnceLock<watch::Sender<bool>> = OnceLock::new();
static START: Once = Once::new();
/// True while the watcher is failing, so the warning is logged once per outage.
static DOWN: AtomicBool = AtomicBool::new(false);

fn sender() -> &'static watch::Sender<bool> {
    STATE.get_or_init(|| watch::channel(false).0)
}

/// The current lock state, and a way to hear when it changes. Every input
/// session subscribes; the value is `true` while the desktop is locked.
pub fn subscribe() -> watch::Receiver<bool> {
    sender().subscribe()
}

/// Starts following the desktop's screensaver. Safe to call more than once;
/// only the first call starts the watcher. Needs a running tokio runtime.
pub fn spawn_watcher() {
    START.call_once(|| {
        tokio::spawn(async {
            loop {
                // Run in its own task so a panic is caught here, reported,
                // and the watcher goes on, instead of ending the feature.
                match tokio::spawn(watch_once()).await {
                    // The signal stream ended, which only happens when the
                    // session bus goes away. Reconnect straight away.
                    Ok(Ok(())) => {}
                    Ok(Err(e)) => {
                        // While the bus is down the last known state may be
                        // wrong, so retry quickly rather than every ten seconds.
                        if !DOWN.swap(true, Ordering::SeqCst) {
                            warn!("Screen lock state unavailable ({}); retrying every 2 s", e);
                        }
                    }
                    Err(join) => {
                        DOWN.store(true, Ordering::SeqCst);
                        warn!("Screen lock watcher stopped unexpectedly ({}); restarting", join);
                    }
                }
                tokio::time::sleep(Duration::from_secs(2)).await;
            }
        });
    });
}

async fn watch_once() -> zbus::Result<()> {
    let conn = zbus::Connection::session().await?;
    let proxy = zbus::Proxy::new(
        &conn,
        "org.freedesktop.ScreenSaver",
        "/ScreenSaver",
        "org.freedesktop.ScreenSaver",
    )
    .await?;

    // Ask first: the desktop may already be locked when the daemon starts.
    let active = get_active(&proxy).await?;
    if DOWN.swap(false, Ordering::SeqCst) {
        info!("Screen lock watcher reconnected");
    }
    publish(active);

    // Signals are the fast path. They have been seen to go missing, though,
    // and a missed one leaves the tablet unlocked, so GetActive is also polled
    // and treated as the truth.
    let mut signals = proxy.receive_signal("ActiveChanged").await?;
    let mut poll = tokio::time::interval(Duration::from_secs(2));
    loop {
        tokio::select! {
            msg = signals.next() => match msg {
                Some(msg) => {
                    let active: bool = msg.body().deserialize()?;
                    publish(active);
                }
                None => return Ok(()),
            },
            _ = poll.tick() => {
                let active = get_active(&proxy).await?;
                publish(active);
            }
        }
    }
}

/// GetActive, but never longer than a few seconds: a hung desktop must not
/// freeze the watcher, which would then never report a lock again.
async fn get_active(proxy: &zbus::Proxy<'_>) -> zbus::Result<bool> {
    match tokio::time::timeout(Duration::from_secs(3), proxy.call::<_, _, bool>("GetActive", &())).await {
        Ok(result) => result,
        Err(_) => Err(zbus::Error::Failure("GetActive timed out".into())),
    }
}

/// Stores the state and wakes subscribers only when it actually changed.
fn publish(active: bool) {
    let changed = sender().send_if_modified(|v| {
        if *v == active {
            false
        } else {
            *v = active;
            true
        }
    });
    if changed {
        info!("Desktop screen lock: {}", if active { "locked" } else { "unlocked" });
    }
}
