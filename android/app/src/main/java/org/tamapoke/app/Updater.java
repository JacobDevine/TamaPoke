package org.tamapoke.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

// The app updating itself from this fork's GitHub Releases.
//
// THE RELEASE. tools/release_android.sh builds the APK on the owner's machine,
// signed with the same key every time (Android refuses an update signed with
// another), and publishes it as the only .apk on a release tagged
// android-<versionCode>. That tag is the whole contract: the number after the
// dash is the versionCode inside the APK, and the script refuses a tag that
// does not match the APK it is uploading.
//
// android-8 alone checked a separate repo, JacobDevine/TamaPoke-releases;
// android-9 moved back here and was published to both, so that android-8
// phones would find it.
//
// THE CHECK. Every time the app comes to the front, at most once an hour
// (well inside GitHub's 60 unauthenticated calls an hour), one GET of
//
//   https://api.github.com/repos/JacobDevine/TamaPoke/releases?per_page=20
//
// with no identifier, no key and no account: GitHub sees an IP and this app's
// generic user agent, nothing about the player or the save. The highest
// android-N above the installed versionCode wins. Drafts and prereleases are
// skipped. A failure is silent and waits for the next hour.
//
// THE MANUAL CHECK. Settings' CHECK FOR UPDATES calls checkNow(): the same GET
// at once, past the hourly limit, and a version the player said "Not now" to
// is offered again (that is what the button is for: a dialog dismissed by
// mistake). Unlike the automatic check it always answers -- the offer, "you
// have the newest", or "could not check".
//
// THE UPDATE. Asked first, with the size, because the APK carries every
// region's sprites (~300 MB). "Not now" skips that version until a newer one
// appears. The download goes to the cache, its SHA-256 is checked against the
// digest GitHub publishes for the asset (and its length against the asset's
// size), and it is handed to PackageInstaller -- Android then shows its own
// install prompt, which a sideloaded app can never skip. The first time, the
// player is sent to allow TamaPoke to install apps BEFORE the download (see
// start()), because granting it mid-install aborts that install.
//
// The save is untouched: an update keeps the app's data, and the game flushes
// its save when it goes to the background, which the install prompt causes.
final class Updater {
    private static final String TAG = "TamaPoke";
    private static final String PREFS = "update";
    private static final String API = "https://api.github.com/repos/JacobDevine/TamaPoke/releases?per_page=20";
    private static final Pattern TAG_RE = Pattern.compile("^android-(\\d+)$");
    private static final long CHECK_EVERY_MS = 60L * 60 * 1000;   // every open, at most hourly
    private static final long MAX_APK_BYTES = 1024L * 1024 * 1024;   // sanity, not policy
    static final String ACTION_STATUS = "org.tamapoke.app.INSTALL_STATUS";

    private final Activity act;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService io = Executors.newSingleThreadExecutor();
    private boolean busy = false;   // main thread only: a check or a download is under way

    Updater(Activity act) {
        this.act = act;
    }

