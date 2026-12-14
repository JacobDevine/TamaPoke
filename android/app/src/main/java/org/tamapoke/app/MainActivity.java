package org.tamapoke.app;

import android.Manifest;
import android.app.AlertDialog;
import android.app.DatePickerDialog;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.VibrationEffect;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.os.Vibrator;
import android.provider.MediaStore;
import android.util.Log;
import android.view.Display;
import android.view.DisplayCutout;
import android.view.View;
import android.view.WindowManager;
import android.view.WindowInsets;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.Calendar;
import java.util.Locale;
import java.util.TimeZone;

import org.libsdl.app.SDLActivity;

// Everything is native: SDLActivity hosts the surface and calls main() in
// libmain.so (android_main.cpp), which runs the real firmware. This class
// gives the app its own package, reports the screen's insets, and does the
// few things only Android can: the share sheet and file picker for the save
// backup, the care reminder, and relaunching after a restore.
//
// The methods below marked "from native" are called on the SDL thread through
// JNI. Anything touching a view or a dialog hops to the UI thread; what the UI
// thread hands back goes through the two native methods, which only queue it
// for the game loop -- game state is never touched from this thread.
public class MainActivity extends SDLActivity {
    private static final String TAG = "TamaPoke";
    private static final int REQ_RESTORE = 41;
    private static final int REQ_NOTIFY = 42;
    private static final int REQ_STEPS = 43;
    // A save is at most 12 KB, so its .tpsave is about 25 KB of text. Anything
    // much larger is not one, and is not read into memory to find that out.
    private static final int MAX_BACKUP_BYTES = 256 * 1024;

    // The rows the camera cutout covers, in physical pixels. The app draws
    // under the cutout (SDL asks for SHORT_EDGES when fullscreen), so the
    // full-height layout keeps its header clear of these. android_main.cpp
    // polls them: they are only known once the window has been laid out.
    public static volatile int insetTop = 0;
    public static volatile int insetBottom = 0;

    // The game's language, the firmware's Lang enum by index (i18n.h; a
    // static_assert in android_main.cpp pins the order). Dialogs and toasts
    // speak the game's language rather than the phone's.
    private static final String[] LANGS = { "es", "en", "fr", "de", "it", "pt", "nl" };

