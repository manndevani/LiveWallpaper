package io.github.manndevani.livewall;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.view.ContextMenu;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.widget.AdapterView;
import android.widget.Button;
import android.widget.GridView;
import android.widget.TextView;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Wallpapers other people made. Nothing is fetched before this screen is opened. */
public final class GalleryActivity extends Activity {
    private final ExecutorService work = Executors.newSingleThreadExecutor(), pictures = Executors.newSingleThreadExecutor();
    private static final int REPORT = 1, HIDE_AUTHOR = 2;
    private List<Gallery.Item> all = Collections.emptyList(), list = all; // list: what isn't hidden, as the cards show it
    private Gallery gallery;
    private Cards cards;
    private TextView state;
    private View retry;
    private Button unhide;
    private boolean busy;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        Native.init(this);
        setContentView(R.layout.gallery);
        Ui.keepClearOfBars(findViewById(R.id.root));
        gallery = new Gallery(new File(Native.folder, "gallery"), new File(getCacheDir(), "gallery"));
        cards = new Cards(this);
        state = findViewById(R.id.state);
        retry = findViewById(R.id.retry);
        GridView grid = findViewById(R.id.grid);
        grid.setAdapter(cards);
        grid.setOnItemClickListener((g, v, i, id) -> install(i));
        registerForContextMenu(grid);
        retry.setOnClickListener(v -> load());
        unhide = findViewById(R.id.unhide);
        unhide.setOnClickListener(v -> hide(Collections.emptySet()));
        findViewById(R.id.share).setOnClickListener(v -> Ui.open(this, Uri.parse(Gallery.SHARE)));
        load();
    }

    @Override
    protected void onDestroy() {
        work.shutdownNow();
        pictures.shutdownNow();
        super.onDestroy();
    }

    private void state(int text, boolean again) {
        state.setVisibility(text != 0 ? View.VISIBLE : View.GONE);
        if (text != 0) state.setText(text);
        retry.setVisibility(again ? View.VISIBLE : View.GONE);
    }

    private void load() {
        state(R.string.gallery_loading, false);
        work.execute(() -> {
            List<Gallery.Item> found = null;
            int problem = 0;
            try {
                found = gallery.list();
            } catch (IOException e) {
                Log.w("livewall", "the gallery", e);
                problem = e instanceof Gallery.Untrusted ? R.string.gallery_untrusted : R.string.gallery_unreached;
            }
            List<Gallery.Item> l = found;
            int say = problem;
            runOnUiThread(() -> {
                state(say, say != 0);
                if (l != null) show(l);
            });
        });
    }

    private void show(List<Gallery.Item> l) {
        Set<String> hidden = gallery.hidden();
        all = l;
        list = new ArrayList<>();
        cards.items.clear();
        unhide.setVisibility(hidden.isEmpty() ? View.GONE : View.VISIBLE);
        for (Gallery.Item it : l) {
            if (hidden.contains(Gallery.line(it)) || hidden.contains(Gallery.lineOfAuthor(it))) continue;
            list.add(it);
            Cards.Item c = new Cards.Item();
            c.id = it.id;
            c.name = it.name;
            c.hold = getText(R.string.gallery_hold);
            c.kind = about(it);
            cards.items.add(c);
            pictures.execute(() -> {
                try {
                    Bitmap b = BitmapFactory.decodeFile(gallery.preview(it).getPath());
                    runOnUiThread(() -> {
                        c.picture = b;
                        cards.notifyDataSetChanged();
                    });
                } catch (IOException e) {
                    Log.w("livewall", "the picture of " + it.id, e);
                }
            });
        }
        cards.notifyDataSetChanged();
    }

    private String about(Gallery.Item it) {
        return it.likes > 0 ? getString(R.string.by_likes, it.author, it.likes) : getString(R.string.by, it.author);
    }

    private void install(int i) {
        if (busy) return;
        busy = true;
        Gallery.Item it = list.get(i);
        Cards.Item c = cards.items.get(i);
        c.kind = getString(R.string.downloading);
        cards.notifyDataSetChanged();
        work.execute(() -> {
            String id = null;
            int problem = 0;
            try {
                id = gallery.install(it).getPath();
                if (Native.isShader(id) && Native.check(id) != null) problem = R.string.cant_show;
                else if (!Native.add(id)) problem = R.string.full;
            } catch (IOException e) {
                Log.w("livewall", "downloading " + it.id, e);
                problem = R.string.download_failed;
            }
            if (problem != 0 && id != null) Files.drop(this, id);
            String chosen = id;
            int say = problem;
            runOnUiThread(() -> {
                busy = false;
                c.kind = about(it);
                cards.notifyDataSetChanged();
                if (say != 0) {
                    Ui.say(this, say);
                    return;
                }
                Native.choose(chosen);
                finish();
            });
        });
    }

    /* ---- reporting and hiding ---- */

    @Override
    public void onCreateContextMenu(ContextMenu menu, View v, ContextMenu.ContextMenuInfo info) {
        Gallery.Item it = list.get(((AdapterView.AdapterContextMenuInfo) info).position);
        menu.setHeaderTitle(it.name);
        menu.add(Menu.NONE, REPORT, Menu.NONE, R.string.gallery_report);
        menu.add(Menu.NONE, HIDE_AUTHOR, Menu.NONE, getString(R.string.gallery_hide, it.author));
    }

    @Override
    public boolean onContextItemSelected(MenuItem item) {
        if (busy) return true; // a download counts on the cards staying where they are
        Gallery.Item it = list.get(((AdapterView.AdapterContextMenuInfo) item.getMenuInfo()).position);
        Set<String> hidden = gallery.hidden();
        hidden.add(item.getItemId() == REPORT ? Gallery.line(it) : Gallery.lineOfAuthor(it));
        hide(hidden);
        if (item.getItemId() == REPORT) Ui.open(this, Gallery.report(it, getString(R.string.gallery_report_what)));
        return true;
    }

    private void hide(Set<String> lines) {
        if (busy) return;
        try {
            gallery.hide(lines);
        } catch (IOException e) {
            Log.w("livewall", "hiding", e);
        }
        show(all);
    }
}
