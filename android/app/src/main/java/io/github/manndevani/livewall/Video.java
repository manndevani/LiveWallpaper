package io.github.manndevani.livewall;

import android.content.Context;
import android.media.MediaCodec;
import android.media.MediaCodecList;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.net.Uri;
import android.util.Log;
import android.view.Surface;

import java.io.IOException;
import java.nio.ByteBuffer;

/**
 * Plays a video over and over, without sound, on one surface at a time. Only the video track is
 * read, so its sound costs nothing. While nothing shows it, the thread sleeps; after a while it
 * gives the video chip back, which other apps may need, and picks up at the same place later.
 */
final class Video extends Thread {
    /** What the file says about itself. Width and height are as seen; turn is in degrees. */
    static final class Info {
        int width, height, turn;
        float rate;
    }

    /** The file may be fine, but this phone has nothing that plays its kind. */
    static final class NoDecoder extends IOException {
        NoDecoder(MediaFormat f) {
            super("no decoder for " + f);
        }
    }

    private static final long KEEP_MS = 10_000;        // hidden for this long: give the chip back
    private static final long LEAD_NS = 20_000_000;    // hand a frame over this early, with the time it is for
    private static final long LATE_NS = 200_000_000;   // further behind than this: don't try to catch up

    private final Context context;
    private final Uri file;
    private final boolean timed, crop;
    private final Runnable failed;

    /* Shared with the main thread, under this object's lock. */
    private Surface target;     // where to show it; null: nowhere now
    private Surface out;        // what the decoder holds
    private Surface has;        // what has a frame already
    private boolean moving, leaving, ended;
    private long step;          // the frame limit: at least this many microseconds between frames

    /* The thread's own. */
    private MediaExtractor in;
    private MediaCodec codec;
    private final MediaCodec.BufferInfo frame = new MediaCodec.BufferInfo();
    private long at;            // microseconds into the file: the last frame shown
    private long pass, length;  // when this round began, and how long the file is
    private long first, newest; // of this round, in the file's own time
    private int samples;
    private long skip;          // frames before this are only decoded, to get back to where it was
    private long base;          // System.nanoTime() of time 0; 0: not running
    private long next;          // the frame limit's schedule

    Video(Context context, Uri file, boolean direct, boolean crop, int limit, Runnable failed) {
        super("livewall-video");
        this.context = context;
        this.file = file;
        this.timed = direct;
        this.crop = crop;
        this.failed = failed;
        this.step = 1_000_000L / limit;
    }

    /** What the file holds; throws NoDecoder if this phone can't play it. */
    static Info info(Context c, Uri file) throws IOException {
        MediaExtractor x = new MediaExtractor();
        try {
            MediaFormat f = track(x, c, file);
            if (new MediaCodecList(MediaCodecList.REGULAR_CODECS).findDecoderForFormat(f) == null) throw new NoDecoder(f);
            Info i = new Info();
            i.turn = number(f, MediaFormat.KEY_ROTATION, 0);
            boolean side = i.turn % 180 != 0;
            int w = f.getInteger(MediaFormat.KEY_WIDTH), h = f.getInteger(MediaFormat.KEY_HEIGHT);
            i.width = side ? h : w;
            i.height = side ? w : h;
            i.rate = number(f, MediaFormat.KEY_FRAME_RATE, 30);
            return i;
        } catch (RuntimeException e) {
            throw new IOException(e);
        } finally {
            x.release();
        }
    }

    private static int number(MediaFormat f, String key, int or) {
        return f.containsKey(key) ? f.getInteger(key) : or;
    }

    private static MediaFormat track(MediaExtractor x, Context c, Uri file) throws IOException {
        x.setDataSource(c, file, null);
        for (int i = 0; i < x.getTrackCount(); i++) {
            MediaFormat f = x.getTrackFormat(i);
            if (!f.getString(MediaFormat.KEY_MIME).startsWith("video/")) continue;
            x.selectTrack(i);
            return f;
        }
        throw new IOException("no video in it");
    }

    /* ---- from the main thread ---- */

    /** move: play; else show one frame and stay there. */
    synchronized void show(Surface s, boolean move) {
        target = s;
        moving = move;
        notifyAll();
    }

    synchronized void limit(int fps) {
        step = 1_000_000L / fps;
    }

    /** Waits until the decoder has let go of s. */
    synchronized void leave(Surface s) {
        if (target == s) target = null;
        if (has == s) has = null; // it comes back empty
        if (out != s) return;
        leaving = true;
        notifyAll();
        waitFor(() -> out != s);
        leaving = false;
        if (has == s) has = null;
    }

    /** Stops for good, and waits until the decoder is gone. */
    synchronized void end() {
        ended = true;
        target = null;
        notifyAll();
        waitFor(() -> out == null);
    }

    private interface Check { boolean ok(); }
    private void waitFor(Check done) {
        long until = System.nanoTime() + 2_000_000_000L;
        while (!done.ok() && isAlive() && System.nanoTime() < until) nap(50);
    }

