package io.github.manndevani.livewall;

import android.app.WallpaperColors;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Bitmap;
import android.os.Build;
import android.os.FileObserver;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.service.wallpaper.WallpaperService;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;

import java.io.IOException;
import java.util.ArrayList;

/**
 * Hands Android's surfaces to the engine (Native). Everything here runs on the main thread. The
 * app's window is a process of its own, so nothing it loads stays in this one; it changes
 * config.ini, and this follows the file.
 */
public final class LiveWallpaper extends WallpaperService {
    private final ArrayList<View> shown = new ArrayList<>();
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Media media = new Media(this, main, this::opened);
    private final BroadcastReceiver saver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context c, Intent i) {
            pause();
            change();
        }
    };
    private FileObserver settings; // kept: it stops when nothing holds it
    private final Runnable change = this::change;
    private String chosen;
    private WallpaperColors colors;
    private boolean paused;

    @Override
    public void onCreate() {
        super.onCreate();
        Native.init(this);
        settings = new FileObserver(Native.folder.getPath(), FileObserver.CLOSE_WRITE | FileObserver.MOVED_TO) {
            @Override
            public void onEvent(int event, String name) {
                if ("config.ini".equals(name)) main.post(LiveWallpaper.this::changed);
            }
        };
        settings.startWatching();
        registerReceiver(saver, new IntentFilter(PowerManager.ACTION_POWER_SAVE_MODE_CHANGED));
        changed();
    }

    @Override
    public void onDestroy() {
        settings.stopWatching();
        unregisterReceiver(saver);
        main.removeCallbacks(change);
        media.stop();
        super.onDestroy();
    }

    @Override
    public Engine onCreateEngine() {
        return new View();
    }

    private void changed() {
        media.reload();
        pause();
        for (View v : shown) v.changed();
        change();
        String now = Native.current();
        if (now.equals(chosen)) return;
        chosen = now;
        findColors(now);
    }

    /** A file opens some time after it was chosen. */
    private void opened() {
        for (View v : shown) v.changed();
        if (colors == null && !media.missing()) findColors(chosen); // it wasn't there the first time
    }

    private void findColors(String now) {
        new Thread(() -> {
            WallpaperColors found = colorsOf(now);
            main.post(() -> {
                if (!now.equals(chosen)) return;
                colors = found;
                for (View v : shown) v.notifyColorsChanged();
            });
        }, "colors").start();
    }

    /**
     * Changes the wallpaper by itself when that is due. Only while it is seen: nothing wakes the
     * phone, and a change that came due meanwhile happens when the wallpaper appears.
     */
    private void change() {
        main.removeCallbacks(change);
        boolean seen = false;
        for (View v : shown) seen |= v.isVisible() && !v.isPreview();
        int in = seen && !paused ? Native.changeIn() : -1;
        if (in > 0) main.postDelayed(change, in * 1000L);
        else if (in == 0) Native.advance(Native.current()); // changed() follows
    }

    /** Battery Saver is on: hold still, unless the user said otherwise. */
    private void pause() {
        boolean on = Native.get("pause_on_battery") != 0 && getSystemService(PowerManager.class).isPowerSaveMode();
        paused = on;
        Native.pause(on);
        media.pause(on);
    }

    private WallpaperColors colorsOf(String id) {
        try {
            if (!Native.isShader(id)) return WallpaperColors.fromBitmap(Files.still(this, Files.uri(id), 48, 96));
        } catch (IOException | RuntimeException e) {
            return null;
        }
        Bitmap b = Bitmap.createBitmap(48, 96, Bitmap.Config.ARGB_8888);
        return Native.picture(id, b, Cards.PICTURE_AT) ? WallpaperColors.fromBitmap(b) : null;
    }

    private final class View extends Engine {
        private long surface;
        private int width = 1, height = 1;

        @Override
        public void onCreate(SurfaceHolder holder) {
            super.onCreate(holder);
            setOffsetNotificationsEnabled(false); // it doesn't move with the pages, so don't be told
            shown.add(this);
            touch();
        }

        @Override
        public void onDestroy() {
            shown.remove(this);
            super.onDestroy();
        }

        @Override
        public void onSurfaceCreated(SurfaceHolder holder) {
            surface = Native.attach(holder.getSurface());
            if (isVisible()) onVisibilityChanged(true);
        }

        @Override
        public void onSurfaceChanged(SurfaceHolder holder, int format, int w, int h) {
            width = Math.max(1, w);
            height = Math.max(1, h);
            if (surface != 0) Native.size(surface, w, h);
        }

        @Override
        public void onSurfaceRedrawNeeded(SurfaceHolder holder) {
            if (surface != 0) Native.redraw(surface);
        }

        @Override
        public void onSurfaceDestroyed(SurfaceHolder holder) {
            if (surface == 0) return;
            media.gone(holder.getSurface());
            Native.detach(surface);
            surface = 0;
        }

        @Override
        public void onVisibilityChanged(boolean visible) {
            if (surface == 0) return;
            Native.visible(surface, visible);
            media.visible(getSurfaceHolder().getSurface(), visible);
            rate();
            change();
        }

        @Override
        public void onTouchEvent(MotionEvent e) {
            if (surface == 0) return;
            int a = e.getActionMasked();
            boolean up = a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL;
            Native.touch(surface, e.getX() / width, e.getY() / height, !up, a == MotionEvent.ACTION_DOWN);
        }

        /** The colors Android builds its own look from. */
        @Override
        public WallpaperColors onComputeColors() {
            return colors;
        }

        void changed() {
            touch();
            if (surface != 0) rate();
        }

        private void touch() {
            setTouchEventsEnabled(Native.takesTouch(Native.current()));
        }

        /** Lets the screen refresh less often while only this moves. */
        private void rate() {
            if (Build.VERSION.SDK_INT < 30) return;
            Surface s = getSurfaceHolder().getSurface();
            if (s.isValid()) s.setFrameRate(isVisible() ? media.rate() : 0, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
        }
    }
}
