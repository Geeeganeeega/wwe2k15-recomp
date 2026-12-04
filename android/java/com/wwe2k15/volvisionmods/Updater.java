package com.wwe2k15.volvisionmods;

import android.content.Context;

/** Only the app's own version name. (The in-app APK installer was removed: updates come from the Volvision page, and an app
 *  that installs other APKs by itself is flagged by Play Protect.) */
final class Updater {
    private Updater() {}

    static String currentVersion(Context c) {
        try {
            return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        } catch (Exception e) {
            return "0";
        }
    }
}
