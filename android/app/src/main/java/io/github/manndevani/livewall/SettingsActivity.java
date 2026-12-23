package io.github.manndevani.livewall;

import android.app.Activity;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;

/** The settings: each is one value in config.ini, which the wallpaper follows. */
public final class SettingsActivity extends Activity {
    private ViewGroup rows;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Native.init(this);
        setContentView(R.layout.settings);
        Ui.keepClearOfBars(findViewById(R.id.root));
        rows = findViewById(R.id.rows);

        boolean animated = Native.builtin(Native.current()) >= 0;
        if (animated) slider(R.string.speed, "speed", 25, 200, 5);
        slider(R.string.brightness, "brightness", 20, 100, 1);
        choice(R.string.fps, "fps", R.array.fps, new int[] {15, 30, 60});
        if (animated) choice(R.string.resolution, "resolution", R.array.resolution, new int[] {0, 1, 2});
        else choice(R.string.fit, "fit", R.array.fit, new int[] {0, 1, 2});
        toggle(R.string.saver, "pause_on_battery");
    }

    private View row(int layout, int label) {
        View v = getLayoutInflater().inflate(layout, rows, false);
        rows.addView(v);
        v.<TextView>findViewById(R.id.label).setText(label);
        return v;
    }

    private void slider(int label, String key, int from, int to, int step) {
        View v = row(R.layout.row_slider, label);
        SeekBar bar = v.findViewById(R.id.control);
        TextView value = v.findViewById(R.id.value);
        int now = Native.get(key);
        bar.setMax((to - from) / step);
        bar.setProgress((now - from) / step);
        bar.setContentDescription(getText(label));
        value.setText(getString(R.string.percent, now));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            private final Runnable save = () -> Native.set(key, from + bar.getProgress() * step);

            @Override
            public void onProgressChanged(SeekBar b, int p, boolean user) {
                value.setText(getString(R.string.percent, from + p * step));
                b.removeCallbacks(save);
                if (user) b.postDelayed(save, 100); // not for every point on the way
            }

            @Override public void onStartTrackingTouch(SeekBar b) {}
            @Override public void onStopTrackingTouch(SeekBar b) {}
        });
    }

    private void choice(int label, String key, int names, int[] values) {
        Spinner s = row(R.layout.row_choice, label).findViewById(R.id.control);
        ArrayAdapter<CharSequence> a = ArrayAdapter.createFromResource(this, names, android.R.layout.simple_spinner_item);
        a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        s.setAdapter(a);
        s.setContentDescription(getText(label));
        int now = Native.get(key);
        for (int i = 0; i < values.length; i++) if (values[i] == now) s.setSelection(i, false);
        s.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int i, long id) {
                if (Native.get(key) != values[i]) Native.set(key, values[i]);
            }

            @Override public void onNothingSelected(AdapterView<?> p) {}
        });
    }

    private void toggle(int label, String key) {
        View v = getLayoutInflater().inflate(R.layout.row_switch, rows, false);
        rows.addView(v);
        Switch s = v.findViewById(R.id.control);
        s.setText(label);
        s.setChecked(Native.get(key) != 0);
        s.setOnCheckedChangeListener((b, on) -> Native.set(key, on ? 1 : 0));
    }
}
