package next.pocketheroes;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;

/**
 * Prints what the checkout window shows for each item id, one line per item and language, for
 * tools/checkout_window.py: sku TAB lang TAB price TAB plist|frame|caption TAB ...
 *
 *   java next.pocketheroes.CheckoutDump PRICE_XML STRINGS_DIR SKU...
 */
public final class CheckoutDump {
    private static final String[] LANGS = {"us", "zh", "ru", "sk", "de"};

    public static void main(String[] args) throws Exception {
        String price = new String(Files.readAllBytes(Paths.get(args[0])), StandardCharsets.UTF_8);
        for (int lang = 0; lang < LANGS.length; lang++) {
            String strings = new String(Files.readAllBytes(Paths.get(args[1], LANGS[lang] + ".xml")),
                    StandardCharsets.UTF_8);
            GameData d = new GameData(price, strings);
            for (int i = 2; i < args.length; i++) {
                Checkout.Item item = Checkout.describe(args[i], d);
                StringBuilder sb = new StringBuilder(args[i]).append('\t').append(lang).append('\t')
                        .append(item.price == null ? "" : item.price);
                for (Checkout.Entry e : item.entries) {
                    sb.append('\t').append(e.plist).append('|').append(e.frame).append('|')
                            .append(e.caption == null ? "" : e.caption);
                }
                System.out.println(sb);
            }
        }
    }
}
