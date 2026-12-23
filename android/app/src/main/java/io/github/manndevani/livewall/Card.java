package io.github.manndevani.livewall;

import android.content.Context;
import android.util.AttributeSet;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction;
import android.widget.Checkable;
import android.widget.LinearLayout;

/** A card in the grid: checked for the wallpaper that is chosen. */
public final class Card extends LinearLayout implements Checkable {
    private static final int[] CHECKED = {android.R.attr.state_checked};
    private boolean checked;
    private CharSequence hold; // what pressing and holding does; null: nothing

    public Card(Context c, AttributeSet a) { super(c, a); }

    @Override public boolean isChecked() { return checked; }
    @Override public void toggle() { setChecked(!checked); }
    @Override public void setChecked(boolean on) {
        if (on == checked) return;
        checked = on;
        refreshDrawableState();
    }

    void setHold(CharSequence what) {
        hold = what;
    }

    /** For screen readers: whether it is the chosen one, and what holding it does. */
    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo i) {
        super.onInitializeAccessibilityNodeInfo(i);
        i.setSelected(checked);
        i.removeAction(AccessibilityAction.ACTION_LONG_CLICK);
        i.setLongClickable(hold != null);
        if (hold != null) i.addAction(new AccessibilityAction(AccessibilityAction.ACTION_LONG_CLICK.getId(), hold));
    }

    @Override
    protected int[] onCreateDrawableState(int extra) {
        int[] s = super.onCreateDrawableState(extra + 1);
        return checked ? mergeDrawableStates(s, CHECKED) : s;
    }
}
