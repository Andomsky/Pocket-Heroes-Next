package next.pocketheroes;

import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.util.SparseArray;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Reads the game's own art straight from the APK: encrypted images, sprite sheets, bitmap fonts. */
final class GameAssets {
    // Game images keep a fixed 8-byte magic instead of the PNG signature; every byte after it is XORed
    // with an 11-byte key chosen by file offset.
    private static final byte[] MAGIC = bytes(0x95, 0xf3, 0x05, 0x55, 0x7a, 0x8e, 0xb0, 0x31);
    private static final byte[] PNG = bytes(0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a);
    private static final byte[] KEY = bytes(0x7c, 0xee, 0xef, 0xf2, 0xa0, 0x3b, 0x2b, 0xcc, 0x2b, 0xb2, 0x23);

    private static final Pattern FRAME = Pattern.compile(
            "<key>frame</key>\\s*<string>\\{\\{(-?\\d+),(-?\\d+)\\},\\{(\\d+),(\\d+)\\}\\}</string>");
    private static final Pattern ROTATED = Pattern.compile("<key>rotated</key>\\s*<true/>");
    private static final Pattern TEXTURE = Pattern.compile("<key>textureFileName</key>\\s*<string>([^<]+)</string>");
    private static final Pattern FIELD = Pattern.compile("(\\w+)=(\"[^\"]*\"|-?\\d+)");

    private GameAssets() {}

    static byte[] read(AssetManager am, String path) throws IOException {
        InputStream in = am.open(path);
        try {
            ByteArrayOutputStream out = new ByteArrayOutputStream(64 * 1024);
            byte[] buf = new byte[16 * 1024];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            return out.toByteArray();
        } finally {
            in.close();
        }
    }

    static Bitmap image(AssetManager am, String path) throws IOException {
        byte[] d = read(am, path);
        if (startsWith(d, MAGIC)) {
            System.arraycopy(PNG, 0, d, 0, PNG.length);
            for (int i = PNG.length; i < d.length; i++) d[i] ^= KEY[i % KEY.length];
        }
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inScaled = false;
        o.inPreferredConfig = Bitmap.Config.ARGB_8888;
        Bitmap b = BitmapFactory.decodeByteArray(d, 0, d.length, o);
        if (b == null) throw new IOException("cannot decode " + path);
        return b;
    }

    /** A game data file (public/config/...xml): an 8-byte magic instead of "<?xml ve", the rest XORed like images. */
    static String config(AssetManager am, String path) throws IOException {
        byte[] d = read(am, path);
        byte[] head = "<?xml ve".getBytes("UTF-8");
        if (d.length < head.length) throw new IOException("short config " + path);
        for (int i = head.length; i < d.length; i++) d[i] ^= KEY[i % KEY.length];
        System.arraycopy(head, 0, d, 0, head.length);
        return new String(d, "UTF-8");
    }

