package io.github.manndevani.livewall;

import android.app.Activity;
import android.app.WallpaperInfo;
import android.app.WallpaperManager;
import android.content.ActivityNotFoundException;
import android.content.ComponentName;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.GridView;
import android.widget.ImageView;
import android.widget.TextView;
import android.widget.Toast;

/** The wallpapers, and the button that makes livewall the phone's wallpaper. */
public final class MainActivity extends Activity {
    static final double PICTURE_AT = 9; // seconds in: the moment livewall -snapshot shows
    private static final int PICTURE_W = 360, PICTURE_H = 480;

    private Bitmap[] pictures;
    private GridView grid;
    private Button use;
    private TextView hint;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Native.init(this);
        setContentView(R.layout.main);
        pictures = new Bitmap[Native.count()];
        grid = findViewById(R.id.grid);
        use = findViewById(R.id.use);
        hint = findViewById(R.id.hint);
        keepClearOfBars(findViewById(R.id.root));

        grid.setAdapter(new Cards());
        grid.setItemChecked(Native.chosen(), true);
        grid.setOnItemClickListener((g, v, i, id) -> Native.choose(i));
        use.setOnClickListener(v -> preview());

        new Thread(() -> {
            for (int i = 0; i < pictures.length; i++) {
                Bitmap b = Bitmap.createBitmap(PICTURE_W, PICTURE_H, Bitmap.Config.ARGB_8888);
                if (!Native.picture(i, b, PICTURE_AT)) continue;
                int at = i;
                runOnUiThread(() -> {
                    pictures[at] = b;
                    ((BaseAdapter) grid.getAdapter()).notifyDataSetChanged();
                });
            }
        }, "pictures").start();
    }

    @Override
    protected void onResume() {
        super.onResume();
        WallpaperInfo now = getSystemService(WallpaperManager.class).getWallpaperInfo();
        boolean ours = now != null && now.getPackageName().equals(getPackageName());
        use.setVisibility(ours ? View.GONE : View.VISIBLE);
        hint.setText(ours ? R.string.hint_in_use : R.string.hint_choose);
    }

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
                Toast.makeText(this, R.string.no_live_wallpapers, Toast.LENGTH_LONG).show();
            }
        }
    }

    private static void keepClearOfBars(View root) {
        if (Build.VERSION.SDK_INT < 30) {
            root.setFitsSystemWindows(true);
            return;
        }
        root.setOnApplyWindowInsetsListener((v, in) -> {
            Insets b = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            v.setPadding(b.left, b.top, b.right, b.bottom);
            return WindowInsets.CONSUMED;
        });
    }

    private final class Cards extends BaseAdapter {
        @Override public int getCount() { return pictures.length; }
        @Override public Object getItem(int i) { return i; }
        @Override public long getItemId(int i) { return i; }
        @Override public boolean hasStableIds() { return true; }

        @Override
        public View getView(int i, View old, ViewGroup parent) {
            View v = old != null ? old : getLayoutInflater().inflate(R.layout.card, parent, false);
            v.<ImageView>findViewById(R.id.picture).setImageBitmap(pictures[i]);
            v.<TextView>findViewById(R.id.name).setText(Native.name(i));
            v.<TextView>findViewById(R.id.kind).setText(Native.interactive(i) ? R.string.kind_touch : R.string.kind_animated);
            return v;
        }
    }
}
