package io.github.manndevani.livewall;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Toast;

final class Ui {
    private Ui() {}

    static void say(Context c, int text) {
        Toast.makeText(c, text, Toast.LENGTH_LONG).show();
    }

    /** A web page, in the phone's browser. */
    static void open(Activity a, Uri page) {
        try {
            a.startActivity(new Intent(Intent.ACTION_VIEW, page));
        } catch (ActivityNotFoundException e) {
            say(a, R.string.no_browser);
        }
    }

    /** Android draws apps under its bars and the camera hole; this keeps the content out from under them. */
    static void keepClearOfBars(View root) {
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
}
