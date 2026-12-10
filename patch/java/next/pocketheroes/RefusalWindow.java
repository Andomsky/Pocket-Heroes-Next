package next.pocketheroes;

import android.app.Activity;
import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LightingColorFilter;
import android.graphics.Paint;
import android.graphics.RectF;

import java.io.IOException;
import java.util.List;

/**
 * The refusal window in the game's own look: its parchment popup, its blue button and its bitmap fonts,
 * read from the APK at run time. No title; the message, then one OK button centred at the bottom.
 */
final class RefusalWindow extends GameLayer {
    static final int INK = 0x381B10;      // the dark brown of the parchment's own border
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
    static final String[] LABEL = {
        "cartoonist_28", "zh_cartoonist_28", "ru_cartoonist_28", "sk_cartoonist_28", "de_cartoonist_28",
    };

    private final Bitmap popup, button;
    private final GameAssets.Text body, label;
    private final List<String> lines;
    private final String okLabel;
    private final Paint plain = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Paint ink = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Paint pressedPaint = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Button ok = new Button(new Runnable() {
        @Override
        public void run() {
            close();
        }
    });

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
    }

    /** Must run on the UI thread. Throws if the game's art cannot be read; the caller then falls back. */
    static void show(Activity a, int lang, String message, String okLabel) throws IOException {
        new RefusalWindow(a, lang, message, okLabel).showOn(a);
    }

    @Override
    Button[] buttons() {
        return new Button[] {ok};
    }

    @Override
    void drawPopup(Canvas c, float cx, float cy, float s) throws IOException {
        float pw = popup.getWidth() * s, ph = popup.getHeight() * s;
        float px = cx - pw / 2, py = cy - ph / 2;
        float bw = button.getWidth() * s, bh = button.getHeight() * s;
        float bx = px + (pw - bw) / 2, by = py + ph - bh - BUTTON_BOTTOM * s;
        RectF buttonRect = ok.rect;
        buttonRect.set(bx, by, bx + bw, by + bh);

        c.drawBitmap(popup, null, new RectF(px, py, px + pw, py + ph), plain);

        float textTop = py + TEXT_TOP * s, textBottom = by - TEXT_GAP * s;
        float y = textTop + (textBottom - textTop - lines.size() * body.lineHeight * s) / 2;
        for (String line : lines) {
            body.draw(c, line, px + (pw - body.width(line) * s) / 2, y, s, ink);
            y += body.lineHeight * s;
        }

        boolean pressed = isPressed(ok);
        int save = c.save();
        if (pressed) c.scale(0.94f, 0.94f, buttonRect.centerX(), buttonRect.centerY());
        c.drawBitmap(button, null, buttonRect, pressed ? pressedPaint : plain);
        int[] inkY = label.inkBounds(okLabel);
        float ly = by + (bh - (inkY[1] - inkY[0]) * s) / 2 - inkY[0] * s;
        label.draw(c, okLabel, bx + (bw - label.width(okLabel) * s) / 2, ly, s, plain);
        c.restoreToCount(save);
    }
}
