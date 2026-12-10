package org.cocos2dx.lib;

import java.util.HashMap;

// Stand-in for the game's class on the Linux test host. gen_standins.py adds the natives and the
// other methods from the real class; here is what needs real behaviour.
public class Cocos2dxHelper {
    static final HashMap<String, Object> prefs = new HashMap<>();

    public static String getCocos2dxPackageName() { return "com.droidhang.ph"; }
    public static String getCocos2dxWritablePath() {
        String dir = System.getProperty("phx.files", "build/translator-host/files");
        new java.io.File(dir).mkdirs();
        return new java.io.File(dir).getAbsolutePath();
    }
    public static String getCurrentLanguage() { return System.getProperty("phx.language", "en"); }
    public static String getDeviceModel() { return "Linux test host"; }

    public static boolean getBoolForKey(String key, boolean dflt) { return (Boolean) prefs.getOrDefault(key, dflt); }
    public static int getIntegerForKey(String key, int dflt) { return (Integer) prefs.getOrDefault(key, dflt); }
    public static float getFloatForKey(String key, float dflt) { return (Float) prefs.getOrDefault(key, dflt); }
    public static double getDoubleForKey(String key, double dflt) { return (Double) prefs.getOrDefault(key, dflt); }
    public static String getStringForKey(String key, String dflt) { return (String) prefs.getOrDefault(key, dflt); }
    public static void setBoolForKey(String key, boolean v) { put(key, v); }
    public static void setIntegerForKey(String key, int v) { put(key, v); }
    public static void setFloatForKey(String key, float v) { put(key, v); }
    public static void setDoubleForKey(String key, double v) { put(key, v); }
    public static void setStringForKey(String key, String v) { put(key, v); }

    // -Dphx.prefs=true prints every setting the game saves.
    private static void put(String key, Object v) {
        if (Boolean.getBoolean("phx.prefs")) System.out.println("harness: pref " + key + " = " + v);
        prefs.put(key, v);
    }
}
