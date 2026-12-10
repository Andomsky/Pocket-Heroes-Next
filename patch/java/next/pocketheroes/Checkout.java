package next.pocketheroes;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.util.Log;

import com.droidhang.pay.DHGooglePaymentUtil;

import org.cocos2dx.lib.Cocos2dxGLSurfaceView;

import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The checkout window ("Оформить покупку") of test builds: every real-money item is free. It shows the price
 * and what the item holds; "get" hands it over at once, as a Google Play purchase did, and the cross cancels.
 */
final class Checkout {
    private static final String PREFIX = "com.droidhang.ph.";

    // Indexed by game language: 0 en, 1 zh (traditional), 2 ru, 3 sk, 4 de. Every character must exist in the
    // game's title font (RefusalWindow.LABEL); tools/checkout_window.py checks it.
    private static final String[] TITLE_TEXT = {
        "Checkout", "確認購買", "Оформить Покупку", "Dokončiť nákup", "Kauf abschließen",
    };
    private static final String[] GET_TEXT = {"Get", "領取", "Получить", "Získať", "Erhalten"};

    // The heroes sold for money, by team index 7, 8, 9: their portraits and indexes in the hero name list.
    // Read from the engine (UserDataManager::getHeroTeamInfo on a new game): team 7 is hero 20 Janus,
    // team 8 hero 14 Bryant, team 9 hero 26 Aeron. The order is not the order of hero.xml.
    private static final String[] HERO_ICON = {"janus", "bryant", "aeron"};
    private static final int[] HERO_NAME = {20, 14, 26};

    /** One thing the item holds: a picture from the game's sprite sheets and an optional caption. */
    static final class Entry {
        final String plist, frame, caption;

        Entry(String plist, String frame, String caption) {
            this.plist = "release/plist/" + plist + ".plist";
            this.frame = frame;
            this.caption = caption;
        }
    }

    /** What the window shows for one item: its price (null if unknown) and its contents. */
    static final class Item {
        String price;
        final List<Entry> entries = new ArrayList<Entry>();
    }

    private Checkout() {}

    static String title(int lang) {
        return TITLE_TEXT[lang];
    }

    static String get(int lang) {
        return GET_TEXT[lang];
    }

    /** The price and contents of a Google Play item id, from the game's own data. */
    static Item describe(String sku, GameData d) {
        Item item = new Item();
        String id = sku.startsWith(PREFIX) ? sku.substring(PREFIX.length()) : sku;
        Matcher m;
        if ((m = match("pid(?:crazydiscount)?coin(\\d)", id)) != null) {
            int n = Integer.parseInt(m.group(1));
            item.price = d.dollars("coinPrice" + n);
            item.entries.add(coins(n + 1, d.number("coin" + n)));
        } else if ((m = match("pid(?:crazydiscount)?crystals(\\d)", id)) != null) {
            int n = Integer.parseInt(m.group(1));
            item.price = d.dollars("crystalPrice" + n);
            item.entries.add(crystals(n + 1, d.number("crystal" + n)));
        } else if ((m = match("pid(?:discount)?unlockhero(\\d)", id)) != null) {
            int team = 7 + Integer.parseInt(m.group(1));
            item.price = d.dollars("unlockHero" + team);
            item.entries.add(hero(team, d));
        } else if ((m = match("pidrookie(\\d)\\d?", id)) != null) {
            int n = Integer.parseInt(m.group(1));
            item.price = d.dollars("rookieGifts" + n + "0");
            String k = "rookieGifts" + n;
            if (d.number(k + "1") > 0) item.entries.add(crystals(4, d.number(k + "1")));
            if (d.number(k + "2") > 0) item.entries.add(coins(4, d.number(k + "2")));
            if (d.number(k + "3") > 0) item.entries.add(infiniteLife(d));
            if (d.number(k + "4") > 0) item.entries.add(hero(d.number("rookieGiftsHeroTeamID" + n), d));
        } else if (match("pid(?:discount)?infinitelife\\d", id) != null) {
            item.price = d.dollars("buyInfLife");
            item.entries.add(infiniteLife(d));
        } else if ("soffer0".equals(id)) {
            item.price = d.dollars("ultraPack0");
            item.entries.add(crystals(5, d.number("ultraPack_crystal0")));
            item.entries.add(coins(6, d.number("ultraPack_coin0")));
        } else if ("ticket0".equals(id)) {
            item.price = d.dollars("pvpTicket");
            item.entries.add(new Entry("pvpTicket", "UI/ladders_ticket_icon_more.png", null));
        } else if ("revive".equals(id)) {
            item.price = d.dollars("gameRevive");
            item.entries.add(new Entry("revive", "revive/head.png", d.word("revive_game")));
        } else if ((m = match("christmas(\\d)", id)) != null) {
            item.price = d.dollars("christmas" + m.group(1));
            item.entries.add(gift());
        } else if ((m = match("package(\\d)", id)) != null) {
            item.price = d.dollars("gearGift" + (Integer.parseInt(m.group(1)) - 1));
            item.entries.add(gift());
        } else {
            item.entries.add(gift()); // an id this table does not know: still free, shown as a gift
        }
        return item;
    }

    private static Matcher match(String regex, String id) {
        Matcher m = Pattern.compile(regex).matcher(id);
        return m.matches() ? m : null;
    }

    private static Entry coins(int picture, int amount) {
        return new Entry("bank", "UI/bank_coins_" + picture + ".png", amount > 0 ? "x" + amount : null);
    }

    private static Entry crystals(int picture, int amount) {
        return new Entry("bank", "UI/bank_crystal_" + picture + ".png", amount > 0 ? "x" + amount : null);
    }

    private static Entry infiniteLife(GameData d) {
        return new Entry("discount", "UI/discount_icon_infinityfood.png", d.word("popup_rookie_infinity"));
    }

    private static Entry hero(int team, GameData d) {
        int i = Math.max(0, Math.min(2, team - 7));
        return new Entry("discount", "UI/discount_icon_hero_" + HERO_ICON[i] + ".png", d.heroName(HERO_NAME[i]));
    }

    private static Entry gift() {
        return new Entry("ui0", "UI/bank_ui_icon_gift.png", null);
    }

    /** Called on the game's thread instead of a Google Play purchase. */
    static void show(final Activity a, final String sku, final String payload) {
        if (a == null) {
            Log.w(Patch.TAG, "checkout without an activity");
            return;
        }
        a.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                int lang = Patch.language();
                Runnable get = new Runnable() {
                    @Override
                    public void run() {
                        deliver(sku, payload);
                    }
                };
                try {
                    Item item = describe(sku, GameData.load(a.getAssets(), lang));
                    CheckoutWindow.show(a, lang, item, get);
                } catch (Throwable t) {
                    // The styled window must never take the game down: fall back to a plain dialog.
                    Log.w(Patch.TAG, "styled checkout window failed", t);
                    final Runnable deliver = get;
                    new AlertDialog.Builder(a)
                            .setTitle(title(lang))
                            .setMessage(sku)
                            .setPositiveButton(get(lang), new DialogInterface.OnClickListener() {
                                @Override
                                public void onClick(DialogInterface dialog, int which) {
                                    deliver.run();
                                }
                            })
                            .setNegativeButton(android.R.string.cancel, null)
                            .show();
                }
            }
        });
    }

    /** What Google Play's purchase callback did: the engine hands the item over on its own thread. */
    private static void deliver(String sku, String payload) {
        Log.i(Patch.TAG, "free purchase: " + sku);
        DHGooglePaymentUtil.paidOk(sku, payload, Cocos2dxGLSurfaceView.getInstance());
    }
}
