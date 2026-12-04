package com.wwe2k15.volvisionmods;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;

import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.net.HttpURLConnection;
import java.net.URL;

/**
 * Update check through the Volvision update channel (replaces the GitHub release check): asks the channel's API for the
 * latest version of this game and, when it is newer than the installed app, offers to open the game's page on
 * volvisionmods.com, where the player downloads the new APK. The game files, saves and settings stay.
 */
final class VolvisionUpdateChannel {
    private static final String APP_ID = "hr7FSn89S5D7DlcBtPDC";
    private static final String STORE_URL = "https://volvisionmods.com/game/" + APP_ID;
    private static final String API_URL = "https://volvision-api.syprusseal2.workers.dev/api/update-check?appId=" + APP_ID;

    private VolvisionUpdateChannel() {
    }

    /** quiet = at launcher start: say nothing when up to date or offline. Not quiet = the "Check now" button: always answer. */
    static void checkForUpdates(final Activity activity, final String currentVersion, final boolean quiet) {
        new Thread(() -> {
            String latest = null, whatsNew = "", url = STORE_URL;
            boolean ok = false;
            HttpURLConnection conn = null;
            try {
                conn = (HttpURLConnection) new URL(API_URL).openConnection();
                conn.setConnectTimeout(7000);
                conn.setReadTimeout(7000);
                conn.setRequestMethod("GET");
                conn.setRequestProperty("Accept", "application/json");
                if (conn.getResponseCode() == 200) {
                    StringBuilder sb = new StringBuilder();
                    try (BufferedReader reader = new BufferedReader(new InputStreamReader(conn.getInputStream(), "UTF-8"))) {
                        String line;
                        while ((line = reader.readLine()) != null) sb.append(line);
                    }
                    JSONObject json = new JSONObject(sb.toString());
                    latest = json.optString("latestVersion", "");  // missing = no offer (never a made-up version)
                    whatsNew = json.optString("whatsNew", "");
                    String store = json.optString("storeUrl", "");
                    if (store.startsWith("https://")) url = store;  // only a web page, never another kind of link
                    ok = !latest.isEmpty();
                }
            } catch (Exception ignored) {
            } finally {
                if (conn != null) conn.disconnect();
            }
            final boolean newer = ok && isNewerVersion(latest, currentVersion);
            final boolean reached = ok;
            final String fLatest = latest, fWhatsNew = whatsNew, fUrl = url;
            new Handler(Looper.getMainLooper()).post(() -> {
                if (activity == null || activity.isFinishing()) return;
                if (newer) {
                    showDialog(activity, fLatest, fWhatsNew, fUrl);
                } else if (!quiet) {
                    Toast.makeText(activity, reached ? "You have the latest version (v" + currentVersion + ")"
                            : "Could not reach the update server. Check your internet and try again.", Toast.LENGTH_LONG).show();
                }
            });
        }).start();
    }

    private static void showDialog(final Activity activity, String newVersion, String whatsNew, final String redirectUrl) {
        new AlertDialog.Builder(activity)
                .setTitle("Update Available (v" + newVersion + ")")
                .setMessage((whatsNew.isEmpty() ? "" : whatsNew + "\n\n") + "Tap Update Now to open the game page.")
                .setPositiveButton("Update Now", (dialog, which) -> {
                    try {
                        activity.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(redirectUrl)));
                    } catch (Exception e) {
                        Toast.makeText(activity, "No browser found to open " + redirectUrl, Toast.LENGTH_LONG).show();
                    }
                })
                .setNegativeButton("Later", null)
                .setCancelable(true)
                .show();
    }

    /** 0.1.1-47 style versions: numbers compared one by one (0.1.1-48 is newer than 0.1.1-47, 0.1.2-1 than 0.1.1-99). */
    static boolean isNewerVersion(String remote, String local) {
        String[] r = remote.split("[.-]");
        String[] l = local.split("[.-]");
        int max = Math.max(r.length, l.length);
        for (int i = 0; i < max; i++) {
            int rv = i < r.length ? parseIntSafe(r[i]) : 0;
            int lv = i < l.length ? parseIntSafe(l[i]) : 0;
            if (rv > lv) return true;
            if (rv < lv) return false;
        }
        return false;
    }

    private static int parseIntSafe(String s) {
        try {
            return Integer.parseInt(s.replaceAll("\\D+", ""));
        } catch (Exception e) {
            return 0;
        }
    }
}
