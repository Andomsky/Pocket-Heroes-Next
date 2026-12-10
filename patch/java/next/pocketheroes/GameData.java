package next.pocketheroes;

import android.content.res.AssetManager;

import java.io.IOException;
import java.util.HashMap;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** The game's own numbers and words, read from its data files in the APK. */
final class GameData {
    // String files per game language: 0 en, 1 zh, 2 ru, 3 sk, 4 de.
    private static final String[] STRINGS = {"us", "zh", "ru", "sk", "de"};
    private static final Pattern VALUE = Pattern.compile("<(\\w+)>([^<]*)</\\1>");
    private static final Pattern KEYED = Pattern.compile("<i key\\s*=\\s*\"([^\"]+)\">([^<]*)</i>");
    private static final Pattern HERO = Pattern.compile("<i index=\"(\\d+)\">([^<]*)</i>");

    private final HashMap<String, String> price = new HashMap<String, String>();
    private final HashMap<String, String> words = new HashMap<String, String>();
    private final HashMap<String, String> heroes = new HashMap<String, String>();
    private final String sign;

    /** The game's prices and its words in one language (0 en, 1 zh, 2 ru, 3 sk, 4 de). */
    static GameData load(AssetManager am, int lang) throws IOException {
        return new GameData(GameAssets.config(am, "public/config/price.xml"),
                GameAssets.config(am, "public/config/string/" + STRINGS[lang] + ".xml"));
    }

    /** From the decrypted price.xml and string file; tools/checkout_window.py builds it on a desktop JVM. */
    GameData(String p, String t) {
        Matcher m = VALUE.matcher(p);
        while (m.find()) price.put(m.group(1), m.group(2).trim());
        Matcher s = Pattern.compile("<us sign=\"([^\"]*)\"").matcher(p);
        sign = s.find() ? s.group(1) : "$";

        Matcher k = KEYED.matcher(t);
        while (k.find()) words.put(k.group(1), unescape(k.group(2)));
        int from = t.indexOf("<heroname>"), to = t.indexOf("</heroname>");
        if (from >= 0 && to > from) {
            Matcher h = HERO.matcher(t.substring(from, to));
            while (h.find()) heroes.put(h.group(1), unescape(h.group(2)));
        }
    }

    /** A number from price.xml, e.g. number("crystal3") is the crystals in the fourth pack; 0 if absent. */
    int number(String key) {
        try {
            return Integer.parseInt(price.get(key));
        } catch (RuntimeException e) {
            return 0;
        }
    }

    /** The price the game shows for a price key, e.g. "$9.99" for "ultraPack0"; null if it has none. */
    String dollars(String key) {
        String v = key == null ? null : price.get(key);
        return v == null ? null : sign + v;
    }

    /** One of the game's own words, e.g. word("popup_rookie_infinity"); null if absent. */
    String word(String key) {
        return words.get(key);
    }

    /** A hero's name by its index in the game's hero name list. */
    String heroName(int index) {
        return heroes.get(String.valueOf(index));
    }

    private static String unescape(String s) {
        return s.replace("&#x0A;", " ").replace("&amp;", "&").replace("&lt;", "<").replace("&gt;", ">").trim();
    }
}