    private SharedPreferences prefs() {
        return act.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    static long installedCode(Context c) {
        try {
            PackageInfo pi = c.getPackageManager().getPackageInfo(c.getPackageName(), 0);
            return Build.VERSION.SDK_INT >= 28 ? pi.getLongVersionCode() : pi.versionCode;
        } catch (PackageManager.NameNotFoundException e) {
            return Long.MAX_VALUE;   // never offer anything if we cannot tell
        }
    }

    // On coming to the front. lang is the game's language, for the dialogs.
    void maybeCheck(final int lang) {
        if (busy) return;
        long now = System.currentTimeMillis();
        long last = prefs().getLong("checkedAt", 0);
        if (now - last >= 0 && now - last < CHECK_EVERY_MS) return;
        check(lang, false);
    }

    // Settings' CHECK FOR UPDATES.
    void checkNow(final int lang) {
        if (busy) { toast(lang, R.string.update_busy); return; }
        toast(lang, R.string.update_checking);
        check(lang, true);
    }

    private void check(final int lang, final boolean manual) {
        busy = true;
        prefs().edit().putLong("checkedAt", System.currentTimeMillis()).apply();
        final long have = installedCode(act);
        io.execute(() -> {
            Release r = null;
            boolean failed = false;
            try {
                r = newest(fetch(API), have);
            } catch (Exception e) {
                failed = true;
                Log.w(TAG, "update: check failed: " + e);
            }
            final Release found = r;
            final boolean err = failed;
            main.post(() -> {
                busy = false;
                if (found == null) {
                    if (manual) toast(lang, err ? R.string.update_check_failed : R.string.update_none);
                    return;
                }
                if (!manual && found.code <= prefs().getLong("skipped", 0)) return;
                offer(found, lang);
            });
        });
    }

    static final class Release {
        long code;
        String url, sha256;
        long size;
    }

    // The highest android-N release above `have` that carries exactly one APK.
    static Release newest(String json, long have) throws Exception {
        JSONArray arr = new JSONArray(json);
        Release best = null;
        for (int i = 0; i < arr.length(); i++) {
            JSONObject o = arr.getJSONObject(i);
            if (o.optBoolean("draft") || o.optBoolean("prerelease")) continue;
            Matcher m = TAG_RE.matcher(o.optString("tag_name"));
            if (!m.matches()) continue;
            long code = Long.parseLong(m.group(1));
            if (code <= have || (best != null && code <= best.code)) continue;
            JSONArray assets = o.optJSONArray("assets");
            JSONObject apk = null;
            int apks = 0;
            for (int j = 0; assets != null && j < assets.length(); j++) {
                JSONObject a = assets.getJSONObject(j);
                if (a.optString("name").endsWith(".apk")) { apk = a; apks++; }
            }
            if (apks != 1) continue;
            String digest = apk.optString("digest", "");
            if (!digest.startsWith("sha256:")) continue;   // nothing to check it against
            Release r = new Release();
            r.code = code;
            r.url = apk.optString("browser_download_url");
            r.size = apk.optLong("size");
            r.sha256 = digest.substring(7).toLowerCase(Locale.ROOT);
            if (!r.url.startsWith("https://") || r.size <= 0 || r.size > MAX_APK_BYTES) continue;
            best = r;
        }
        return best;
    }

    private static HttpURLConnection open(String url) throws Exception {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(15000);
        c.setReadTimeout(30000);
        c.setRequestProperty("User-Agent", "TamaPoke-Android");
        c.setRequestProperty("Accept", "application/vnd.github+json");
        return c;
    }

    private static String fetch(String url) throws Exception {
        HttpURLConnection c = open(url);
        try {
            if (c.getResponseCode() != 200) throw new Exception("HTTP " + c.getResponseCode());
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream b = new ByteArrayOutputStream();
                byte[] buf = new byte[8192];
                int n;
                while ((n = in.read(buf)) > 0) {
                    b.write(buf, 0, n);
                    if (b.size() > 4 * 1024 * 1024) throw new Exception("answer too large");
                }
                return b.toString("UTF-8");
            }
        } finally {
            c.disconnect();
        }
    }

    private Context inLang(int lang) {
        return ((MainActivity) act).inLangContext(lang);
    }

