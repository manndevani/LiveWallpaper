package io.github.manndevani.livewall;

import android.content.Context;
import android.graphics.Insets;
import android.os.Build;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Toast;

final class Ui {
    private Ui() {}

    static void say(Context c, int text) {
        Toast.makeText(c, text, Toast.LENGTH_LONG).show();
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