    static native void nativeRestoreOffered(String text);
    static native void nativeRestoreConfirmed();
    static native void nativeBirthday(int month, int day);
    static native void nativeJoinAddress(String addr);

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        askForNotificationsOnce();
        Steps.armSplit(this);   // a no-op until the player has allowed counting
    }

    // The step counter is read live while the app is in front (Steps.Live);
    // in the background its sensor hub keeps counting on its own.
    private Steps.Live stepsLive;

    // The weather (Weather.java; fork.h section 12): fetched only while the
    // app is in front, and only once the player has turned it on.
    private Weather weather;

    private synchronized Weather weather() {
        if (weather == null) weather = new Weather(this);
        return weather;
    }

    // Finding other phones for a LAN battle (Net.java; plan step 12e). Only
    // while the LAN screen is pairing: native starts and stops it.
    private Net net;

    private synchronized Net net() {
        if (net == null) net = new Net(this);
        return net;
    }

    // The app updating itself (Updater.java): checked from native on coming
    // to the front, at most once an hour.
    private Updater updater;

    // From native, with the game's language for the dialog.
    public void checkForUpdate(final int lang) {
        runOnUiThread(() -> {
            if (updater == null) updater = new Updater(this);
            updater.maybeCheck(lang);
        });
    }

    // From native: settings' CHECK FOR UPDATES. Always asks GitHub, and offers
    // a version even if "Not now" was said to it.
    public void checkForUpdateNow(final int lang) {
        runOnUiThread(() -> {
            if (updater == null) updater = new Updater(this);
            updater.checkNow(lang);
        });
    }

    // ---- settings' SEND FEEDBACK ----

    // Where the "On GitHub" choice opens a new issue, prefilled.
    private static final String ISSUES = "https://github.com/JacobDevine/TamaPoke/issues/new";
    // A prefilled URL that is too long is cut by GitHub or refused by the
    // browser, so the message is capped well under it.
    private static final int URL_BODY_MAX = 4000;

    // From native: ask the player what happened, show what is added to it, and
    // send it the way they choose. Nothing leaves the phone from here: the
    // share sheet and the browser are the player's own apps.
    public void sendFeedback(final int lang, final String gameDiag) {
        runOnUiThread(() -> {
            if (isFinishing()) return;
            final Context c = inLang(lang);
            final String diag = gameDiag + "\n" + phoneDiag();
            final int pad = (int) (20 * getResources().getDisplayMetrics().density);
            LinearLayout box = new LinearLayout(this);
            box.setOrientation(LinearLayout.VERTICAL);
            box.setPadding(pad, pad / 2, pad, 0);
            final EditText text = new EditText(this);
            text.setHint(c.getString(R.string.feedback_hint));
            text.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE
                | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
            text.setMinLines(3);
            text.setMaxLines(8);
            box.addView(text);
            TextView what = new TextView(this);
            what.setText(c.getString(R.string.feedback_includes) + "\n" + diag);
            what.setTextIsSelectable(true);
            what.setAlpha(0.7f);
            what.setPadding(0, pad / 2, 0, 0);
            box.addView(what);
            final AlertDialog d = new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(c.getString(R.string.feedback_title))
                .setView(box)
                .setPositiveButton(c.getString(R.string.feedback_send),
                    (dd, w) -> feedbackShare(c, text.getText().toString().trim(), diag))
                .setNeutralButton(c.getString(R.string.feedback_github),
                    (dd, w) -> feedbackGitHub(c, text.getText().toString().trim(), diag))
                .setNegativeButton(c.getString(R.string.feedback_cancel), null)
                .create();
            d.setOnShowListener(x -> {
                // nothing to send until something is written
                d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(false);
                d.getButton(AlertDialog.BUTTON_NEUTRAL).setEnabled(false);
                text.requestFocus();
            });
            text.addTextChangedListener(new TextWatcher() {
                @Override public void beforeTextChanged(CharSequence s, int a, int b, int n) {}
                @Override public void onTextChanged(CharSequence s, int a, int b, int n) {}
                @Override public void afterTextChanged(Editable s) {
                    final boolean any = s.toString().trim().length() > 0;
                    if (d.getButton(AlertDialog.BUTTON_POSITIVE) == null) return;
                    d.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(any);
                    d.getButton(AlertDialog.BUTTON_NEUTRAL).setEnabled(any);
                }
            });
            d.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
            d.show();
        });
    }

    // The app and the phone, for the lines under the game's.
    private String phoneDiag() {
        String app = "?";
        try {
            app = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception e) { /* keep "?" */ }
        return "App " + app + "\nAndroid " + Build.VERSION.RELEASE + " (SDK " + Build.VERSION.SDK_INT + "), "
            + Build.MANUFACTURER + " " + Build.MODEL;
    }

    // The share sheet: whatever the player uses to reach the developer.
    private void feedbackShare(Context c, String msg, String diag) {
        Intent send = new Intent(Intent.ACTION_SEND);
        send.setType("text/plain");
        send.putExtra(Intent.EXTRA_SUBJECT, c.getString(R.string.feedback_subject));
        send.putExtra(Intent.EXTRA_TEXT, msg + "\n\n---\n" + diag);
        try {
            startActivity(Intent.createChooser(send, c.getString(R.string.feedback_share_title)));
        } catch (Exception e) {
            Log.e(TAG, "feedback: no share sheet", e);
            Toast.makeText(this, c.getString(R.string.feedback_no_app), Toast.LENGTH_LONG).show();
        }
    }

    // A new GitHub issue, prefilled; the player signs in and submits it there.
    private void feedbackGitHub(Context c, String msg, String diag) {
        String first = msg.split("\n", 2)[0];
        if (first.length() > 60) first = first.substring(0, 57) + "...";
        String body = msg.length() > URL_BODY_MAX ? msg.substring(0, URL_BODY_MAX) + "\n[cut]" : msg;
        body += "\n\n---\n```\n" + diag + "\n```\n_Sent from the app's SEND FEEDBACK._";
        Uri uri = Uri.parse(ISSUES).buildUpon()
            .appendQueryParameter("title", first)
            .appendQueryParameter("body", body)
            .build();
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, uri));
        } catch (Exception e) {
            Log.e(TAG, "feedback: no browser", e);
            Toast.makeText(this, c.getString(R.string.feedback_no_app), Toast.LENGTH_LONG).show();
        }
    }

    // Updater.Status, when Android wants the player to confirm an install. A
    // receiver may not start an activity while the app is in the background,
    // so a prompt that arrives then is kept until the app is back in front.
    static volatile boolean inFront = false;
    static volatile Intent pendingInstall = null;

    @Override
    protected void onResume() {
        super.onResume();
        inFront = true;
        Intent pi = pendingInstall;
        if (pi != null) {
            pendingInstall = null;
            try { startActivity(pi); } catch (Exception e) { Log.e(TAG, "update: no install prompt", e); }
        }
        if (updater != null) updater.onResume();
        if (stepsLive == null) stepsLive = new Steps.Live(this);
        stepsLive.start();
        weather().resume();
    }

    @Override
    protected void onPause() {
        inFront = false;
        if (stepsLive != null) stepsLive.stop();
        weather().pause();
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        readInsets();
    }

    private void readInsets() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.P) return;
        View decor = getWindow().getDecorView();
        WindowInsets wi = decor.getRootWindowInsets();
        if (wi == null) return;
        DisplayCutout dc = wi.getDisplayCutout();
        insetTop = dc != null ? dc.getSafeInsetTop() : 0;
        insetBottom = dc != null ? dc.getSafeInsetBottom() : 0;
    }

    Context inLangContext(int lang) {
        return inLang(lang);
    }

    private Context inLang(int lang) {
        Configuration c = new Configuration(getResources().getConfiguration());
        c.setLocale(new Locale(LANGS[lang >= 0 && lang < LANGS.length ? lang : 1]));
        return createConfigurationContext(c);
    }

    // ---- the save backup ----

    // From native: share a .tpsave that android_main.cpp has already verified.
    public void shareBackup(final String fileName, final String text, final int lang) {
        runOnUiThread(() -> {
            try {
                File dir = new File(getCacheDir(), SaveProvider.DIR);
                dir.mkdirs();
                File[] old = dir.listFiles();
                if (old != null) for (File f : old) f.delete();   // one at a time
                File f = new File(dir, fileName);
                try (OutputStream o = new FileOutputStream(f)) {
                    o.write(text.getBytes(StandardCharsets.US_ASCII));
                }
                Uri uri = SaveProvider.uriFor(fileName);
                Intent send = new Intent(Intent.ACTION_SEND);
                send.setType(SaveProvider.MIME);
                send.putExtra(Intent.EXTRA_STREAM, uri);
                send.putExtra(Intent.EXTRA_TITLE, fileName);
                send.setClipData(ClipData.newRawUri(fileName, uri));
                send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                startActivity(Intent.createChooser(send, inLang(lang).getString(R.string.backup_share_title)));
            } catch (Exception e) {
                Log.e(TAG, "backup: share failed", e);
                toastNow(lang, R.string.backup_failed);
            }
        });
    }

    // From native: let the player pick a backup to restore.
    public void pickRestore() {
        runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("*/*");   // .tpsave has no registered type
            try {
                startActivityForResult(i, REQ_RESTORE);
            } catch (Exception e) {
                Log.e(TAG, "restore: no file picker", e);
            }
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_RESTORE || resultCode != RESULT_OK || data == null || data.getData() == null) return;
        String text = "";
        try (InputStream in = getContentResolver().openInputStream(data.getData())) {
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while (in != null && (n = in.read(buf)) > 0) {
                b.write(buf, 0, n);
                if (b.size() > MAX_BACKUP_BYTES) { b.reset(); break; }
            }
            text = b.toString("US-ASCII");
        } catch (Exception e) {
            Log.e(TAG, "restore: could not read the file", e);
        }
        // Empty is passed on too: the native side says it is not a save.
        nativeRestoreOffered(text);
    }

    // From native: the file verified. Ask before replacing anything.
    public void confirmRestore(final int lang) {
        runOnUiThread(() -> {
            Context c = inLang(lang);
            // the phone's own dialog style, not the activity's fullscreen Holo theme
            new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(c.getString(R.string.restore_title))
                .setMessage(c.getString(R.string.restore_message))
                .setPositiveButton(c.getString(R.string.restore_yes), (d, w) -> nativeRestoreConfirmed())
                .setNegativeButton(c.getString(R.string.restore_no), null)
                .show();
        });
    }

    // From native, before a restore: keep the save being replaced where the
    // player can find it, in Downloads/TamaPoke. A restore is the one action
    // here that destroys a save, so it does not go ahead unless this worked.
    public boolean keepReplaced(String fileName, String text) {
        byte[] bytes = text.getBytes(StandardCharsets.US_ASCII);
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                ContentValues v = new ContentValues();
                v.put(MediaStore.Downloads.DISPLAY_NAME, fileName);
                v.put(MediaStore.Downloads.MIME_TYPE, SaveProvider.MIME);
                v.put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/TamaPoke");
                Uri uri = getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
                if (uri == null) return false;
                try (OutputStream o = getContentResolver().openOutputStream(uri)) {
                    if (o == null) return false;
                    o.write(bytes);
                }
            } else {
                // Before Android 10 there is no Downloads collection to write to
                // without a storage permission; keep it beside the app's files.
                File dir = new File(getExternalFilesDir(null), "replaced");
                dir.mkdirs();
                try (OutputStream o = new FileOutputStream(new File(dir, fileName))) {
                    o.write(bytes);
                }
            }
            return true;
        } catch (Exception e) {
            Log.e(TAG, "restore: could not keep the replaced save", e);
            return false;
        }
    }

    // From native: a toast in the game's language. which: 0 backup failed,
    // 1 not a save, 2 restore failed, 3 the current save could not be kept.
    public void toast(final int lang, final int which) {
        final int[] ids = { R.string.backup_failed, R.string.restore_not_a_save,
                            R.string.restore_failed, R.string.restore_not_kept };
        if (which < 0 || which >= ids.length) return;
        runOnUiThread(() -> toastNow(lang, ids[which]));
    }

    // From native: a short buzz on a minigame hit (0) or a wrong answer and a
    // refused tap (1); a light tick on a tab or a button (2); a firmer click
    // for a decision with weight (3). The sketch's HAPTIC_* and its settings
    // switch decide whether to call at all.
    // The vibrator itself, not performHapticFeedback(): that follows the phone's
    // touch-vibration setting, which many people turn off for the keyboard and
    // the system -- and with it off, a game hit felt like nothing at all.
    // Vibrator is thread-safe, so this runs on the game's thread.
    private Vibrator vibrator;
    public void haptic(final int kind) {
        if (vibrator == null) vibrator = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        if (vibrator == null || !vibrator.hasVibrator()) return;
        if (Build.VERSION.SDK_INT >= 29) {
            final int effect = kind == 1 ? VibrationEffect.EFFECT_DOUBLE_CLICK
                             : kind == 2 ? VibrationEffect.EFFECT_TICK
                             : kind == 3 ? VibrationEffect.EFFECT_HEAVY_CLICK
                             : VibrationEffect.EFFECT_CLICK;
            vibrator.vibrate(VibrationEffect.createPredefined(effect));
        } else {
            final int ms = kind == 1 ? 60 : kind == 2 ? 10 : kind == 3 ? 35 : 20;
            if (Build.VERSION.SDK_INT >= 26) {
                vibrator.vibrate(VibrationEffect.createOneShot(ms, VibrationEffect.DEFAULT_AMPLITUDE));
            } else {
                vibrator.vibrate(ms);
            }
        }
    }

    private void toastNow(int lang, int id) {
        Toast.makeText(this, inLang(lang).getString(id), Toast.LENGTH_LONG).show();
    }

    // From native: start the app afresh, as the board reboots after an IMPORT
    // or a reset. The caller exits the process straight after; startActivity
    // has handed the intent to the system by the time it returns.
    public void relaunch() {
        startActivity(Intent.makeRestartActivityTask(new ComponentName(this, MainActivity.class)));
    }

    // ---- the care reminder ----

    // From native, on going to the background: one reminder, delayMs from now.
    public void scheduleReminder(long delayMs, String title, String text) {
        Reminder.schedule(this, Reminder.CARE, System.currentTimeMillis() + delayMs, title, text);
    }

    // From native, on coming back, or when no reminder is due.
    public void cancelReminder() {
        Reminder.cancel(this, Reminder.CARE);
    }

    // ---- the sick reminder: its own notification and channel ----

    public void scheduleSickReminder(long delayMs, String title, String text) {
        Reminder.schedule(this, Reminder.SICK, System.currentTimeMillis() + delayMs, title, text);
    }

    public void cancelSickReminder() {
        Reminder.cancel(this, Reminder.SICK);
    }

    // The expedition's "it is back" (fork.h section 8), from native.
    public void scheduleExpedReminder(long delayMs, String title, String text) {
        Reminder.schedule(this, Reminder.EXPED, System.currentTimeMillis() + delayMs, title, text);
    }

    public void cancelExpedReminder() {
        Reminder.cancel(this, Reminder.EXPED);
    }

    // ---- the step counter (Steps.java; fork.h section 7) ----

    // From native: FORK_STEPS_NONE / OFF / ON.
    public int stepsStatus() {
        return Steps.status(this);
    }

    // From native: up to max buckets counted since the last call, as
    // [day, steps, day, steps, ...] oldest first, or null.
    public long[] drainSteps(int max) {
        return Steps.drain(this, max);
    }

    // From native (fork.h section 11): the time zone's ID, which the app turns
    // into rough coordinates for the sun and the seasons (zone_coords.h). No
    // location permission: the zone is all it needs.
    public String zoneId() {
        return TimeZone.getDefault().getID();
    }

    // From native (fork.h section 12): fetch the weather for these coordinates,
    // in tenths of a degree, or stop and forget it. The firmware calls this
    // only when the answer changes: the WEATHER setting, or the time zone.
    public void setWeather(boolean on, int lat10, int lon10) {
        weather().set(on, lat10, lon10);
    }

    // From native: the latest report, packed (Weather.report()), or -1.
    public int weatherReport() {
        return weather().report();
    }

    // From native: the player card's birthday chip. The phone's own date
    // picker, opened on the birthday already set (or today). Only the month and
    // day are kept; the year is the picker's and means nothing here.
    public void askBirthday(final int month, final int day) {
        runOnUiThread(() -> {
            Calendar c = Calendar.getInstance();
            int m = month >= 1 && month <= 12 ? month - 1 : c.get(Calendar.MONTH);
            int d = day >= 1 && day <= 31 ? day : c.get(Calendar.DAY_OF_MONTH);
            // a leap year, so 29 February can be picked
            new DatePickerDialog(this, (view, y, mo, dd) -> nativeBirthday(mo + 1, dd), 2028, m, d).show();
        });
    }

    // From native (plan step 12e): a LAN battle is pairing. A host advertises
    // itself under its trainer name on phone_net's port; a guest looks for
    // hosts. netStop() is the LAN screen being left, or the fight ending.
    // `kind` is phone_net.h's NET_LINK / NET_RAID / NET_VISIT.
    public void netStart(boolean host, String name, int port, int kind) {
        net().start(host, name, port, kind);
    }

    public void netStop() {
        net().stop();
    }

    // From native: the LAN screen's TYPE AN ADDRESS, for a host that NSD did
    // not find (a network that blocks multicast, or the Android emulator,
    // whose NAT lets it reach a phone but not be found by one). The game's
    // keyboard has no digits, so this is the phone's own.
    public void askHostAddress(final String title) {
        runOnUiThread(() -> {
            final android.widget.EditText field = new android.widget.EditText(this);
            field.setInputType(android.text.InputType.TYPE_CLASS_PHONE);
            field.setHint("192.168.1.20");
            field.setSingleLine(true);
            new AlertDialog.Builder(this)
                .setTitle(title)
                .setView(field)
                .setPositiveButton(android.R.string.ok,
                    (d, w) -> nativeJoinAddress(field.getText().toString().trim()))
                .setNegativeButton(android.R.string.cancel, null)
                .show();
        });
    }

    // From native (REDESIGN_PLAN part 10d): the display's fastest refresh
    // rate, so the FRAME RATE setting offers 120 only where it exists.
    public int maxRefreshHz() {
        Display d = getWindowManager().getDefaultDisplay();
        float best = d.getRefreshRate();
        if (Build.VERSION.SDK_INT >= 23)
            for (Display.Mode m : d.getSupportedModes()) best = Math.max(best, m.getRefreshRate());
        return Math.round(best);
    }

    // From native (part 10d): the FRAME RATE setting chose 120, or left it.
    // Samsung's adaptive refresh otherwise holds an app at 60 whatever it
    // renders, so ask for the fastest mode at the current resolution; 0
    // hands the choice back to the system.
    public void setFrameRate(final int hz) {
        runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT < 23) return;
            Display d = getWindowManager().getDefaultDisplay();
            Display.Mode cur = d.getMode();
            int id = 0;
            float best = 0;
            if (hz > 0)
                for (Display.Mode m : d.getSupportedModes()) {
                    if (m.getPhysicalWidth() != cur.getPhysicalWidth()
                            || m.getPhysicalHeight() != cur.getPhysicalHeight()) continue;
                    if (m.getRefreshRate() > best) { best = m.getRefreshRate(); id = m.getModeId(); }
                }
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            if (lp.preferredDisplayModeId == id) return;
            lp.preferredDisplayModeId = id;
            getWindow().setAttributes(lp);
            Log.i("TamaPoke", "frame rate: display mode " + id + " (" + best + " Hz)");
        });
    }

    // From native (fork.h section 11): keep the screen awake while charging, so
    // the standby clock can show instead of the phone timing out. The firmware
    // decides when (the switch, the setting, the charger); this only applies it.
    public void setKeepScreenOn(final boolean on) {
        runOnUiThread(() -> {
            if (on) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        });
    }

    // From native: the steps page asks for the permission. firstTimeOnly is
    // the page being opened, which asks only if it never has; a tap on its
    // button always asks -- or, once Android has stopped showing the dialog
    // ("don't ask again"), opens the app's settings, where it can still be
    // allowed.
    public void askSteps(final boolean firstTimeOnly) {
        if (Build.VERSION.SDK_INT < 29 || Steps.status(this) != Steps.OFF) return;
        runOnUiThread(() -> {
            SharedPreferences p = getSharedPreferences("app", MODE_PRIVATE);
            boolean asked = p.getBoolean("askedSteps", false);
            if (firstTimeOnly && asked) return;
            if (asked && !shouldShowRequestPermissionRationale(Manifest.permission.ACTIVITY_RECOGNITION)) {
                Intent i = new Intent(android.provider.Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                                      Uri.fromParts("package", getPackageName(), null));
                try { startActivity(i); } catch (Exception e) { Log.e(TAG, "steps: no settings screen", e); }
                return;
            }
            p.edit().putBoolean("askedSteps", true).apply();
            requestPermissions(new String[] { Manifest.permission.ACTIVITY_RECOGNITION }, REQ_STEPS);
        });
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode != REQ_STEPS) return;
        if (Steps.status(this) != Steps.ON) return;
        // Allowed: start counting now. The first reading is the baseline, so
        // nothing from before this moment is credited.
        if (stepsLive == null) stepsLive = new Steps.Live(this);
        stepsLive.start();
        Steps.armSplit(this);
    }

    // Android 13+ asks before an app may post notifications. Asked once, on the
    // first launch; after that the player's answer lives in system settings.
    private void askForNotificationsOnce() {
        if (Build.VERSION.SDK_INT < 33) return;
        if (checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED) return;
        SharedPreferences p = getSharedPreferences("app", MODE_PRIVATE);
        if (p.getBoolean("askedNotify", false)) return;
        p.edit().putBoolean("askedNotify", true).apply();
        requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, REQ_NOTIFY);
    }
}
