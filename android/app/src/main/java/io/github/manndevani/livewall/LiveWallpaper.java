package io.github.manndevani.livewall;

import android.app.WallpaperColors;
import android.graphics.Bitmap;
import android.os.Build;
import android.os.FileObserver;
import android.os.Handler;
import android.os.Looper;
import android.service.wallpaper.WallpaperService;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;

import java.util.ArrayList;

/**
 * Hands Android's surfaces to the engine (Native). Everything here runs on the main thread. The
 * app's window is a process of its own, so nothing it loads stays in this one; it changes
 * config.ini, and this follows the file.
 */
public final class LiveWallpaper extends WallpaperService {
    private final ArrayList<View> shown = new ArrayList<>();
    private final Handler main = new Handler(Looper.getMainLooper());
    private FileObserver settings; // kept: it stops when nothing holds it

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
    }

    @Override
    public void onDestroy() {
        settings.stopWatching();
        super.onDestroy();
    }

    @Override
    public Engine onCreateEngine() {
        return new View();
    }

    private void changed() {
        Native.reload();
        for (View v : shown) v.changed();
    }

    private final class View extends Engine {
        private long surface;
        private int width = 1, height = 1;

        @Override
        public void onCreate(SurfaceHolder holder) {
            super.onCreate(holder);
            setOffsetNotificationsEnabled(false); // it doesn't move with the pages, so don't be told
            shown.add(this);
            setTouchEventsEnabled(Native.interactive(Native.chosen()));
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
            if (surface != 0) Native.detach(surface);
            surface = 0;
        }

        @Override
        public void onVisibilityChanged(boolean visible) {
            if (surface == 0) return;
            if (Build.VERSION.SDK_INT >= 30) { // lets the screen refresh less often while only this moves
                Surface s = getSurfaceHolder().getSurface();
                if (s.isValid()) s.setFrameRate(visible ? Native.fps() : 0, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
            }
            Native.visible(surface, visible);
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
            Bitmap b = Bitmap.createBitmap(48, 96, Bitmap.Config.ARGB_8888);
            return Native.picture(Native.chosen(), b, MainActivity.PICTURE_AT) ? WallpaperColors.fromBitmap(b) : null;
        }

        void changed() {
            setTouchEventsEnabled(Native.interactive(Native.chosen()));
            notifyColorsChanged();
        }
    }
}
