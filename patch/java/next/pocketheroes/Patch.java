package next.pocketheroes;

import android.app.Activity;
import android.content.Context;
import android.content.SharedPreferences;
import android.opengl.GLSurfaceView;
import android.os.Build;
import android.util.Log;

import com.hz.game.be.sns.DHFacebook;
import com.hz.game.be.util.BEUtil;

import java.lang.reflect.Method;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.Locale;

/**
 * Entry points that the patched game code calls instead of dead services.
 * Every public method here is referenced from smali edits made by tools/patch_smali.py.
 */
public final class Patch {
    static final String TAG = "PocketHeroesNext";
    private static final String PREFS = "pocket_heroes_next";

    private static final long VIDEO_WINDOW_MS = 5L * 60 * 60 * 1000;
    private static final int VIDEO_REWARDS_PER_WINDOW = 5;

    private static Activity activity;

    private Patch() {}

    /** Called right after GameActivity.onCreate's super call. */
    public static void onCreate(Activity a) {
        activity = a;
        if (Flags.TEST_BUILD) {
            Journal.start(a);
        }
        requestStorageOnce(a);
    }

    static Activity activity() {
        return activity;
    }

    static SharedPreferences prefs(Context c) {
        return c.getApplicationContext().getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    // --- Purchases ------------------------------------------------------

    /**
     * Replaces DHGooglePaymentUtil.purchase: no Google Play payments any more. Test builds hand the item over
     * for free through the checkout window, so testers can reach every level quickly; the final build refuses.
     */
    public static void purchase(String sku, String payload) {
        if (Flags.TEST_BUILD) {
            Log.i(TAG, "checkout: " + sku);
            Checkout.show(activity, sku, payload);
            return;
        }
        Log.i(TAG, "purchase refused: " + sku);
        Refusal.show(activity, Refusal.PURCHASE);
    }

    /** Replaces BEUtil.openOfferWall: Tapjoy and SponsorPay are dead. */
    public static void offerWall() {
        Log.i(TAG, "offer wall refused");
        Refusal.show(activity, Refusal.OFFERS);
    }

    // --- Edit boxes -----------------------------------------------------

    /**
     * Called at the start of DHEditBox.showEditBox and showEditBox2 (GL thread) with the box's title and the
     * game's length limit; returns the limit the box gets.
     */
    public static int editBoxShown(String title, int limit) {
        return PromoCode.onEditBoxShown(title, limit);
    }

    /**
     * Replaces DHEditBox.access$0, which hands the confirmed text to the engine on the GL thread.
     * True: the text was the test builds' promo code and is already handled; false: the game gets it.
     */
    public static boolean editBoxText(String text) {
        return PromoCode.onEditBoxText(text);
    }

    // --- Language -------------------------------------------------------

    /**
     * Engine language number, from BEUtil.changeLanguage (the player's choice) and
     * BEUtil.selectLanguage (the current one, when the picker opens):
     * 0 en, 2 ru, 3 sk, 4 de, 5 zh (traditional); 1 is never offered by the picker.
     * Stored as our own index: 0 en, 1 zh, 2 ru, 3 sk, 4 de.
     */
    public static void onLanguage(int engineLanguage) {
        int index = engineLanguage == 5 ? 1 : engineLanguage;
        if (activity != null && index >= 0 && index <= 4) {
            prefs(activity).edit().putInt("language", index).apply();
        }
    }

    static int language() {
        if (activity != null) {
            int saved = prefs(activity).getInt("language", -1);
            if (saved >= 0) {
                return saved;
            }
        }
        String lang = Locale.getDefault().getLanguage();
        if ("zh".equals(lang)) return 1;
        if ("ru".equals(lang)) return 2;
        if ("sk".equals(lang)) return 3;
        if ("de".equals(lang)) return 4;
        return 0;
    }

    // --- Video rewards --------------------------------------------------

    /** Replaces BEUtil.isVideoAdAvailable: at most 5 rewards in any 5 hours; no limit in test builds. */
    public static boolean isVideoAvailable() {
        if (activity == null) {
            return false;
        }
        if (Flags.TEST_BUILD) {
            return true;
        }
        return recentVideoRewards(System.currentTimeMillis()).size() < VIDEO_REWARDS_PER_WINDOW;
    }

    /** Replaces BEUtil.playVideoAd: no video, the reward is granted at once. */
    public static void playVideo() {
        if (!isVideoAvailable()) {
            Log.i(TAG, "video reward refused: limit reached");
            return;
        }
        long now = System.currentTimeMillis();
        ArrayList<Long> times = recentVideoRewards(now);
        times.add(now);
        StringBuilder sb = new StringBuilder();
        for (Long t : times) {
            if (sb.length() > 0) sb.append(',');
            sb.append(t);
        }
        prefs(activity).edit().putString("video_rewards", sb.toString()).apply();
        Log.i(TAG, "video reward granted");
        BEUtil.completedVideo();
    }

    private static ArrayList<Long> recentVideoRewards(long now) {
        ArrayList<Long> out = new ArrayList<Long>();
        String raw = prefs(activity).getString("video_rewards", "");
        for (String part : raw.split(",")) {
            if (part.length() == 0) continue;
            try {
                long t = Long.parseLong(part);
                // A reward from the future means the clock went back: forget it.
                if (t > now - VIDEO_WINDOW_MS && t <= now) {
                    out.add(t);
                }
            } catch (NumberFormatException ignored) {
                // skip a damaged entry
            }
        }
        return out;
    }

    // --- Device id ------------------------------------------------------

    /** Replaces IMEI: a random 15-digit id, generated once and kept. */
    public static String deviceId(Context c) {
        SharedPreferences p = prefs(c);
        String id = p.getString("device_id", null);
        if (id == null) {
            SecureRandom r = new SecureRandom();
            StringBuilder sb = new StringBuilder("35");
            while (sb.length() < 15) {
                sb.append((char) ('0' + r.nextInt(10)));
            }
            id = sb.toString();
            p.edit().putString("device_id", id).apply();
        }
        return id;
    }

    // --- Facebook -------------------------------------------------------

    public static final int FB_OPEN_SESSION = 0;
    public static final int FB_MY_INFO = 1;
    public static final int FB_FRIENDS_INFO = 2;
    public static final int FB_SEND_REQUEST = 3;
    public static final int FB_SHARE = 4;
    public static final int FB_RECEIVE_REQUESTS = 5;
    public static final int FB_RECEIVE_REQUEST = 6;
    public static final int FB_DELETE_REQUEST = 7;
    public static final int FB_DELETE_REQUESTS = 8;

    /**
     * Facebook login is off: answer every Facebook call with its failure callback, except sharing.
     * Sharing can no longer reach anyone, so the share button of an achievement gives its reward at once
     * (in every build): the engine is told the post went out, and tools/patch_native.py lets the button
     * skip its Facebook login check.
     */
    public static void facebookFail(GLSurfaceView gl, final int what, final String arg) {
        Log.i(TAG, what == FB_SHARE ? "facebook share answered as done" : "facebook call refused: " + what);
        if (gl == null) {
            return;
        }
        gl.queueEvent(new Runnable() {
            @Override
            public void run() {
                switch (what) {
                    case FB_OPEN_SESSION: DHFacebook.nOnOpenSessionFail(); break;
                    case FB_MY_INFO: DHFacebook.nOnGetMyInfoFail(); break;
                    case FB_FRIENDS_INFO: DHFacebook.nOnGetFriendsInfoFail(); break;
                    case FB_SEND_REQUEST: DHFacebook.nOnSendRequestFail(); break;
                    case FB_SHARE: DHFacebook.nOnShareSucceed(); break;
                    case FB_RECEIVE_REQUESTS: DHFacebook.nOnReceiveRequestsFail(); break;
                    case FB_RECEIVE_REQUEST: DHFacebook.nOnReceiveRequestFail(arg == null ? "" : arg); break;
                    case FB_DELETE_REQUEST: DHFacebook.nOnDeleteRequestFail(arg == null ? "" : arg); break;
                    case FB_DELETE_REQUESTS: DHFacebook.nOnDeleteRequestsFail(arg == null ? "" : arg); break;
                    default: break;
                }
            }
        });
    }

    // --- Storage permission ---------------------------------------------

    private static final String STORAGE = "android.permission.WRITE_EXTERNAL_STORAGE";

    /** The game backs up saves to shared storage: ask for "Files" once, at first launch. */
    private static void requestStorageOnce(Activity a) {
        if (Build.VERSION.SDK_INT < 23) {
            return;
        }
        SharedPreferences p = prefs(a);
        if (p.getBoolean("storage_asked", false)) {
            return;
        }
        try {
            Method check = Context.class.getMethod("checkSelfPermission", String.class);
            int state = (Integer) check.invoke(a, STORAGE);
            if (state != 0) { // PackageManager.PERMISSION_GRANTED
                Method request = Activity.class.getMethod("requestPermissions", String[].class, int.class);
                request.invoke(a, new String[] {STORAGE}, 0x5048);
            }
            p.edit().putBoolean("storage_asked", true).apply();
        } catch (Exception e) {
            Log.w(TAG, "storage permission request failed", e);
        }
    }
}
