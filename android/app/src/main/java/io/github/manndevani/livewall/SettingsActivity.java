package io.github.manndevani.livewall;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.widget.TextView;

/** The settings. */
public final class SettingsActivity extends Activity {
    private static final String PRIVACY = "https://github.com/manndevani/LiveWallpaper/blob/main/docs/PRIVACY.md";
    private TextView change;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Native.init(this);
        setContentView(R.layout.settings);
        Ui.keepClearOfBars(findViewById(R.id.root));
        Rows rows = new Rows(this, findViewById(R.id.rows));

        boolean animated = Native.isShader(Native.current());
        if (animated) rows.slider(R.string.speed, "speed", 25, 200, 5);
        rows.slider(R.string.brightness, "brightness", 20, 100, 1);
        rows.choice(R.string.fps, "fps", R.array.fps, new int[] {15, 30, 60});
        if (animated) rows.choice(R.string.resolution, "resolution", R.array.resolution, new int[] {0, 1, 2});
        else rows.choice(R.string.fit, "fit", R.array.fit, new int[] {0, 1, 2});
        change = rows.link(R.string.change, v -> startActivity(new Intent(this, ChangeActivity.class)));
        rows.toggle(R.string.saver, "pause_on_battery", null);
        rows.link(R.string.privacy, v -> Ui.open(this, Uri.parse(PRIVACY)));
        rows.link(R.string.report, v -> Report.open(this)).setText(getString(R.string.version, Report.version(this)));
    }

    @Override
    protected void onResume() {
        super.onResume();
        change.setText(Native.get("change") != 0 ? R.string.on : R.string.off);
    }
}
