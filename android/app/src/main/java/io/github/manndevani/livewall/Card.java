package io.github.manndevani.livewall;

import android.content.Context;
import android.util.AttributeSet;
import android.widget.Checkable;
import android.widget.LinearLayout;

/** A card in the grid: checked for the wallpaper that is chosen. */
public final class Card extends LinearLayout implements Checkable {
    private static final int[] CHECKED = {android.R.attr.state_checked};
    private boolean checked;

    public Card(Context c, AttributeSet a) { super(c, a); }

    @Override public boolean isChecked() { return checked; }
    @Override public void toggle() { setChecked(!checked); }
    @Override public void setChecked(boolean on) {
        if (on == checked) return;
        checked = on;
        refreshDrawableState();
    }

    @Override
    protected int[] onCreateDrawableState(int extra) {
        int[] s = super.onCreateDrawableState(extra + 1);
        return checked ? mergeDrawableStates(s, CHECKED) : s;
    }
}
