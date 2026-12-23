package io.github.manndevani.livewall;

import android.app.Activity;
import android.app.WallpaperInfo;
import android.app.WallpaperManager;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Bundle;
import android.view.ContextMenu;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.GridView;
import android.widget.ImageView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;
import java.util.ArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** The wallpapers, the user's own among them, and the button that makes livewall the phone's wallpaper. */
public final class MainActivity extends Activity {
    static final double PICTURE_AT = 9; // seconds in: the moment livewall -snapshot shows
    private static final int PICTURE_W = 360, PICTURE_H = 480, PICK = 1;

    private static final class Item {
        String id, name = "";
        int kind;
        Bitmap picture;
    }

    private final ArrayList<Item> items = new ArrayList<>();
    private final BaseAdapter adapter = new Cards();
    private final ExecutorService work = Executors.newSingleThreadExecutor();
    private GridView grid;
    private Button use;
    private TextView hint;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Native.init(this);
        setContentView(R.layout.main);
        Ui.keepClearOfBars(findViewById(R.id.root));
        grid = findViewById(R.id.grid);
        use = findViewById(R.id.use);
        hint = findViewById(R.id.hint);

        for (int i = 0; i < Native.count(); i++) {
            Item c = item(Native.id(i), Native.interactive(i) ? R.string.kind_touch : R.string.kind_animated);
            c.name = Native.name(i);
        }
        for (String id : Native.library()) item(id, R.string.kind_picture);
        grid.setAdapter(adapter);
        grid.setOnItemClickListener((g, v, i, id) -> Native.choose(items.get(i).id));
        registerForContextMenu(grid);
        mark();

