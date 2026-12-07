package com.hz.game.be.util;

public class BEUtil {
    public static native void nAddCoins(int n);
    public static native void nSelectLanguage(int lang);
    public static native void nCompletedVideo();
    public static native void nOnRated();
    public static native void nOnWindowFocusChanged(int focused);
    public static native void nPostDHNotificationLevelRank(int rank);
    public static native void nPostGoogleSignInMsg();
    public static native void nPostGoogleSignOutMsg();
    public static native int nVP(String s);
}
