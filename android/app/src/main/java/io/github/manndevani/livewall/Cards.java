package io.github.manndevani.livewall;

import android.app.Activity;
import android.content.Context;
import android.graphics.Bitmap;
import android.net.Uri;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.ImageView;
import android.widget.TextView;

import java.io.IOException;
import java.util.ArrayList;

/** Wallpapers as cards in a grid: a picture, a name and what kind it is. */
final class Cards extends BaseAdapter {
    static final double PICTURE_AT = 9; // seconds in: the moment livewall -snapshot shows
    static final int PICTURE_W = 360, PICTURE_H = 480;

    static final class Item {
        String id, name = "", kind = "";
        CharSequence hold; // what pressing and holding its card does; null: nothing
        Bitmap picture;
    }

    final ArrayList<Item> items = new ArrayList<>();
    private final Activity activity;

    Cards(Activity a) {
        activity = a;
    }

    /** The wallpaper's name, kind and picture. Not on the main thread. */
    static Item read(Context c, String id, int w, int h) {
        Item i = new Item();
        i.id = id;
        Uri file = Files.uri(id);
        int own = Native.builtin(id), kind;
        i.name = own >= 0 ? Native.name(own) : Files.name(c, file);
        if (Native.isShader(id)) {
            kind = own >= 0 && Native.takesTouch(id) ? R.string.kind_touch : R.string.kind_animated;
            i.picture = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
            if (!Native.picture(id, i.picture, PICTURE_AT)) {
                i.picture = null;
                kind = R.string.kind_broken;
            }
        } else {
            try {
                i.picture = Files.still(c, file, w, h);
                kind = Files.isVideo(c, file) ? R.string.kind_video : R.string.kind_picture;
            } catch (IOException | RuntimeException e) {
                kind = R.string.kind_gone;
            }
        }
        i.kind = c.getString(kind);
        return i;
    }

    int find(String id) {
        for (int i = 0; i < items.size(); i++) if (items.get(i).id.equals(id)) return i;
        return -1;
    }

    @Override public int getCount() { return items.size(); }
    @Override public Object getItem(int i) { return items.get(i); }
    @Override public long getItemId(int i) { return i; }

    @Override
    public View getView(int i, View old, ViewGroup parent) {
        Card v = (Card) (old != null ? old : activity.getLayoutInflater().inflate(R.layout.card, parent, false));
        Item c = items.get(i);
        v.setHold(c.hold);
        v.<ImageView>findViewById(R.id.picture).setImageBitmap(c.picture);
        v.<TextView>findViewById(R.id.name).setText(c.name);
        v.<TextView>findViewById(R.id.kind).setText(c.kind);
        return v;
    }
}
