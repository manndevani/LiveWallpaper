package io.github.manndevani.livewall;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.WallpaperInfo;
import android.app.WallpaperManager;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.view.ContextMenu;
import android.view.MenuItem;
import android.view.View;
import android.widget.AdapterView;
import android.widget.Button;
import android.widget.GridView;
import android.widget.TextView;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** The wallpapers, the user's own among them, and the button that makes livewall the phone's wallpaper. */
public final class MainActivity extends Activity {
    private static final int PICK = 1;

    private Cards cards;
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

        cards = new Cards(this);
        for (int i = 0; i < Native.count(); i++) add(Native.id(i));
        for (String id : Native.library()) add(id);
        grid.setAdapter(cards);
        grid.setOnItemClickListener((g, v, i, id) -> Native.choose(cards.items.get(i).id));
        registerForContextMenu(grid);

        use.setOnClickListener(v -> preview());
        findViewById(R.id.add).setOnClickListener(v -> pick());
        findViewById(R.id.gallery).setOnClickListener(v -> startActivity(new Intent(this, GalleryActivity.class)));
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
        refresh();
    }

    /** A new card; its picture and name follow. */
    private void add(String id) {
        Cards.Item c = new Cards.Item();
        c.id = id;
        if (Native.builtin(id) < 0) c.hold = getText(R.string.remove);
        cards.items.add(c);
        work.execute(() -> {
            Cards.Item found = Cards.read(this, id, Cards.PICTURE_W, Cards.PICTURE_H);
            runOnUiThread(() -> {
                c.picture = found.picture;
                c.name = found.name;
                c.kind = found.kind;
                cards.notifyDataSetChanged();
            });
        });
    }

    /** Shows what was added since, and which one is chosen. */
    private void refresh() {
        int before = cards.items.size();
        for (String id : Native.library()) if (cards.find(id) < 0) add(id);
        cards.notifyDataSetChanged();
        String now = Native.current();
        for (int i = 0; i < cards.items.size(); i++) grid.setItemChecked(i, cards.items.get(i).id.equals(now));
        if (cards.items.size() > before) grid.smoothScrollToPosition(cards.find(now));
    }

    /* ---- the user's files ---- */

    private void pick() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE)
                .setType("*/*")
                .putExtra(Intent.EXTRA_MIME_TYPES, new String[] {"video/*", "image/*", "text/*", "application/octet-stream"})
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        try {
            startActivityForResult(i, PICK);
        } catch (ActivityNotFoundException e) {
            Ui.say(this, R.string.no_picker);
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
            StringBuilder why = new StringBuilder(); // a line for each file that can't be used
            boolean full = false;
            for (Uri file : files) {
                String id = file.toString();
                boolean shader = Files.isShader(this, file);
                try {
                    if (shader) {
                        id = Files.keepShader(this, file);
                        byte[] wrong = Native.check(id);
                        if (wrong != null) {
                            Files.drop(this, id);
                            why.append(getString(R.string.shader_wrong, Files.name(this, file), new String(wrong, StandardCharsets.UTF_8))).append('\n');
                            continue;
                        }
                    } else {
                        if (Files.isVideo(this, file)) Video.info(this, file);
                        else Files.still(this, file, 64, 64);
                        getContentResolver().takePersistableUriPermission(file, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    }
                } catch (IOException | RuntimeException e) {
                    int say = e instanceof Video.NoDecoder ? R.string.cant_play : R.string.cant_open;
                    why.append(getString(say, Files.fullName(this, file))).append('\n');
                    continue;
                }
                if (!Native.add(id)) {
                    Files.drop(this, id);
                    full = true;
                    break;
                }
                if (first == null) first = id;
            }
            if (full) why.append(getString(R.string.full));
            String show = first, wrong = why.toString().trim();
            runOnUiThread(() -> {
                if (isDestroyed()) return;
                if (!wrong.isEmpty()) new AlertDialog.Builder(this).setMessage(wrong).setPositiveButton(android.R.string.ok, null).show();
                if (show == null) return;
                Native.choose(show);
                refresh();
            });
        });
    }

    @Override
    public void onCreateContextMenu(ContextMenu menu, View v, ContextMenu.ContextMenuInfo info) {
        Cards.Item c = cards.items.get(((AdapterView.AdapterContextMenuInfo) info).position);
        if (Native.builtin(c.id) >= 0) return; // no menu: these are always there
        menu.setHeaderTitle(c.name);
        menu.add(R.string.remove);
    }

    @Override
    public boolean onContextItemSelected(MenuItem item) {
        Cards.Item c = cards.items.remove(((AdapterView.AdapterContextMenuInfo) item.getMenuInfo()).position);
        Native.remove(c.id);
        Files.drop(this, c.id);
        refresh();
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
                Ui.say(this, R.string.no_live_wallpapers);
            }
        }
    }
}
