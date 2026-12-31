package io.github.gminustwo.replumbed;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowManager;

/**
 * The DS's lower screen on a display of its own: the lower one of a handheld with two (a presentation display beside the default one).
 * The program (pc/frontend/second_screen.cpp) asks for it, draws into its surface and takes its touches as the DS's stylus.
 *
 * The window never takes the focus: a second one that did would take the controller away from the game's when the lower screen is touched.
 * It is there while the activity is in front, and goes before the activity pauses: the program still runs then, to let go of the surface.
 */
final class BottomDisplay {
    private final Activity activity;
    private final DisplayManager displays;
    private final DisplayManager.DisplayListener listener;
    private Screen screen;
    private boolean wanted, resumed;

    BottomDisplay(Activity activity) {
        this.activity = activity;
        displays = (DisplayManager) activity.getSystemService(Context.DISPLAY_SERVICE);
        listener = new DisplayManager.DisplayListener() {
            @Override public void onDisplayAdded(int id) { update(); }
            @Override public void onDisplayChanged(int id) { update(); }
            @Override public void onDisplayRemoved(int id) {
                if (screen != null && screen.getDisplay().getDisplayId() == id) hide();
                update();
            }
        };
        displays.registerDisplayListener(listener, new Handler(Looper.getMainLooper()));
        there(pick() != null);
    }

    void want(boolean on) { wanted = on; update(); }
    void onResume() { resumed = true; update(); }
    void onPause() { resumed = false; hide(); }
    void onDestroy() { displays.unregisterDisplayListener(listener); hide(); }

    /** A presentation display that is on and isn't the activity's, or null. */
    private Display pick() {
        final int own = activity.getWindowManager().getDefaultDisplay().getDisplayId();
        for (Display d : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION))
            if (d.getDisplayId() != own && d.getState() != Display.STATE_OFF) return d;
        return null;
    }

    private void update() {
        final Display display = pick();
        there(display != null);
        if (!wanted || !resumed || display == null || activity.isFinishing()) {
            hide();
            return;
        }
        if (screen != null) return;
        final Screen next = new Screen(activity, display);
        try {
            next.show();
            screen = next;
        } catch (WindowManager.InvalidDisplayException e) {
            Log.w("replumbed", "the second display: " + e);
        }
    }

    private void hide() {
        if (screen == null) return;
        final Screen gone = screen;
        screen = null;
        gone.dismiss();     // (surfaceDestroyed comes first)
    }

    private static final class Screen extends Presentation {
        Screen(Context context, Display display) { super(context, display); }

        @Override
        protected void onCreate(Bundle state) {
            super.onCreate(state);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                    | WindowManager.LayoutParams.FLAG_FULLSCREEN);
            final SurfaceView view = new SurfaceView(getContext());
            view.getHolder().addCallback(new SurfaceHolder.Callback() {
                @Override public void surfaceCreated(SurfaceHolder holder) {}
                @Override public void surfaceChanged(SurfaceHolder holder, int format, int w, int h) { surface(holder.getSurface(), w, h); }
                @Override public void surfaceDestroyed(SurfaceHolder holder) { surface(null, 0, 0); }
            });
            view.setOnTouchListener((v, e) -> {
                final int action = e.getActionMasked();
                if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_MOVE) touch(true, e.getX(), e.getY());
                else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) touch(false, e.getX(), e.getY());
                return true;
            });
            setContentView(view);
        }
    }

    // The program's (pc/frontend/second_screen.cpp).
    /** Whether there is a display for it. */
    static native void there(boolean is);
    /** Where to draw, its size; null: not anymore (it returns when the program has let go of it). */
    static native void surface(Surface surface, int width, int height);
    /** A finger on it, in the surface's pixels. */
    static native void touch(boolean down, float x, float y);
}