    private void offer(final Release r, final int lang) {
        if (act.isFinishing()) return;
        Context c = inLang(lang);
        long mb = (r.size + 512 * 1024) / (1024 * 1024);
        new AlertDialog.Builder(act, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(c.getString(R.string.update_title))
            .setMessage(c.getString(R.string.update_message, r.code, mb))
            .setPositiveButton(c.getString(R.string.update_yes), (d, w) -> start(r, lang))
            .setNegativeButton(c.getString(R.string.update_no),
                (d, w) -> prefs().edit().putLong("skipped", r.code).apply())
            .show();
    }

    private void toast(int lang, int id) {
        main.post(() -> Toast.makeText(act, inLang(lang).getString(id), Toast.LENGTH_LONG).show());
    }

    // Android lets an app install others only once the player has allowed it,
    // and asking for that in the middle of an install ABORTS the install (seen
    // on the S24: "INSTALL_FAILED_ABORTED: User rejected permissions"). So it is
    // asked first, before 300 MB is downloaded, and the download starts when the
    // player comes back from that settings page having allowed it.
    private Release afterPermission;
    private int afterPermissionLang;

    private boolean mayInstall() {
        return Build.VERSION.SDK_INT < 26 || act.getPackageManager().canRequestPackageInstalls();
    }

    private void start(final Release r, final int lang) {
        if (mayInstall()) { download(r, lang); return; }
        afterPermission = r;
        afterPermissionLang = lang;
        Intent i = new Intent(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                              android.net.Uri.parse("package:" + act.getPackageName()));
        try {
            act.startActivity(i);
        } catch (Exception e) {
            Log.e(TAG, "update: no settings page for installing apps", e);
            afterPermission = null;
            toast(lang, R.string.update_needs_permission);
        }
    }

    // MainActivity.onResume: back from the settings page.
    void onResume() {
        Release r = afterPermission;
        if (r == null) return;
        afterPermission = null;
        if (mayInstall()) download(r, afterPermissionLang);
        else toast(afterPermissionLang, R.string.update_needs_permission);
    }

    private void download(final Release r, final int lang) {
        if (busy) return;
        busy = true;
        toast(lang, R.string.update_downloading);
        io.execute(() -> {
            File f = new File(act.getCacheDir(), "update.apk");
            boolean ok = false;
            try {
                f.delete();
                HttpURLConnection c = open(r.url);
                c.setRequestProperty("Accept", "application/octet-stream");
                MessageDigest sha = MessageDigest.getInstance("SHA-256");
                long got = 0;
                try {
                    if (c.getResponseCode() != 200) throw new Exception("HTTP " + c.getResponseCode());
                    try (InputStream in = c.getInputStream(); OutputStream o = new FileOutputStream(f)) {
                        byte[] buf = new byte[64 * 1024];
                        int n;
                        while ((n = in.read(buf)) > 0) {
                            got += n;
                            if (got > r.size) throw new Exception("longer than the release says");
                            sha.update(buf, 0, n);
                            o.write(buf, 0, n);
                        }
                    }
                } finally {
                    c.disconnect();
                }
                if (got != r.size) throw new Exception("short download: " + got + " of " + r.size);
                if (!hex(sha.digest()).equals(r.sha256)) throw new Exception("SHA-256 mismatch");
                install(f);
                ok = true;
            } catch (Exception e) {
                Log.e(TAG, "update: download failed", e);
            } finally {
                if (!ok) f.delete();
            }
            final boolean done = ok;
            main.post(() -> {
                busy = false;
                if (!done) toast(lang, R.string.update_failed);
            });
        });
    }

    private static String hex(byte[] b) {
        StringBuilder s = new StringBuilder(b.length * 2);
        for (byte x : b) s.append(String.format(Locale.ROOT, "%02x", x & 0xff));
        return s.toString();
    }

    // Hands the verified APK to the system. Android answers on Status below,
    // first with the prompt to show the player, then with the outcome.
    private void install(File apk) throws Exception {
        PackageInstaller pi = act.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams p = new PackageInstaller.SessionParams(
            PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        p.setAppPackageName(act.getPackageName());
        p.setSize(apk.length());
        int id = pi.createSession(p);
        try (PackageInstaller.Session s = pi.openSession(id)) {
            try (InputStream in = new FileInputStream(apk);
                 OutputStream o = s.openWrite("base.apk", 0, apk.length())) {
                byte[] buf = new byte[64 * 1024];
                int n;
                while ((n = in.read(buf)) > 0) o.write(buf, 0, n);
                s.fsync(o);
            }
            Intent i = new Intent(act, Status.class).setAction(ACTION_STATUS);
            int flags = PendingIntent.FLAG_UPDATE_CURRENT;
            // the system writes the status into the intent, so it must be mutable
            if (Build.VERSION.SDK_INT >= 31) flags |= PendingIntent.FLAG_MUTABLE;
            PendingIntent cb = PendingIntent.getBroadcast(act, id, i, flags);
            s.commit(cb.getIntentSender());
        }
        apk.delete();   // the session holds its own copy
    }

    // PackageInstaller's answers. Not exported: only our own PendingIntent
    // reaches it.
    public static final class Status extends BroadcastReceiver {
        @Override
        public void onReceive(Context c, Intent intent) {
            int st = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
            if (st == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
                if (confirm == null) return;
                confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                if (!MainActivity.inFront) { MainActivity.pendingInstall = confirm; return; }
                try { c.startActivity(confirm); } catch (Exception e) { Log.e(TAG, "update: no install prompt", e); }
                return;
            }
            if (st == PackageInstaller.STATUS_SUCCESS) return;   // the new version is starting
            Log.w(TAG, "update: install ended " + st + ": " + intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
            if (st != PackageInstaller.STATUS_FAILURE_ABORTED)   // the player said no: nothing to say
                Toast.makeText(c, R.string.update_failed, Toast.LENGTH_LONG).show();
        }
    }
}
