package io.github.manndevani.livewall;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Point;
import android.graphics.SurfaceTexture;
import android.graphics.drawable.AnimatedImageDrawable;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.hardware.display.DisplayManager;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import android.util.Log;
import android.view.Display;
import android.view.Surface;

import java.util.ArrayList;

/**
 * Shows one of the user's files on the wallpaper's surfaces. Used from the main thread; files are
 * opened on a thread of their own.
 *
 * A video that fills or stretches at full brightness goes from the video chip straight to the
 * surface, which costs the graphics chip nothing. Otherwise its frames pass through the engine.
 */
final class Media {
    private static final int COVER = 0, CONTAIN = 1; // fit, as in config.ini
    private static final int TRIES = 6; // after 1, 2, 4... seconds: about a minute

    private final Context context;
    private final Handler main;
    private final Runnable changed; // what is shown has: a file has opened, or can't be
    private final Runnable again = this::again;
    private final ArrayList<Surface> visible = new ArrayList<>(); // the last one appeared last
    private Handler work;
    private String shown;       // the file, or null
    private String last;        // the wallpaper, whichever kind
    private Object turn;        // changes with each file: what was started for an earlier one is dropped
    private boolean paused;
    private boolean missing;    // the file couldn't be opened, and a built-in one is shown for it
    private int tries;
    private Gif gif;
    private Video video;
    private Video.Info info;
    private boolean direct;
    private SurfaceTexture texture; // where the frames pass through, if not direct
    private Surface through;

