package io.github.manndevani.livewall;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.SurfaceTexture;
import android.view.Surface;

import java.io.File;

/** The engine (engine.c). The animated wallpapers are numbered as in linux/config.c. */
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
        Report.watch();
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

    /** config.ini has changed. */
    static native void reload();
    /** Shows an animated wallpaper, because the user's file can't be shown. */
    static native void fallBack();
    /** Lets go of every surface, so a video can be sent to one directly. */
    static native void stepAside();
    /** Another wallpaper comes next: keeps what is on the screen, to fade from; false: lets it go, it can't fade. */
    static native void keep(boolean on);
    static native void pause(boolean on);
    /** Shows this picture; again for each frame of a GIF. */
    static native void image(Bitmap b);
    /** Shows what arrives in this texture, at this size as seen; videoFrame() at each arrival. */
    static native void video(SurfaceTexture t, int width, int height);
    static native void videoFrame();

    static native int count();
    static native String id(int i);
    static native String name(int i);
    /** Drawn here: an animated wallpaper of ours, or a shader file. */
    static native boolean isShader(String id);
    static native boolean takesTouch(String id);

    /** A setting that is a number, or 0 and 1, by its name in config.ini. */
    static native int get(String key);
    static native void set(String key, int value);
    /** The chosen wallpaper: one of the ids above, or one of the user's files (content://…, or a path in our folder). */
    static native String current();
    static native void choose(String id);
    /** The user's files. */
    static native String[] library();
    static native boolean add(String id);
    static native void remove(String id);

    /** The wallpapers it changes through by itself. */
    static native String[] changing();
    static native boolean include(String id, boolean on);
    /** Seconds until the next change, or -1. */
    static native int changeIn();
    static native void advance(String showing);

    /** The number of an animated wallpaper of ours, or -1 for a file. */
    static int builtin(String id) {
        for (int i = 0; i < count(); i++) if (id(i).equals(id)) return i;
        return -1;
    }

    static native boolean picture(String shader, Bitmap into, double seconds);
    /** Why this phone can't show the shader file, or null. */
    static native byte[] check(String shader);
}
