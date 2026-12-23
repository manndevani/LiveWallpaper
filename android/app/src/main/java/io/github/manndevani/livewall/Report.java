package io.github.manndevani.livewall;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Date;

/**
 * "Report a problem": a new issue on GitHub, filled in with the phone and livewall's last crash.
 * The user sees all of it there and sends it themselves. It names no files.
 */
final class Report {
    private static final String PAGE = "https://github.com/manndevani/LiveWallpaper/issues/new";
    private static final int FRAMES = 12; // of a crash: the address of a page can't be long

    /** From now on a crash is written down in our folder before Android ends the process. */
    static void watch() {
        Thread.UncaughtExceptionHandler android = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, e) -> {
            try {
                Gallery.write(file(), text(e).getBytes(StandardCharsets.UTF_8));
            } catch (IOException | RuntimeException no) {
                Log.w("livewall", "the crash report", no);
            }
            if (android != null) android.uncaughtException(thread, e);
        });
    }

    static String version(Context c) {
        try {
            return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            throw new IllegalStateException(e); // it is us
        }
    }

    static void open(Activity a) {
        StringBuilder s = new StringBuilder(a.getString(R.string.report_what)).append("\n\n\n\n---\n");
        s.append("livewall ").append(version(a)).append(", ").append(Build.MANUFACTURER).append(' ').append(Build.MODEL)
            .append(", Android ").append(Build.VERSION.RELEASE).append('\n');
        if (Build.VERSION.SDK_INT >= 30) {
            for (ApplicationExitInfo i : a.getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 0)) {
                String why = why(i.getReason());
                if (why == null) continue;
                s.append(new Date(i.getTimestamp())).append(": ").append(why)
                    .append(i.getProcessName().endsWith(":app") ? " (window)" : " (wallpaper)").append('\n');
                break; // the last one
            }
        }
        try {
            s.append("```\n").append(new String(java.nio.file.Files.readAllBytes(file().toPath()), StandardCharsets.UTF_8)).append("```\n");
        } catch (IOException e) {
            s.setLength(s.length() - 4); // it never crashed
        }
        Uri page = Uri.parse(PAGE).buildUpon().appendQueryParameter("title", "Android: ").appendQueryParameter("body", s.toString()).build();
        try {
            a.startActivity(new Intent(Intent.ACTION_VIEW, page));
        } catch (ActivityNotFoundException e) {
            Ui.say(a, R.string.no_browser);
        }
    }

    private static File file() {
        return new File(Native.folder, "crash.txt");
    }

    private static String why(int reason) {
        switch (reason) {
            case ApplicationExitInfo.REASON_CRASH: return "crashed";
            case ApplicationExitInfo.REASON_CRASH_NATIVE: return "crashed in the engine";
            case ApplicationExitInfo.REASON_ANR: return "didn't answer";
            default: return null;
        }
    }

    /** Where it happened. Not the messages: they can name the user's files. */
    private static String text(Throwable e) {
        StringBuilder s = new StringBuilder();
        for (int depth = 0; e != null && depth < 3; e = e.getCause(), depth++) {
            s.append(e.getClass().getName()).append('\n');
            StackTraceElement[] at = e.getStackTrace();
            for (int i = 0; i < at.length && i < FRAMES; i++) s.append("  ").append(at[i]).append('\n');
        }
        return s.toString();
    }
}
