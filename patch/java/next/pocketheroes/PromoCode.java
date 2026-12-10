package next.pocketheroes;

import android.app.Activity;
import android.content.res.AssetManager;
import android.util.Log;
import android.widget.Toast;

import java.io.IOException;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The test builds' own promo code. The game has no way to buy goblin coins, and its promo codes were checked
 * by a server that is gone; in test builds "GetToken N" typed into the store's promo code box gives N goblin
 * coins at once. Every other text, and every other edit box (hero names), goes to the game as before.
 */
final class PromoCode {
    /** The most one code gives, far below what the game's coin counter holds. */
    static final int MAX_TOKENS = 1000000;
    private static final Pattern GET_TOKEN = Pattern.compile("(?i)get\\s*token\\s*(\\d*)");

    /** Title of the edit box on screen, from DHEditBox.showEditBox(2), called on the GL thread. */
    private static volatile String title;

    private PromoCode() {
    }

    static void onEditBoxShown(String boxTitle) {
        title = boxTitle;
    }

    /** The text the player confirmed, on the GL thread. True when it was ours and the game must not see it. */
    static boolean onEditBoxText(String text) {
        if (!Flags.TEST_BUILD || text == null) {
            return false;
        }
        Matcher m = GET_TOKEN.matcher(text.trim());
        if (!m.matches()) {
            return false;
        }
        Activity a = Patch.activity();
        if (a == null || !isPromoBox(a.getAssets(), title)) {
            return false;
        }
        GameData words = words(a.getAssets(), Patch.language());
        long n = m.group(1).isEmpty() || m.group(1).length() > 9 ? 0 : Long.parseLong(m.group(1));
        if (n < 1 || n > MAX_TOKENS) {
            Log.i(Patch.TAG, "promo code: bad amount in " + text);
            toast(a, words == null ? "GetToken 1.." + MAX_TOKENS
                    : words.word("promo_code_invalid") + " GetToken 1.." + MAX_TOKENS);
            return true;
        }
        Engine.addGoblinCoins((int) n);
        Log.i(Patch.TAG, "promo code: " + n + " goblin coins");
        toast(a, words == null ? "+" + n
                : words.word("promo_code_active_succeed") + " +" + n + " " + words.word("notices_item_goblin_coin"));
        return true;
    }

    /** Whether the edit box is the store's promo code box: its title is promo_code_title in any game language. */
    private static boolean isPromoBox(AssetManager am, String boxTitle) {
        if (boxTitle == null) {
            return false;
        }
        for (int lang = 0; lang < 5; lang++) {
            GameData d = words(am, lang);
            if (d != null && boxTitle.trim().equals(d.word("promo_code_title"))) {
                return true;
            }
        }
        return false;
    }

    private static GameData words(AssetManager am, int lang) {
        try {
            return GameData.load(am, lang);
        } catch (IOException e) {
            Log.w(Patch.TAG, "promo code: cannot read the game's words", e);
            return null;
        }
    }

    private static void toast(final Activity a, final String text) {
        a.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                Toast.makeText(a, text, Toast.LENGTH_LONG).show();
            }
        });
    }
}
