package io.github.manndevani.livewall;

import android.app.Activity;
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
        bar.setContentDescription(activity.getText(label));
        value.setText(activity.getString(R.string.percent, now));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            private final Runnable save = () -> Native.set(key, from + bar.getProgress() * step);

            @Override
            public void onProgressChanged(SeekBar b, int p, boolean user) {
                value.setText(activity.getString(R.string.percent, from + p * step));
                b.removeCallbacks(save);
                if (user) b.postDelayed(save, 100); // not for every point on the way
            }

            @Override public void onStartTrackingTouch(SeekBar b) {}
            @Override public void onStopTrackingTouch(SeekBar b) {}
        });
    }

    void choice(int label, String key, int names, int[] values) {
        Spinner s = labelled(R.layout.row_choice, label).findViewById(R.id.control);
        ArrayAdapter<CharSequence> a = ArrayAdapter.createFromResource(activity, names, android.R.layout.simple_spinner_item);
        a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        s.setAdapter(a);
        s.setContentDescription(activity.getText(label));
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