    /** The frame limit as a number; 0 in config.ini is the fastest this screen can show. */
    private int limit() {
        int set = Native.get("fps");
        if (set > 0) return set;
        float most = 60;
        Display d = context.getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY);
        if (d != null) for (Display.Mode m : d.getSupportedModes()) most = Math.max(most, m.getRefreshRate());
        return (int) Math.ceil(most);
    }

    Media(Context context, Handler main, Runnable changed) {
        this.context = context;
        this.main = main;
        this.changed = changed;
    }

    /** config.ini has changed, or this is the start. Tells the engine, too. */
    void reload() {
        String id = Native.current();
        String file = Native.isShader(id) ? null : id; // shaders are the engine's
        if (file != null && file.equals(shown)) {
            if (video != null && direct != canBeDirect()) {
                stopVideo();
                Native.reload();
                startVideo();
                return;
            }
            Native.reload();
            if (video != null) video.limit(limit());
            if (gif != null) gif.limit = limit();
            return;
        }
        if (!id.equals(last)) Native.keep(true);
        last = id;
        stop();
        Native.reload();
        shown = file;
        if (file != null) open(Files.uri(file));
    }

    void visible(Surface s, boolean on) {
        visible.remove(s);
        if (on) visible.add(s);
        play();
        if (on && missing) again();
    }

    /** The surface is about to go: nothing may use it after this. */
    void gone(Surface s) {
        visible.remove(s);
        play();
        if (video != null) video.leave(s);
    }

    void pause(boolean on) {
        paused = on;
        play();
    }

    /** Frames a second of what is shown, for Android to choose the screen's rate; 0: doesn't move. */
    float rate() {
        if (shown == null || missing) return limit();
        return video != null ? Math.min(info.rate, limit()) : 0;
    }

    boolean missing() {
        return missing;
    }

    void stop() {
        turn();
        main.removeCallbacks(again);
        missing = false;
        tries = 0;
        if (gif != null) gif.stop();
        gif = null;
        stopVideo();
        info = null;
        shown = null;
    }

    private synchronized void turn() {
        turn = new Object();
    }

    private void play() {
        boolean on = !visible.isEmpty();
        if (gif != null) gif.play(on && !paused);
        if (video != null) video.show(!on ? null : direct ? visible.get(visible.size() - 1) : through, !paused);
    }

    private void open(Uri file) {
        if (work == null) {
            HandlerThread t = new HandlerThread("livewall-files");
            t.start();
            work = new Handler(t.getLooper());
        }
        Object mine = turn;
        Point size = new Point();
        context.getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY).getRealSize(size);
        work.post(() -> {
            try {
                if (Files.isVideo(context, file)) {
                    Video.Info i = Video.info(context, file);
                    main.post(() -> {
                        if (mine != turn) return;
                        info = i;
                        startVideo();
                        opened(mine);
                    });
                    return;
                }
                Drawable d = Files.decode(context, file, size.x, size.y, true);
                if (d instanceof AnimatedImageDrawable) {
                    Gif g = new Gif((AnimatedImageDrawable) d, mine);
                    main.post(() -> {
                        if (mine != turn) return;
                        gif = g;
                        play();
                        opened(mine);
                    });
                    g.draw(); // its first frame, also while paused
                } else {
                    Bitmap b = ((BitmapDrawable) d).getBitmap();
                    image(b, mine);
                    b.recycle(); // the engine has it now
                    main.post(() -> opened(mine));
                }
            } catch (Exception | OutOfMemoryError e) { // gone, damaged, or not allowed any more
                Log.w("livewall", "can't show " + file, e);
                main.post(() -> failed(mine));
            }
        });
    }

    private void opened(Object mine) {
        if (mine != turn) return;
        missing = false;
        changed.run();
    }

    /**
     * Shows a built-in wallpaper instead. The file may come back: after the phone has started, the
     * wallpaper runs some seconds before the storage is there. So it is tried again, a few times
     * and then whenever the wallpaper comes into view.
     */
    private void failed(Object mine) {
        if (mine != turn) return;
        String file = shown;
        boolean before = missing;
        int n = tries;
        stop();
        shown = file;
        missing = true;
        tries = n + 1;
        if (!before) Native.fallBack();
        if (n < TRIES) main.postDelayed(again, 1000L << n);
        else if (Native.changeIn() >= 0) Native.advance(file); // it changes by itself: on to the next
        changed.run();
    }

    private void again() {
        main.removeCallbacks(again);
        if (visible.isEmpty()) return; // visible() asks again
        turn(); // an earlier try may still be running
        open(Files.uri(shown));
    }

    private synchronized boolean image(Bitmap b, Object mine) {
        if (mine != turn) return false;
        Native.image(b);
        return true;
    }

    /* ---- videos ---- */

    private boolean canBeDirect() {
        int fit = Native.get("fit");
        // the video chip's own cropping doesn't work on a video that is stored turned
        return Native.get("brightness") == 100 && fit != CONTAIN && (fit != COVER || info.turn == 0);
    }

    private void startVideo() {
        Object mine = turn;
        direct = canBeDirect();
        if (direct) {
            Native.keep(false);
            Native.stepAside();
        } else {
            texture = new SurfaceTexture(false);
            texture.setOnFrameAvailableListener(t -> Native.videoFrame(), work);
            Native.video(texture, info.width, info.height);
            through = new Surface(texture);
        }
        video = new Video(context, Files.uri(shown), direct, Native.get("fit") == COVER, limit(),
                () -> main.post(() -> failed(mine)));
        video.start();
        play();
    }

    private void stopVideo() {
        if (video != null) video.end();
        video = null;
        if (texture == null) return;
        Native.stepAside();
        through.release();
        texture.release();
        texture = null;
        through = null;
    }

    /* ---- GIFs and other pictures that move: drawn here, frame by frame, when each is due ---- */

    private final class Gif implements Drawable.Callback {
        volatile int limit = limit();
        private final AnimatedImageDrawable drawable;
        private final Object mine;
        private final Bitmap frame;
        private final Canvas canvas;
        private final Runnable draw = this::draw;
        private boolean on, due, asked, over; // on the files' thread
        private long last;

        Gif(AnimatedImageDrawable d, Object mine) {
            drawable = d;
            this.mine = mine;
            frame = Bitmap.createBitmap(d.getIntrinsicWidth(), d.getIntrinsicHeight(), Bitmap.Config.ARGB_8888);
            canvas = new Canvas(frame);
            d.setBounds(0, 0, frame.getWidth(), frame.getHeight());
            d.setRepeatCount(AnimatedImageDrawable.REPEAT_INFINITE);
            d.setCallback(this);
            d.start();
        }

        void play(boolean now) {
            work.post(() -> {
                on = now;
                if (on && due) draw();
            });
        }

        void stop() {
            work.post(() -> {
                on = due = false;
                over = true;
                drawable.setCallback(null);
                drawable.stop();
                work.removeCallbacks(draw);
            });
        }

        /** Draws the frame it is at; the drawable then says when the next one is due. */
        void draw() {
            due = asked = false;
            last = SystemClock.uptimeMillis();
            frame.eraseColor(0);
            drawable.draw(canvas);
            image(frame, mine);
            if (asked || due || over) return;
            // about once a round it names no time for the next frame: ask again soon, it keeps its own clock
            if (drawable.isRunning()) invalidateDrawable(drawable);
            else drawable.start();
        }

        @Override
        public void invalidateDrawable(Drawable d) {
            work.removeCallbacks(draw);
            due = true;
            if (on) work.postAtTime(draw, last + 1000 / limit);
        }

        @Override
        public void scheduleDrawable(Drawable d, Runnable what, long when) {
            asked = true;
            work.removeCallbacks(what);
            work.postAtTime(what, when);
        }

        @Override
        public void unscheduleDrawable(Drawable d, Runnable what) {
            work.removeCallbacks(what);
        }
    }
}
