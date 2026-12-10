package next.pocketheroes;

import android.app.Activity;
import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.LightingColorFilter;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;

import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;

/**
 * The checkout window, laid out like the game's "Special Offers" popup: a parchment with a red title ribbon and
 * a close cross, a tab with the price over a darker panel, the item's pictures in the middle, a blue button
 * at the bottom. Prices and captions are in the system font, as the game draws them.
 */
final class CheckoutWindow extends GameLayer {
    // Layout in design pixels, measured on the game's own popup.
    private static final float OUTER_W = 576, OUTER_H = 442;
    private static final int OUTER_INSET = 70, PANEL_INSET = 22;
    private static final float RIBBON_RISE = 8, RIBBON_PAD = 44, TITLE_Y = 33;
    private static final float CLOSE_IN_X = 11, CLOSE_IN_Y = 13;
    private static final float PANEL_LEFT = 30, PANEL_RIGHT = 29, TAB_TOP = 68, BODY_TOP = 112, PANEL_BOTTOM = 29;
    private static final float TAB_W = 164, TAB_H = 50, PRICE_SIZE = 24; // the tab covers the panel's top edge
    private static final float ITEMS_Y = 0.42f, ITEM_SCALE = 1.1f, ITEM_BOX = 160, PLUS_ROOM = 56, ROW_MARGIN = 12;
    private static final float GLOW_SCALE = 0.85f, CAPTION_SIZE = 25, CAPTION_GAP = 6, CAPTION_MIN_DROP = 50;
    private static final float BUTTON_SCALE = 1.1f, BUTTON_DROP = 10;
    private static final int CREAM = 0xFFF6EDC9, CAPTION_EDGE = 0xFF3A2414;

    private final Bitmap outer, ribbon, close, panel, tab, button, glow, plus;
    private final List<Bitmap> pictures = new ArrayList<Bitmap>();
    private final List<String> captions = new ArrayList<String>();
    private final String title, getLabel, price;
    private final GameAssets.Text label;
    private final Paint plain = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Paint pressedPaint = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Paint priceText = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint captionText = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint captionEdge = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Button get, cancel;

    private CheckoutWindow(Activity a, int lang, Checkout.Item item, final Runnable onGet) throws IOException {
        super(a);
        AssetManager am = a.getAssets();
        outer = GameAssets.frame(am, "release/plist/popupBase.plist", "UI/popup_bg.png");
        ribbon = GameAssets.frame(am, "release/plist/popupBase.plist", "UI/popup_bg_title.png");
        plus = GameAssets.frame(am, "release/plist/popupBase.plist", "UI/popup_UltraPack_add.png");
        close = GameAssets.frame(am, "release/plist/public0.plist", "UI/popup_bt_close.png");
        button = GameAssets.frame(am, "release/plist/public0.plist", "UI/ui_button_blue.png");
        glow = GameAssets.frame(am, "release/plist/public0.plist", "UI/ui_fx_shining.png");
        panel = GameAssets.frame(am, "release/plist/popupRookie.plist", "UI/popup_bg_rookie.png");
        tab = GameAssets.frame(am, "release/plist/popupRookie.plist", "UI/map_rookie_deals_tab_1.png");
        HashMap<String, Bitmap> seen = new HashMap<String, Bitmap>();
        for (Checkout.Entry e : item.entries) {
            String key = e.plist + "|" + e.frame;
            if (!seen.containsKey(key)) seen.put(key, GameAssets.frame(am, e.plist, e.frame));
            pictures.add(seen.get(key));
            captions.add(e.caption);
        }
        title = Checkout.title(lang);
        getLabel = Checkout.get(lang);
        price = item.price;
        label = new GameAssets.Text(am, RefusalWindow.LABEL[lang]);
        label.prepare(title);
        label.prepare(getLabel);

        pressedPaint.setColorFilter(new LightingColorFilter(0xD0D0D0, 0));
        priceText.setColor(CREAM);
        priceText.setTextAlign(Paint.Align.CENTER);
        captionText.setColor(CREAM);
        captionText.setTextAlign(Paint.Align.CENTER);
        captionEdge.setColor(CAPTION_EDGE);
        captionEdge.setTextAlign(Paint.Align.CENTER);
        captionEdge.setStyle(Paint.Style.STROKE);
        captionEdge.setStrokeJoin(Paint.Join.ROUND);
        Typeface bold = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD);
        captionText.setTypeface(bold);
        captionEdge.setTypeface(bold);

