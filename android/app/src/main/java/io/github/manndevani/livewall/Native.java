package io.github.manndevani.livewall;

import android.content.Context;
import android.graphics.Bitmap;
import android.view.Surface;

import java.io.File;

/** The engine (engine.c). Wallpapers are numbered as in linux/config.c. */
final class Native {
    /** Where config.ini is. */
    static File folder;
    private static boolean started;

    private Native() {}

    static synchronized void init(Context c) {
        if (started) return;
        System.loadLibrary("livewall");
        folder = new File(c.getFilesDir(), "livewall");
        folder.mkdirs();
        start(c.getFilesDir().getPath());
        started = true;
    }

    private static native void start(String dir);
    static native long attach(Surface surface);
    static native void detach(long s);
    static native void size(long s, int width, int height);
    static native void visible(long s, boolean on);
    static native void redraw(long s);
    /** x and y: parts of the surface, 0 to 1. first: the finger just came down. */
    static native void touch(long s, float x, float y, boolean down, boolean first);

    static native int count();
    static native String id(int i);
    static native String name(int i);
    static native boolean interactive(int i);
    static native int fps();
    static native int chosen();
    static native void choose(int i);
    /** config.ini has changed. */
    static native void reload();
    static native boolean picture(int i, Bitmap into, double seconds);
}
