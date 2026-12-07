package org.cocos2dx.lib;

public class Cocos2dxRenderer {
    public static native void nativeDeleteBackward();
    public static native String nativeGetContentText();
    public static native void nativeInit(int w, int h, android.content.Context context, android.opengl.GLSurfaceView view);
    public static native void nativeInsertText(String text);
    public static native boolean nativeKeyDown(int key);
    public static native void nativeOnPause();
    public static native void nativeOnResume();
    public static native void nativeRender();
    public static native void nativeTouchesBegin(int id, float x, float y);
    public static native void nativeTouchesCancel(int[] ids, float[] xs, float[] ys);
    public static native void nativeTouchesEnd(int id, float x, float y);
    public static native void nativeTouchesMove(int[] ids, float[] xs, float[] ys);
}