        get = new Button(new Runnable() {
            @Override
            public void run() {
                close();
                onGet.run();
            }
        });
        cancel = new Button(new Runnable() {
            @Override
            public void run() {
                close();
            }
        });
    }

    /** Must run on the UI thread. Throws if the game's art cannot be read; the caller then falls back. */
    static void show(Activity a, int lang, Checkout.Item item, Runnable onGet) throws IOException {
        new CheckoutWindow(a, lang, item, onGet).showOn(a);
    }

    @Override
    Button[] buttons() {
        return new Button[] {cancel, get};
    }

    @Override
    void drawPopup(Canvas c, float cx, float cy, float s) throws IOException {
        RectF o = new RectF(cx - OUTER_W * s / 2, cy - OUTER_H * s / 2, cx + OUTER_W * s / 2, cy + OUTER_H * s / 2);
        GameAssets.nine(c, outer, OUTER_INSET, o, s, plain);

        // The panel with the price tab on its top left.
        RectF body = new RectF(o.left + PANEL_LEFT * s, o.top + BODY_TOP * s, o.right - PANEL_RIGHT * s,
                o.bottom - PANEL_BOTTOM * s);
        GameAssets.nine(c, panel, PANEL_INSET, body, s, plain);
        if (price != null) {
            RectF t = new RectF(body.left, o.top + TAB_TOP * s, body.left + TAB_W * s, o.top + (TAB_TOP + TAB_H) * s);
            c.drawBitmap(tab, null, t, plain);
            priceText.setTextSize(PRICE_SIZE * s);
            Paint.FontMetrics fm = priceText.getFontMetrics();
            float mid = t.top + (BODY_TOP - TAB_TOP) * s / 2; // the middle of the tab above the panel
            c.drawText(price, t.centerX(), mid - (fm.ascent + fm.descent) / 2, priceText);
        }

        drawItems(c, cx, body.top + (body.bottom - body.top) * ITEMS_Y, body.width(), s);

        // Title ribbon, wide enough for the title.
        float rw = Math.max(ribbon.getWidth(), label.width(title) + 2 * RIBBON_PAD) * s;
        float rh = ribbon.getHeight() * s;
        RectF r = new RectF(cx - rw / 2, o.top - RIBBON_RISE * s, cx + rw / 2, o.top - RIBBON_RISE * s + rh);
        c.drawBitmap(ribbon, null, r, plain);
        int[] inkY = label.inkBounds(title);
        float ty = r.top + TITLE_Y * s - (inkY[0] + inkY[1]) * s / 2;
        label.draw(c, title, cx - label.width(title) * s / 2, ty, s, plain);

        // The close cross on the top right corner.
        float cw = close.getWidth() * s, ch = close.getHeight() * s;
        float ccx = o.right - CLOSE_IN_X * s, ccy = o.top + CLOSE_IN_Y * s;
        cancel.rect.set(ccx - cw / 2, ccy - ch / 2, ccx + cw / 2, ccy + ch / 2);
        drawButton(c, close, cancel, null);

        // The blue button straddling the panel's bottom edge.
        float bw = button.getWidth() * BUTTON_SCALE * s, bh = button.getHeight() * BUTTON_SCALE * s;
        float bcy = body.bottom + BUTTON_DROP * s;
        get.rect.set(cx - bw / 2, bcy - bh / 2, cx + bw / 2, bcy + bh / 2);
        drawButton(c, button, get, getLabel);
    }

    private void drawButton(Canvas c, Bitmap art, Button b, String text) throws IOException {
        boolean pressed = isPressed(b);
        int save = c.save();
        if (pressed) c.scale(0.94f, 0.94f, b.rect.centerX(), b.rect.centerY());
        c.drawBitmap(art, null, b.rect, pressed ? pressedPaint : plain);
        if (text != null) {
            float k = b.rect.height() / art.getHeight(); // the label grows with its button
            int[] inkY = label.inkBounds(text);
            float ly = b.rect.centerY() - (inkY[0] + inkY[1]) * k / 2;
            label.draw(c, text, b.rect.centerX() - label.width(text) * k / 2, ly, k, plain);
        }
        c.restoreToCount(save);
    }

    /**
     * The item's pictures in a row, centred on (cx, y), with "+" between them and captions below. Each picture
     * takes the width of itself or its caption; a row wider than the panel shrinks as a whole.
     */
    private void drawItems(Canvas c, float cx, float y, float width, float s) {
        int n = pictures.size();
        if (n == 0) return;
        captionText.setTextSize(CAPTION_SIZE);
        float[] k = new float[n], room = new float[n];
        float total = (n - 1) * PLUS_ROOM;
        for (int i = 0; i < n; i++) {
            Bitmap p = pictures.get(i);
            k[i] = Math.min(ITEM_SCALE, ITEM_BOX / Math.max(p.getWidth(), p.getHeight()));
            String caption = captions.get(i);
            room[i] = Math.max(p.getWidth() * k[i], caption == null ? 0 : captionText.measureText(caption));
            total += room[i];
        }
        float f = Math.min(1f, (width / s - 2 * ROW_MARGIN) / total) * s; // design pixels to screen
        captionText.setTextSize(CAPTION_SIZE * f);
        captionEdge.setTextSize(CAPTION_SIZE * f);
        captionEdge.setStrokeWidth(4 * f);
        Paint.FontMetrics fm = captionText.getFontMetrics();
        float x = cx - total * f / 2;
        for (int i = 0; i < n; i++) {
            Bitmap p = pictures.get(i);
            float mid = x + room[i] * f / 2, z = k[i] * f;
            float gw = glow.getWidth() * GLOW_SCALE * z, gh = glow.getHeight() * GLOW_SCALE * z;
            c.drawBitmap(glow, null, new RectF(mid - gw / 2, y - gh / 2, mid + gw / 2, y + gh / 2), plain);
            float pw = p.getWidth() * z, ph = p.getHeight() * z;
            c.drawBitmap(p, null, new RectF(mid - pw / 2, y - ph / 2, mid + pw / 2, y + ph / 2), plain);
            String caption = captions.get(i);
            if (caption != null) {
                float top = y + Math.max(ph / 2, CAPTION_MIN_DROP * f) + CAPTION_GAP * f;
                c.drawText(caption, mid, top - fm.ascent, captionEdge);
                c.drawText(caption, mid, top - fm.ascent, captionText);
            }
            x += room[i] * f;
            if (i + 1 < n) {
                float px = x + PLUS_ROOM * f / 2, pz = plus.getWidth() * ITEM_SCALE * f / 2;
                c.drawBitmap(plus, null, new RectF(px - pz, y - pz, px + pz, y + pz), plain);
                x += PLUS_ROOM * f;
            }
        }
    }
}
