package org.cocos2dx.lib;

// Stand-in for the game's class on the Linux test host: the natives, and the Java methods the game calls.
public class Cocos2dxHelper {
    public static native void nativeSetApkPath(String path);
    public static native void nativeSetEditTextDialogResult(byte[] text);
}
