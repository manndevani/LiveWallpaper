package io.github.manndevani.livewall;

import android.app.Activity;
import android.os.Build;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.CompoundButton;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.TextView;

/** Rows of settings. Each control is one value in config.ini, which the wallpaper follows. */
final class Rows {
    private final Activity activity;
    private final ViewGroup rows;

    Rows(Activity a, ViewGroup rows) {
        activity = a;
        this.rows = rows;
    }

    <T extends View> T add(int layout) {
        @SuppressWarnings("unchecked") T v = (T) activity.getLayoutInflater().inflate(layout, rows, false);
        rows.addView(v);
        return v;
    }

    private View labelled(int layout, int label) {
        View v = add(layout);
        v.<TextView>findViewById(R.id.label).setText(label);
        return v;
    }

    void slider(int label, String key, int from, int to, int step) {
        View v = labelled(R.layout.row_slider, label);
        SeekBar bar = v.findViewById(R.id.control);
        TextView value = v.findViewById(R.id.value);
        int now = Native.get(key);
        bar.setMax((to - from) / step);
        bar.setProgress((now - from) / step);
        show(bar, value, label, now);
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            private final Runnable save = () -> Native.set(key, from + bar.getProgress() * step);

            @Override
            public void onProgressChanged(SeekBar b, int p, boolean user) {
                show(bar, value, label, from + p * step);
                b.removeCallbacks(save);
                if (user) b.postDelayed(save, 100); // not for every point on the way
            }

            @Override public void onStartTrackingTouch(SeekBar b) {}
            @Override public void onStopTrackingTouch(SeekBar b) {}
        });
    }

    /** The slider's value, on the screen and for screen readers, which would otherwise read how far along it is. */
    private void show(SeekBar bar, TextView value, int label, int now) {
        String text = activity.getString(R.string.percent, now), name = activity.getString(label);
        value.setText(text);
        if (Build.VERSION.SDK_INT >= 30) {
            bar.setContentDescription(name);
            bar.setStateDescription(text);
        } else {
            bar.setContentDescription(name + ", " + text);
        }
    }

    void choice(int label, String key, int names, int[] values) {
        Spinner s = labelled(R.layout.row_choice, label).findViewById(R.id.control);
        ArrayAdapter<CharSequence> a = ArrayAdapter.createFromResource(activity, names, android.R.layout.simple_spinner_item);
        a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        s.setAdapter(a);
        int now = Native.get(key);
        for (int i = 0; i < values.length; i++) if (values[i] == now) s.setSelection(i, false);
        s.setContentDescription(activity.getString(label) + ", " + s.getSelectedItem());
        s.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> p, View v, int i, long id) {
                s.setContentDescription(activity.getString(label) + ", " + a.getItem(i));
                if (Native.get(key) != values[i]) Native.set(key, values[i]);
            }

            @Override public void onNothingSelected(AdapterView<?> p) {}
        });
    }

    void toggle(int label, String key, Runnable after) {
        CompoundButton s = add(R.layout.row_switch);
        s.setText(label);
        s.setChecked(Native.get(key) != 0);
        s.setOnCheckedChangeListener((b, on) -> {
            Native.set(key, on ? 1 : 0);
            if (after != null) after.run();
        });
    }

    /** A row that opens another screen. Returns the text at its end. */
    TextView link(int label, View.OnClickListener open) {
        View v = labelled(R.layout.row_link, label);
        v.setOnClickListener(open);
        return v.findViewById(R.id.value);
    }
}
