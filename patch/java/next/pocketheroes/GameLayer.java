package next.pocketheroes;

import android.animation.ValueAnimator;
import android.app.Activity;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.RectF;
import android.util.Log;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.OvershootInterpolator;

import java.io.IOException;

/**
 * A popup in the game's own look, drawn over the game inside the game's own window rather than as a dialog:
 * the engine keeps its immersive full screen, and the game gets no touches or Back presses while it is open.
 * One at a time. Sizes are in the game's design pixels (a 960x640 screen); drawing scales them to the screen.
 */
abstract class GameLayer extends View {
    static final float DESIGN_W = 960f, DESIGN_H = 640f;
    private static final int DIM = 150; // backdrop darkness, 0..255

    private static GameLayer open;

    private final OvershootInterpolator pop = new OvershootInterpolator(1.6f);
    private View previousFocus;
    private float appear = 1f;
    private Button armed;
    private boolean pressed;

    /** A tappable area, laid out by the subclass while drawing. */
    static final class Button {
        final RectF rect = new RectF();
        final Runnable action;

        Button(Runnable action) {
            this.action = action;
        }
    }

    GameLayer(Activity a) {
        super(a);
        setFocusable(true);
        setFocusableInTouchMode(true);
    }

    /** Must run on the UI thread. Does nothing while another layer is open. */
    final void showOn(Activity a) {
        if (open != null) return;
        previousFocus = a.getCurrentFocus();
        a.addContentView(this, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        requestFocus();
        open = this;
        ValueAnimator anim = ValueAnimator.ofFloat(0f, 1f);
        anim.setDuration(220);
        anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator v) {
                appear = (Float) v.getAnimatedValue();
                invalidate();
            }
        });
        appear = 0f;
        anim.start();
    }

    final void close() {
        if (open != this) return;
        open = null;
        ViewGroup parent = (ViewGroup) getParent();
        if (parent != null) parent.removeView(this);
        if (previousFocus != null) previousFocus.requestFocus();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        // The activity can go away with the layer still open; the next one must not be blocked by it.
        if (open == this) open = null;
    }

    /** Draws the popup centred at (cx, cy) with design pixels scaled by s; lays out its buttons. */
    abstract void drawPopup(Canvas c, float cx, float cy, float s) throws IOException;

    /** The buttons drawPopup lays out, front first. */
    abstract Button[] buttons();

    /** Back closes the popup unless a subclass says otherwise. */
    void onBack() {
        close();
    }

    final boolean isPressed(Button b) {
        return pressed && armed == b;
    }

    @Override
    protected void onDraw(Canvas c) {
        int w = getWidth(), h = getHeight();
        float s = Math.min(w / DESIGN_W, h / DESIGN_H);
        c.drawColor(Color.argb(Math.round(DIM * appear), 0, 0, 0));
        int save = c.save();
        float zoom = 0.85f + 0.15f * pop.getInterpolation(appear);
        c.scale(zoom, zoom, w / 2f, h / 2f);
        try {
            drawPopup(c, w / 2f, h / 2f, s);
        } catch (IOException e) {
            // Everything is decoded before the layer opens, so this cannot happen; close rather than break the game.
            Log.w(Patch.TAG, "popup draw failed", e);
            post(new Runnable() {
                @Override
                public void run() {
                    close();
                }
            });
        }
        c.restoreToCount(save);
    }

    private Button hit(float x, float y) {
        for (Button b : buttons()) if (b.rect.contains(x, y)) return b;
        return null;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        Button under = hit(e.getX(), e.getY());
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                armed = under;
                break;
            case MotionEvent.ACTION_UP:
                if (armed != null && armed == under) armed.action.run();
                armed = null;
                break;
            case MotionEvent.ACTION_CANCEL:
                armed = null;
                break;
            default:
                break;
        }
        boolean now = armed != null && armed == under;
        if (now != pressed) {
            pressed = now;
            invalidate();
        }
        return true; // the game underneath gets no touches while the popup is open
    }

    @Override
    public boolean onKeyDown(int code, KeyEvent e) {
        return code == KeyEvent.KEYCODE_BACK || super.onKeyDown(code, e);
    }

    @Override
    public boolean onKeyUp(int code, KeyEvent e) {
        if (code == KeyEvent.KEYCODE_BACK) {
            onBack();
            return true;
        }
        return super.onKeyUp(code, e);
    }
}
