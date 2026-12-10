package next.pocketheroes;

/**
 * Calls into the game engine that the game's own Java code has no way to make; libphx.so (the translator)
 * implements them by running the engine's functions. Call them on the GL thread only, as the engine's natives.
 */
public final class Engine {
    private Engine() {
    }

    /** Gives n goblin coins as the game does: counter, sound, labels and the achievement that counts them. */
    public static native void addGoblinCoins(int n);
}