    /**
     * Draws b stretched to dst keeping its corners: the outer `inset` source pixels on every side are the frame,
     * drawn at `scale`; the middle stretches.
     */
    static void nine(Canvas c, Bitmap b, int inset, RectF dst, float scale, Paint p) {
        int w = b.getWidth(), h = b.getHeight();
        int[] sx = {0, inset, w - inset, w}, sy = {0, inset, h - inset, h};
        float d = inset * scale;
        float[] dx = {dst.left, dst.left + d, dst.right - d, dst.right};
        float[] dy = {dst.top, dst.top + d, dst.bottom - d, dst.bottom};
        Rect src = new Rect();
        RectF out = new RectF();
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                src.set(sx[j], sy[i], sx[j + 1], sy[i + 1]);
                // Half a pixel of overlap hides seams between the pieces.
                out.set(dx[j] - 0.5f, dy[i] - 0.5f, dx[j + 1] + 0.5f, dy[i + 1] + 0.5f);
                c.drawBitmap(b, src, out, p);
            }
        }
    }

    /** One frame of a TexturePacker sheet (plist format 2), e.g. frame("release/plist/popupBase.plist", "UI/popup_bg.png"). */
    static Bitmap frame(AssetManager am, String plist, String name) throws IOException {
        String s = new String(read(am, plist), "UTF-8");
        int at = s.indexOf("<key>" + name + "</key>");
        if (at < 0) throw new IOException(name + " is not in " + plist);
        String entry = s.substring(at, s.indexOf("</dict>", at));
        Matcher f = FRAME.matcher(entry);
        Matcher t = TEXTURE.matcher(s);
        if (!f.find() || !t.find()) throw new IOException("unreadable frame " + name + " in " + plist);
        int x = Integer.parseInt(f.group(1)), y = Integer.parseInt(f.group(2));
        int w = Integer.parseInt(f.group(3)), h = Integer.parseInt(f.group(4));
        Bitmap sheet = image(am, plist.substring(0, plist.lastIndexOf('/') + 1) + t.group(1));
        Bitmap out;
        if (ROTATED.matcher(entry).find()) {
            // Stored turned 90° clockwise: cut the turned box and turn it back.
            Matrix m = new Matrix();
            m.postRotate(-90);
            out = Bitmap.createBitmap(sheet, x, y, h, w, m, true);
        } else {
            out = Bitmap.createBitmap(sheet, x, y, w, h);
        }
        if (out != sheet) sheet.recycle();
        return out;
    }

    /** A bitmap font in the BMFont text format, as the game ships in public/font. */
    static final class Font {
        final int lineHeight;
        private final AssetManager am;
        private final String pagePath;
        private final SparseArray<int[]> glyphs = new SparseArray<int[]>(); // x, y, w, h, xoffset, yoffset, xadvance
        private final HashMap<Long, Integer> kerning = new HashMap<Long, Integer>();
        private Bitmap page;

        Font(AssetManager am, String name) throws IOException {
            this.am = am;
            String dir = "public/font/";
            int line = 0;
            String file = null;
            for (String row : new String(read(am, dir + name + ".fnt"), "UTF-8").split("\n")) {
                HashMap<String, String> v = fields(row);
                if (row.startsWith("common ")) line = Integer.parseInt(v.get("lineHeight"));
                else if (row.startsWith("page ") && "0".equals(v.get("id"))) file = v.get("file");
                else if (row.startsWith("char ")) {
                    glyphs.put(Integer.parseInt(v.get("id")), new int[] {
                            num(v, "x"), num(v, "y"), num(v, "width"), num(v, "height"),
                            num(v, "xoffset"), num(v, "yoffset"), num(v, "xadvance")});
                } else if (row.startsWith("kerning ")) {
                    kerning.put(pair(num(v, "first"), num(v, "second")), num(v, "amount"));
                }
            }
            if (line == 0 || file == null) throw new IOException("unreadable font " + name);
            lineHeight = line;
            pagePath = dir + file;
        }

        Bitmap page() throws IOException {
            if (page == null) page = image(am, pagePath);
            return page;
        }

        int kern(int prev, int c) {
            Integer k = prev < 0 ? null : kerning.get(pair(prev, c));
            return k == null ? 0 : k;
        }

        private static long pair(int a, int b) {
            return ((long) a << 32) | (b & 0xffffffffL);
        }

        private static int num(HashMap<String, String> v, String k) {
            return Integer.parseInt(v.get(k));
        }

        private static HashMap<String, String> fields(String row) {
            HashMap<String, String> v = new HashMap<String, String>();
            Matcher m = FIELD.matcher(row);
            while (m.find()) {
                String s = m.group(2);
                v.put(m.group(1), s.startsWith("\"") ? s.substring(1, s.length() - 1) : s);
            }
            return v;
        }
    }

    /**
     * Text in one or more bitmap fonts: each character comes from the first font that has it. Sizes are in
     * the game's design pixels; drawing multiplies them by the screen scale.
     */
    static final class Text {
        private static final String NO_LINE_START = "，。、！？：；）」』";
        private final Font[] fonts;
        final int lineHeight;

        Text(AssetManager am, String... names) throws IOException {
            fonts = new Font[names.length];
            for (int i = 0; i < names.length; i++) fonts[i] = new Font(am, names[i]);
            lineHeight = fonts[0].lineHeight;
        }

        private Font fontFor(char c) throws IOException {
            for (Font f : fonts) if (f.glyphs.get(c) != null) return f;
            throw new IOException("no glyph for U+" + Integer.toHexString(c));
        }

        /** Checks every character has a glyph and decodes the font pages the string needs. */
        void prepare(String s) throws IOException {
            for (int i = 0; i < s.length(); i++) fontFor(s.charAt(i)).page();
        }

        float width(String s) throws IOException {
            float w = 0;
            int prev = -1;
            for (int i = 0; i < s.length(); i++) {
                char c = s.charAt(i);
                Font f = fontFor(c);
                w += f.kern(prev, c) + f.glyphs.get(c)[6];
                prev = c;
            }
            return w;
        }

        /** Vertical extent of the inked pixels relative to the line top: {top, bottom}. */
        int[] inkBounds(String s) throws IOException {
            int top = Integer.MAX_VALUE, bottom = Integer.MIN_VALUE;
            for (int i = 0; i < s.length(); i++) {
                int[] g = fontFor(s.charAt(i)).glyphs.get(s.charAt(i));
                if (g[3] == 0) continue;
                top = Math.min(top, g[5]);
                bottom = Math.max(bottom, g[5] + g[3]);
            }
            return top > bottom ? new int[] {0, lineHeight} : new int[] {top, bottom};
        }

        /**
         * Breaks between words. Chinese breaks after punctuation, and between characters only inside a phrase
         * too long for one line, never before closing punctuation.
         */
        List<String> wrap(String s, float maxWidth) throws IOException {
            boolean cjk = false;
            for (int i = 0; i < s.length() && !cjk; i++) cjk = s.charAt(i) >= 0x2E80;
            List<String> tokens = new ArrayList<String>();
            if (cjk) {
                Matcher m = Pattern.compile("[^" + NO_LINE_START + "]+[" + NO_LINE_START + "]*").matcher(s);
                while (m.find()) {
                    String phrase = m.group();
                    if (width(phrase) <= maxWidth) tokens.add(phrase);
                    else for (int i = 0; i < phrase.length(); i++) tokens.add(String.valueOf(phrase.charAt(i)));
                }
            } else {
                Matcher m = Pattern.compile("\\S+\\s*").matcher(s);
                while (m.find()) tokens.add(m.group());
            }
            List<String> lines = new ArrayList<String>();
            String cur = "";
            for (String tok : tokens) {
                boolean glued = cjk && NO_LINE_START.indexOf(tok.charAt(0)) >= 0;
                if (cur.length() > 0 && !glued && width((cur + tok).trim()) > maxWidth) {
                    lines.add(cur.trim());
                    cur = tok;
                } else {
                    cur += tok;
                }
            }
            if (cur.trim().length() > 0) lines.add(cur.trim());
            return lines;
        }

        /** Draws s with its line top at (x, y) screen pixels, every design pixel scaled by scale. */
        void draw(Canvas c, String s, float x, float y, float scale, Paint p) throws IOException {
            Rect src = new Rect();
            RectF dst = new RectF();
            int prev = -1;
            for (int i = 0; i < s.length(); i++) {
                char ch = s.charAt(i);
                Font f = fontFor(ch);
                int[] g = f.glyphs.get(ch);
                x += f.kern(prev, ch) * scale;
                if (g[2] > 0 && g[3] > 0) {
                    src.set(g[0], g[1], g[0] + g[2], g[1] + g[3]);
                    float gx = x + g[4] * scale, gy = y + g[5] * scale;
                    dst.set(gx, gy, gx + g[2] * scale, gy + g[3] * scale);
                    c.drawBitmap(f.page(), src, dst, p);
                }
                x += g[6] * scale;
                prev = ch;
            }
        }
    }

    private static boolean startsWith(byte[] d, byte[] prefix) {
        if (d.length < prefix.length) return false;
        for (int i = 0; i < prefix.length; i++) if (d[i] != prefix[i]) return false;
        return true;
    }

    private static byte[] bytes(int... v) {
        byte[] b = new byte[v.length];
        for (int i = 0; i < v.length; i++) b[i] = (byte) v[i];
        return b;
    }
}
