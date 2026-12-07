package next.pocketheroes;

import android.animation.ValueAnimator;
import android.app.Activity;
import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LightingColorFilter;
import android.graphics.Paint;
import android.graphics.RectF;
import android.util.Log;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.OvershootInterpolator;

import java.io.IOException;
import java.util.List;

/**
 * The refusal window in the game's own look: its parchment popup, its blue button and its bitmap fonts,
 * read from the APK at run time. No title; the message, then one OK button centred at the bottom.
 *
 * It is a layer over the game inside the game's own window rather than a dialog, so the engine keeps its
 * immersive full screen and the game gets no touches or Back presses while it is open.
 */
final class RefusalWindow extends View {
    // The game lays out for a 960x640 design screen; the window follows the same scale.
    private static final float DESIGN_W = 960f, DESIGN_H = 640f;
    private static final int INK = 0x381B10;      // the dark brown of the parchment's own border
    private static final int DIM = 150;           // backdrop darkness, 0..255
    private static final float MARGIN_X = 44, TEXT_TOP = 26, BUTTON_BOTTOM = 22, TEXT_GAP = 8;

    // Fonts per game language (0 en, 1 zh, 2 ru, 3 sk, 4 de): the message in the game's description font,
    // the button label in its title font. Chinese takes characters from all four sets of the same typeface.
    private static final String[][] BODY = {
        {"angrybirds_30"},
        {"zh_angrybirds_30_new", "zh_angrybirds_30", "zh_angrybirds_26", "zh_angrybirds_30_story"},
        {"ru_angrybirds_30"},
        {"sk_angrybirds_30"},
        {"angrybirds_30"},
    };
    private static final String[] LABEL = {
        "cartoonist_28", "zh_cartoonist_28", "ru_cartoonist_28", "sk_cartoonist_28", "de_cartoonist_28",
    };

    private static RefusalWindow open;

    private final Bitmap popup, button;
    private final GameAssets.Text body, label;
    private final List<String> lines;
    private final String okLabel;
    private final Paint plain = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Paint ink = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Paint pressedPaint = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final RectF buttonRect = new RectF();
    private final OvershootInterpolator pop = new OvershootInterpolator(1.6f);
    private View previousFocus;
    private float appear = 1f;
    private boolean armed, pressed;

    private RefusalWindow(Activity a, int lang, String message, String okLabel) throws IOException {
        super(a);
        AssetManager am = a.getAssets();
        popup = GameAssets.frame(am, "release/plist/popupBase.plist", "UI/popup_bg.png");
        button = GameAssets.frame(am, "release/plist/public0.plist", "UI/ui_button_blue.png");
        body = new GameAssets.Text(am, BODY[lang]);
        label = new GameAssets.Text(am, LABEL[lang]);
        body.prepare(message);
        label.prepare(okLabel);
        this.okLabel = okLabel;
        lines = body.wrap(message, popup.getWidth() - 2 * MARGIN_X);
        ink.setColorFilter(new LightingColorFilter(INK, 0));
        pressedPaint.setColorFilter(new LightingColorFilter(0xD0D0D0, 0));
        setFocusable(true);
        setFocusableInTouchMode(true);
    }

    /** Must run on the UI thread. Throws if the game's art cannot be read; the caller then falls back. */
    static void show(Activity a, int lang, String message, String okLabel) throws IOException {
        if (open != null) return;
        RefusalWindow w = new RefusalWindow(a, lang, message, okLabel);
        w.previousFocus = a.getCurrentFocus();
        a.addContentView(w, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        w.requestFocus();
        open = w;
        w.animateIn();
    }

    private void animateIn() {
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

    private void close() {
        if (open != this) return;
        open = null;
        ViewGroup parent = (ViewGroup) getParent();
        if (parent != null) parent.removeView(this);
        if (previousFocus != null) previousFocus.requestFocus();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        // The activity can go away with the window still open; the next refusal must not be blocked by it.
        if (open == this) open = null;
    }

    @Override
    protected void onDraw(Canvas c) {
        int w = getWidth(), h = getHeight();
        float s = Math.min(w / DESIGN_W, h / DESIGN_H);
        float pw = popup.getWidth() * s, ph = popup.getHeight() * s;
        float px = (w - pw) / 2, py = (h - ph) / 2;
        float bw = button.getWidth() * s, bh = button.getHeight() * s;
        float bx = px + (pw - bw) / 2, by = py + ph - bh - BUTTON_BOTTOM * s;
        buttonRect.set(bx, by, bx + bw, by + bh);

        c.drawColor(Color.argb(Math.round(DIM * appear), 0, 0, 0));
        int save = c.save();
        float zoom = 0.85f + 0.15f * pop.getInterpolation(appear);
        c.scale(zoom, zoom, w / 2f, h / 2f);
        try {
            c.drawBitmap(popup, null, new RectF(px, py, px + pw, py + ph), plain);

            float textTop = py + TEXT_TOP * s, textBottom = by - TEXT_GAP * s;
            float y = textTop + (textBottom - textTop - lines.size() * body.lineHeight * s) / 2;
            for (String line : lines) {
                body.draw(c, line, px + (pw - body.width(line) * s) / 2, y, s, ink);
                y += body.lineHeight * s;
            }

            int save2 = c.save();
            if (pressed) c.scale(0.94f, 0.94f, buttonRect.centerX(), buttonRect.centerY());
            c.drawBitmap(button, null, buttonRect, pressed ? pressedPaint : plain);
            int[] inkY = label.inkBounds(okLabel);
            float ly = by + (bh - (inkY[1] - inkY[0]) * s) / 2 - inkY[0] * s;
            label.draw(c, okLabel, bx + (bw - label.width(okLabel) * s) / 2, ly, s, plain);
            c.restoreToCount(save2);
        } catch (IOException e) {
            // Everything was decoded in the constructor, so this cannot happen; close rather than break the game.
            Log.w(Patch.TAG, "refusal window draw failed", e);
            post(new Runnable() {
                @Override
                public void run() {
                    close();
                }
            });
        }
        c.restoreToCount(save);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        boolean inside = buttonRect.contains(e.getX(), e.getY());
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                armed = inside;
                break;
            case MotionEvent.ACTION_UP:
                if (armed && inside) close();
                armed = false;
                break;
            case MotionEvent.ACTION_CANCEL:
                armed = false;
                break;
            default:
                break;
        }
        boolean now = armed && inside;
        if (now != pressed) {
            pressed = now;
            invalidate();
        }
        return true; // the game underneath gets no touches while the window is open
    }

    @Override
    public boolean onKeyDown(int code, KeyEvent e) {
        return code == KeyEvent.KEYCODE_BACK || super.onKeyDown(code, e);
    }

    @Override
    public boolean onKeyUp(int code, KeyEvent e) {
        if (code == KeyEvent.KEYCODE_BACK) {
            close();
            return true;
        }
        return super.onKeyUp(code, e);
    }
}
