package io.github.manndevani.livewall;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.ImageDecoder;
import android.graphics.drawable.Drawable;
import android.media.MediaMetadataRetriever;
import android.net.Uri;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import java.util.Locale;

/**
 * The user's own files. Videos and pictures stay where they are and are reached through Android's
 * file picker (content://…); shaders and what comes from the gallery are kept in our folder (a
 * path). Not on the main thread.
 */
final class Files {
    private Files() {}

    static Uri uri(String id) {
        return id.startsWith("/") ? Uri.fromFile(new File(id)) : Uri.parse(id);
    }

    static boolean isVideo(Context c, Uri file) {
        if ("file".equals(file.getScheme())) return file.getPath().endsWith(".mp4");
        String type = c.getContentResolver().getType(file);
        return type != null && type.startsWith("video/");
    }

    /** Its name without the ending; "" if Android doesn't say. */
    static String name(Context c, Uri file) {
        return fullName(c, file).replaceFirst("\\.txt$", "").replaceFirst("\\.[^.]{1,5}$", "");
    }

    /** Its name with the ending. */
    static String fullName(Context c, Uri file) {
        if ("file".equals(file.getScheme())) return file.getLastPathSegment();
        try (Cursor q = c.getContentResolver().query(file, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (q != null && q.moveToFirst() && q.getString(0) != null) return q.getString(0);
        } catch (RuntimeException e) {
            // the file or its app is gone
        }
        return "";
    }

    /** By its name; some apps add .txt to what they save. */
    static boolean isShader(Context c, Uri file) {
        return fullName(c, file).toLowerCase(Locale.ROOT).matches(".*\\.(hlsl|fx|glsl|frag)(\\.txt)?");
    }

    /** Copies a shader into our folder, as the engine needs a file with its ending. Returns its path. */
    static String keepShader(Context c, Uri file) throws IOException {
        byte[] text = new byte[SHADER_MAX + 1];
        int n = 0;
        try (InputStream in = c.getContentResolver().openInputStream(file)) {
            if (in == null) throw new IOException("empty");
            for (int r; n < text.length && (r = in.read(text, n, text.length - n)) > 0; ) n += r;
        }
        if (n == 0 || n > SHADER_MAX) throw new IOException("not a shader");
        text = Arrays.copyOf(text, n);
        String full = fullName(c, file).replaceFirst("(?i)\\.txt$", "");
        String ending = full.substring(full.lastIndexOf('.')).toLowerCase(Locale.ROOT);
        String name = name(c, file).replaceAll("[^\\p{L}\\p{N} _'-]", "").trim();
        if (name.isEmpty()) name = "Shader";
        if (name.length() > 40) name = name.substring(0, 40).trim();
        File folder = new File(Native.folder, "shaders"), to = new File(folder, name + ending);
        for (int i = 2; to.exists() && !Arrays.equals(java.nio.file.Files.readAllBytes(to.toPath()), text); i++) to = new File(folder, name + " " + i + ending);
        Gallery.write(to, text);
        return to.getPath();
    }

    /** It is no longer in the library: gives back the access to it, or deletes our copy. */
    static void drop(Context c, String id) {
        if (id.startsWith(Native.folder.getPath() + "/")) {
            new File(id).delete();
            return;
        }
        try {
            c.getContentResolver().releasePersistableUriPermission(Uri.parse(id), Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            // it was gone already, or never ours to keep
        }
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

    private static final int SHADER_MAX = 1 << 20; // as shader_load (gl.c)
    private static final float MAX = 4096; // every phone's graphics can hold this
}