    private synchronized void nap(long ms) {
        try {
            wait(ms);
        } catch (InterruptedException e) {
            // nobody interrupts it
        }
    }

    /* ---- the thread ---- */

    @Override
    public void run() {
        int bad = 0; // failures since the last frame shown
        while (true) {
            Surface to;
            boolean idle;
            synchronized (this) {
                if (!ended && !leaving && !wanted()) {
                    base = 0;
                    nap(codec != null ? KEEP_MS : 0);
                    if (!ended && !leaving && !wanted() && codec == null) continue;
                }
                to = target;
                idle = ended || leaving || !wanted();
                if (!idle && codec == null) out = to; // from here on, leave() and end() wait for it
            }
            if (idle) {
                close();
                if (ended) return;
                continue;
            }
            try {
                if (codec == null) open(to);
                else if (out != to) {
                    codec.setOutputSurface(to);
                    synchronized (this) {
                        out = to;
                        notifyAll();
                    }
                }
                feed();
                if (take(to)) bad = 0;
            } catch (IOException | RuntimeException e) {
                // Android may take the decoder away for another app: then a new one works
                Log.w("livewall", "the video stopped", e);
                close();
                if (++bad < 3) continue;
                failed.run();
                return;
            }
        }
    }

    private boolean wanted() {
        return target != null && (moving || has != target);
    }

    private void open(Surface to) throws IOException {
        in = new MediaExtractor();
        MediaFormat f = track(in, context, file);
        codec = MediaCodec.createByCodecName(new MediaCodecList(MediaCodecList.REGULAR_CODECS).findDecoderForFormat(f));
        codec.configure(f, to, null, 0);
        codec.start();
        scale();
        in.seekTo(at, MediaExtractor.SEEK_TO_PREVIOUS_SYNC);
        skip = at;
        pass = base = next = 0;
        round();
    }

    private void round() {
        samples = 0;
        first = Long.MAX_VALUE;
        newest = 0;
    }

    private void scale() {
        codec.setVideoScalingMode(crop ? MediaCodec.VIDEO_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING : MediaCodec.VIDEO_SCALING_MODE_SCALE_TO_FIT);
    }

    private void close() {
        if (codec != null) codec.release();
        if (in != null) in.release();
        codec = null;
        in = null;
        base = 0;
        synchronized (this) {
            out = null;
            notifyAll();
        }
    }

    /** Fills the decoder's free buffers. At the end it goes on with the start, so there is no gap. */
    private void feed() throws IOException {
        for (int i; (i = codec.dequeueInputBuffer(0)) >= 0; ) {
            ByteBuffer b = codec.getInputBuffer(i);
            int n = in.readSampleData(b, 0);
            if (n < 0) {
                if (samples == 0) throw new IOException("no frames in it");
                long each = samples > 1 ? (newest - first) / (samples - 1) : 1_000_000;
                if (length == 0) length = newest + each;
                pass += length;
                round();
                in.seekTo(0, MediaExtractor.SEEK_TO_CLOSEST_SYNC);
                n = in.readSampleData(b, 0);
                if (n < 0) throw new IOException("it can't start over");
            }
            long t = in.getSampleTime();
            samples++;
            first = Math.min(first, t);
            newest = Math.max(newest, t);
            codec.queueInputBuffer(i, 0, n, pass + t, 0);
            in.advance();
        }
    }

    /** Takes a decoded frame and shows it when it is due. True if one was shown. */
    private boolean take(Surface to) {
        int i = codec.dequeueOutputBuffer(frame, 10_000);
        if (i == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) scale();
        if (i < 0) return false;
        long t = frame.presentationTimeUs;
        if (t < skip || !inLimit(t)) {
            codec.releaseOutputBuffer(i, false);
            return false;
        }
        long now = System.nanoTime();
        if (base == 0 || now - (base + t * 1000) > LATE_NS) base = now - t * 1000 + (timed ? LEAD_NS : 0);
        long due = base + t * 1000, start = timed ? due - LEAD_NS : due;
        synchronized (this) {
            long ms;
            while (!ended && !leaving && target == to && (moving || has != to) && (ms = (start - System.nanoTime()) / 1_000_000) > 0) nap(ms);
            if (ended || leaving || target != to) {
                codec.releaseOutputBuffer(i, false);
                return false;
            }
        }
        if (timed) codec.releaseOutputBuffer(i, due);
        else codec.releaseOutputBuffer(i, true);
        synchronized (this) {
            has = to;
        }
        at = length > 0 ? t % length : t;
        return true;
    }

    /**
     * The frame limit: a schedule that moves on by one step a frame, where a frame may come a quarter
     * of a step early. It may lag behind the video, but never by more than a step.
     */
    private boolean inLimit(long t) {
        long s;
        synchronized (this) {
            s = step;
        }
        if (t < next - s / 4) return false;
        next = Math.max(next + s, t);
        return true;
    }
}
