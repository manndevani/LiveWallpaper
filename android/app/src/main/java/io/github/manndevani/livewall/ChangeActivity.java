package io.github.manndevani.livewall;

import android.app.Activity;
import android.graphics.drawable.BitmapDrawable;
import android.os.Bundle;
import android.widget.CompoundButton;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** The wallpaper changes by itself: how often, in which order, and through which wallpapers. */
public final class ChangeActivity extends Activity {
    private final ExecutorService work = Executors.newSingleThreadExecutor();
    private final ArrayList<CompoundButton> boxes = new ArrayList<>();
    private TextView hint;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Native.init(this);
        setContentView(R.layout.settings);
        Ui.keepClearOfBars(findViewById(R.id.root));
        this.<TextView>findViewById(R.id.title).setText(R.string.change);
        Rows rows = new Rows(this, findViewById(R.id.rows));

        rows.toggle(R.string.change_on, "change", this::mark);
        rows.choice(R.string.every, "every", R.array.every, getResources().getIntArray(R.array.every_minutes));
        rows.toggle(R.string.shuffle, "shuffle", null);
        hint = rows.add(R.layout.row_text);

        ArrayList<String> all = new ArrayList<>();
        for (int i = 0; i < Native.count(); i++) all.add(Native.id(i));
        all.addAll(Arrays.asList(Native.library()));
        int w = getResources().getDimensionPixelSize(R.dimen.small_w), h = getResources().getDimensionPixelSize(R.dimen.small_h);
        for (String id : all) {
            CompoundButton box = rows.add(R.layout.row_check);
            box.setTag(id);
            box.setOnCheckedChangeListener((b, on) -> include(b, id, on));
            boxes.add(box);
            work.execute(() -> {
                Cards.Item i = Cards.read(this, id, w, h);
                runOnUiThread(() -> {
                    box.setText(i.name.isEmpty() ? i.kind : i.name);
                    if (i.picture == null) return;
                    BitmapDrawable d = new BitmapDrawable(getResources(), i.picture);
                    d.setBounds(0, 0, w, h);
                    d.setGravity(android.view.Gravity.FILL);
                    box.setCompoundDrawablesRelative(null, null, d, null);
                });
            });
        }
        mark();
    }

    @Override
    protected void onDestroy() {
        work.shutdownNow();
        super.onDestroy();
    }

    private boolean marking;

    private void include(CompoundButton box, String id, boolean on) {
        if (marking) return;
        if (!Native.include(id, on)) {
            Ui.say(this, R.string.change_full);
        }
        mark();
    }

    private void mark() {
        List<String> in = Arrays.asList(Native.changing());
        marking = true;
        for (CompoundButton b : boxes) b.setChecked(in.contains((String) b.getTag()));
        marking = false;
        hint.setText(in.size() < 2 ? R.string.change_few : R.string.change_which);
    }
}
