package io.github.manndevani.livewall;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.util.Log;

import java.io.FileOutputStream;
import java.io.IOException;

/**
 * Debug builds only: saves every wallpaper as files/&lt;number&gt;.png, to compare with
 * livewall -snapshot on Linux. Started by: adb shell am broadcast -n
 * io.github.manndevani.livewall/.TestPictures --ei w 360 --ei h 480
 */
public final class TestPictures extends BroadcastReceiver {
    @Override
    public void onReceive(Context c, Intent in) {
        Native.init(c);
        for (int i = 0; i < Native.count(); i++) {
            Bitmap b = Bitmap.createBitmap(in.getIntExtra("w", 360), in.getIntExtra("h", 480), Bitmap.Config.ARGB_8888);
            boolean ok = Native.picture(Native.id(i), b, Cards.PICTURE_AT);
            try (FileOutputStream f = new FileOutputStream(c.getFilesDir() + "/" + i + ".png")) {
                b.compress(Bitmap.CompressFormat.PNG, 100, f);
            } catch (IOException e) {
                ok = false;
            }
            Log.i("livewall", "picture " + i + " " + Native.id(i) + " " + ok);
        }
    }
}