        use.setOnClickListener(v -> preview());
        findViewById(R.id.add).setOnClickListener(v -> pick());
        findViewById(R.id.settings).setOnClickListener(v -> startActivity(new Intent(this, SettingsActivity.class)));
    }

    @Override
    protected void onDestroy() {
        work.shutdownNow();
        super.onDestroy();
    }

    @Override
    protected void onResume() {
        super.onResume();
        WallpaperInfo now = getSystemService(WallpaperManager.class).getWallpaperInfo();
        boolean ours = now != null && now.getPackageName().equals(getPackageName());
        use.setVisibility(ours ? View.GONE : View.VISIBLE);
        hint.setText(ours ? R.string.hint_in_use : R.string.hint_choose);
        mark();
    }

    /** A new item; its picture and name follow. */
    private Item item(String id, int kind) {
        Item c = new Item();
        c.id = id;
        c.kind = kind;
        items.add(c);
        work.execute(() -> {
            int i = Native.builtin(id);
            Bitmap b = null;
            String name = c.name;
            int what = kind;
            if (i >= 0) {
                b = Bitmap.createBitmap(PICTURE_W, PICTURE_H, Bitmap.Config.ARGB_8888);
                if (!Native.picture(i, b, PICTURE_AT)) b = null;
            } else {
                Uri file = Uri.parse(id);
                name = Files.name(this, file);
                try {
                    b = Files.still(this, file, PICTURE_W, PICTURE_H);
                    if (Files.isVideo(this, file)) what = R.string.kind_video;
                } catch (IOException | RuntimeException e) {
                    what = R.string.kind_gone;
                }
            }
            Bitmap picture = b;
            String called = name;
            int found = what;
            runOnUiThread(() -> {
                c.picture = picture;
                c.name = called;
                c.kind = found;
                adapter.notifyDataSetChanged();
            });
        });
        return c;
    }

    private void mark() {
        String now = Native.current();
        for (int i = 0; i < items.size(); i++) grid.setItemChecked(i, items.get(i).id.equals(now));
    }

    /* ---- the user's files ---- */

    private void pick() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE)
                .setType("*/*")
                .putExtra(Intent.EXTRA_MIME_TYPES, new String[] {"video/*", "image/*"})
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        try {
            startActivityForResult(i, PICK);
        } catch (ActivityNotFoundException e) {
            say(R.string.no_picker);
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != PICK || result != RESULT_OK || data == null) return;
        ArrayList<Uri> files = new ArrayList<>();
        ClipData many = data.getClipData();
        for (int i = 0; many != null && i < many.getItemCount(); i++) files.add(many.getItemAt(i).getUri());
        if (many == null && data.getData() != null) files.add(data.getData());
        work.execute(() -> {
            String first = null;
            int problem = 0;
            for (Uri file : files) {
                String id = file.toString();
                try {
                    if (Files.isVideo(this, file)) Video.info(this, file);
                    else Files.still(this, file, 64, 64);
                    getContentResolver().takePersistableUriPermission(file, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (IOException | RuntimeException e) {
                    problem = R.string.cant_open;
                    continue;
                }
                if (!Native.add(id)) {
                    forget(file);
                    problem = R.string.full;
                    break;
                }
                if (first == null) first = id;
            }
            String show = first;
            int say = problem;
            runOnUiThread(() -> {
                if (say != 0) say(say);
                if (show == null) return;
                Native.choose(show);
                for (String id : Native.library()) if (find(id) < 0) item(id, R.string.kind_picture);
                adapter.notifyDataSetChanged();
                mark();
                grid.smoothScrollToPosition(find(show));
            });
        });
    }

    private int find(String id) {
        for (int i = 0; i < items.size(); i++) if (items.get(i).id.equals(id)) return i;
        return -1;
    }

    private void forget(Uri file) {
        try {
            getContentResolver().releasePersistableUriPermission(file, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            // it was gone already
        }
    }

    @Override
    public void onCreateContextMenu(ContextMenu menu, View v, ContextMenu.ContextMenuInfo info) {
        Item c = items.get(((AdapterView.AdapterContextMenuInfo) info).position);
        if (Native.builtin(c.id) >= 0) return; // no menu: these are always there
        menu.setHeaderTitle(c.name);
        menu.add(R.string.remove);
    }

    @Override
    public boolean onContextItemSelected(MenuItem item) {
        Item c = items.remove(((AdapterView.AdapterContextMenuInfo) item.getMenuInfo()).position);
        Native.remove(c.id);
        forget(Uri.parse(c.id));
        adapter.notifyDataSetChanged();
        mark();
        return true;
    }

    /* ---- making it the wallpaper ---- */

    /** Only the user can make an app the wallpaper: Android shows it and asks. */
    private void preview() {
        Intent i = new Intent(WallpaperManager.ACTION_CHANGE_LIVE_WALLPAPER)
                .putExtra(WallpaperManager.EXTRA_LIVE_WALLPAPER_COMPONENT, new ComponentName(this, LiveWallpaper.class));
        try {
            startActivity(i);
        } catch (ActivityNotFoundException e) {
            try {
                startActivity(new Intent(WallpaperManager.ACTION_LIVE_WALLPAPER_CHOOSER));
            } catch (ActivityNotFoundException none) {
                say(R.string.no_live_wallpapers);
            }
        }
    }

    private void say(int text) {
        Toast.makeText(this, text, Toast.LENGTH_LONG).show();
    }

    private final class Cards extends BaseAdapter {
        @Override public int getCount() { return items.size(); }
        @Override public Object getItem(int i) { return items.get(i); }
        @Override public long getItemId(int i) { return i; }

        @Override
        public View getView(int i, View old, ViewGroup parent) {
            View v = old != null ? old : getLayoutInflater().inflate(R.layout.card, parent, false);
            Item c = items.get(i);
            v.<ImageView>findViewById(R.id.picture).setImageBitmap(c.picture);
            v.<TextView>findViewById(R.id.name).setText(c.name);
            v.<TextView>findViewById(R.id.kind).setText(c.kind);
            return v;
        }
    }
}
