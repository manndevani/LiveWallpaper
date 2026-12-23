package io.github.manndevani.livewall;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.ImageDecoder;
import android.graphics.drawable.Drawable;
import android.media.MediaMetadataRetriever;
import android.net.Uri;
import android.provider.OpenableColumns;

import java.io.IOException;

/** The user's own files, reached through Android's file picker (content://…). Not on the main thread. */
final class Files {
    private Files() {}

    static boolean isVideo(Context c, Uri file) {
        String type = c.getContentResolver().getType(file);
        return type != null && type.startsWith("video/");
    }

    /** Its name without the ending; "" if Android doesn't say. */
    static String name(Context c, Uri file) {
        try (Cursor q = c.getContentResolver().query(file, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (q != null && q.moveToFirst() && q.getString(0) != null) return q.getString(0).replaceFirst("\\.[^.]{1,5}$", "");
        } catch (RuntimeException e) {
            // the file or its app is gone
        }
        return "";
    }

    /**
     * A picture or GIF, decoded no larger than it takes to cover w x h.
     * turned: also h x w, for a phone that is turned.
     */
    static Drawable decode(Context c, Uri file, int w, int h, boolean turned) throws IOException {
        return ImageDecoder.decodeDrawable(source(c, file), (d, info, s) -> fit(d, info, w, h, turned));
    }

    /** A small still of it. */
    static Bitmap still(Context c, Uri file, int w, int h) throws IOException {
        if (!isVideo(c, file)) return ImageDecoder.decodeBitmap(source(c, file), (d, info, s) -> fit(d, info, w, h, false));
        MediaMetadataRetriever r = new MediaMetadataRetriever();
        try {
            r.setDataSource(c, file);
            Bitmap b = r.getScaledFrameAtTime(0, MediaMetadataRetriever.OPTION_CLOSEST_SYNC, w * 2, h * 2);
            if (b == null) throw new IOException("no frame");
            return b;
        } catch (RuntimeException e) {
            throw new IOException(e);
        } finally {
            r.release();
        }
    }

    private static ImageDecoder.Source source(Context c, Uri file) {
        ContentResolver r = c.getContentResolver();
        return ImageDecoder.createSource(r, file);
    }

    private static void fit(ImageDecoder d, ImageDecoder.ImageInfo info, int w, int h, boolean turned) {
        float iw = info.getSize().getWidth(), ih = info.getSize().getHeight();
        float k = Math.max(w / iw, h / ih);
        if (turned) k = Math.max(k, Math.max(h / iw, w / ih));
        k = Math.min(k, Math.min(1, MAX / Math.max(iw, ih)));
        d.setTargetSize(Math.max(1, Math.round(iw * k)), Math.max(1, Math.round(ih * k)));
        d.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE); // its pixels are read here
        d.setOnPartialImageListener(e -> true); // a damaged file: show what there is
    }

    private static final float MAX = 4096; // every phone's graphics can hold this
}
