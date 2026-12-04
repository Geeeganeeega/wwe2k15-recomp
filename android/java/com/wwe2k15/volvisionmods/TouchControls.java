package com.wwe2k15.volvisionmods;

import android.app.Activity;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.hardware.input.InputManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;

/**
 * On-screen touch controls laid out for WWE 2K15 (not a generic Xbox pad): every button is named after what it does in
 * a match. They drive a virtual gamepad in libmain (touch_pad.cpp) that joins player 1 next to any real controller.
 *
 * Layout (a gamepad): LT / LB and RT / RB at the top corners (LT = run while held, like a real pad), BACK, MENU (the
 * pause menu) and START at the top centre with the LS / RS stick clicks, the left stick (appears where the left thumb
 * lands; it only walks), the D-pad around its TAUNT tile, the right stick (move the opponent; tap = store
 * a finisher) and Y X A B. The game's own menus work with the stick, A and B.
 *
 * Look ("Emerald Chrome", made by Shadow Xavier): silver chrome rims, dark green-black bodies, neon green labels and an
 * emerald MENU orb, each control in a thin green slot ring, with a soft dark
 * shadow and halo so they stay visible over bright arenas ("Control shadow": off / soft / strong). Every piece is
 * drawn once into a cached Bitmap when the layout, size or shadow setting changes; onDraw only blits them.
 *
 * Shown according to the launcher's "Touch controls" setting: automatic (hidden while a controller is connected),
 * always or never. The overlay is a panel window, because the game surface is placed on top of the activity window.
 * The arrow (top right) collapses the buttons (only it and PAUSE stay) and brings them back; holding it opens the
 * layout editor: drag any button, tap one and use − / + to resize it ("touch_layout" in the launcher's preferences).
 * "Button size" (launcher) scales everything toward its corner, so the middle of the screen stays free.
 */
final class TouchControls extends View implements InputManager.InputDeviceListener {
    // SDL_GamepadButton / SDL_GamepadAxis numbers.
    private static final int A = 0, B = 1, X = 2, Y = 3, BACK = 4, START = 6, LS = 7, RS = 8, LB = 9, RB = 10,
            UP = 11, DOWN = 12, LEFT = 13, RIGHT = 14;
    private static final int AX_LX = 0, AX_LY = 1, AX_RX = 2, AX_RY = 3, AX_LT = 4, AX_RT = 5;
    private static final int TRIGGER = 100;  // button ids >= TRIGGER are trigger axes (id - TRIGGER)

    static native boolean nativeAttach();
    static native void nativeDetach();
    static native void nativeButton(int button, boolean down);
    static native void nativeAxis(int axis, float value);

    /** A round button: position and radius in fractions of the screen height (x from the left or right edge). */
    private static final class Btn {
        final String label, sub;
        final int id, color;
        final float dfx, dfy, dfr;  // defaults
        float fx, fy, fr;
        final boolean fromRight;
        boolean center;          // anchored to the screen's centre line (fx signed, in screen heights)
        int shape;               // SH_* below
        float slot = 1.35f;      // slot ring diameter / button diameter
        float pillW = 0f;        // pills: width / height
        float cx, cy, r;
        Bitmap slotBmp;          // the slot ring (not scaled when pressed)
        int pointer = -1;
        long downTime;
        Bitmap normal, pressed;  // cached look (built in place())
        int builtFor;            // the radius the bitmaps were made for
        boolean visPressed;
        long visReleased;        // for the 80 ms spring back
        Btn(String label, String sub, int id, int color, boolean fromRight, float fx, float fy, float fr) {
            this.label = label; this.sub = sub; this.id = id; this.color = color;
            this.fromRight = fromRight; this.fx = dfx = fx; this.fy = dfy = fy; this.fr = dfr = fr;
        }
    }

    // Shapes.
    private static final int SH_CIRCLE = 0, SH_SQUARE = 1, SH_PILL = 2, SH_FACE = 3, SH_SMALL = 4, SH_ORB = 5;
    // Face button colours: rim (two tones) and letter.
    private static final int INK = 0xFF04200F, BRAND = 0xFF2ECC71, GREEN = 0xFF22C55E, NEON = 0xFF9DFFAE;
    // Emerald Chrome: silver rims (sweep), dark green-black bodies, neon green labels.
    private static final int[] SILVER = {0xFF7D858D, 0xFFFFFFFF, 0xFF9AA3AB, 0xFFE9EDF0, 0xFF7D858D};
    private static int[] faceColors(int id) {
        switch (id) {
            case 3: return new int[] {0xFFFFD84A, 0xFFE0A100, 0xFFFFE14D};   // Y
            case 2: return new int[] {0xFF56AEFF, 0xFF1E6FD9, 0xFF62B5FF};   // X
            case 0: return new int[] {0xFF8EDC5E, 0xFF3D9A2F, 0xFF9BE15D};   // A
            default: return new int[] {0xFFFF7A62, 0xFFD3382B, 0xFFFF7A5C};  // B
        }
    }

    // Default layout ("Emerald Chrome", same spots as "Ice White"): x / y = the centre in % of a 2400x1080 screen's width / height, d = the
    // button's diameter in % of the height, s = its slot ring's. Stored as distances from the nearer side edge in
    // screen heights (left / right controls) or from the centre line (the middle ones), so the clusters stay on
    // their edges on every screen shape.
    private static final float REF_ASPECT = 2400f / 1080f;
    private static Btn at(String label, int id, int shape, float x, float y, float d, float s) {
        boolean mid = x > 0.30f && x < 0.70f, right = x >= 0.70f;
        float fx = mid ? (x - 0.5f) * REF_ASPECT : (right ? 1f - x : x) * REF_ASPECT;
        Btn b = new Btn(label, "", id, 0, right, fx, y, d / 2f);
        b.center = mid;
        b.shape = shape;
        b.slot = s / d;
        return b;
    }
    private static Btn pill(String label, int id, float x, float y, float w, float h) {
        Btn b = at(label, id, SH_PILL, x, y, w, w);  // r = half the width (hit test and editor)
        b.pillW = w / h;
        b.slot = 1f;
        return b;
    }

    private final Btn[] buttons = {
            at("A", A, SH_FACE, 0.895f, 0.511f, 0.122f, 0.174f),
            at("X", X, SH_FACE, 0.773f, 0.511f, 0.122f, 0.174f),
            at("B", B, SH_FACE, 0.835f, 0.630f, 0.122f, 0.174f),
            at("Y", Y, SH_FACE, 0.834f, 0.387f, 0.122f, 0.174f),
            at("RT", TRIGGER + AX_RT, SH_CIRCLE, 0.948f, 0.126f, 0.148f, 0.200f),
            at("RB", RB, SH_SQUARE, 0.850f, 0.165f, 0.148f, 0.200f),
            at("LT", TRIGGER + AX_LT, SH_CIRCLE, 0.054f, 0.130f, 0.148f, 0.200f),
            at("LB", LB, SH_SQUARE, 0.154f, 0.172f, 0.148f, 0.200f),
            pill("START", START, 0.582f, 0.063f, 0.137f, 0.048f),
            pill("BACK", BACK, 0.415f, 0.063f, 0.137f, 0.048f),
            at("MENU", START, SH_ORB, 0.498f, 0.178f, 0.144f, 0.200f),  // the pause menu, as PAUSE was
            at("LS", LS, SH_SMALL, 0.359f, 0.206f, 0.096f, 0.148f),
            at("RS", RS, SH_SMALL, 0.638f, 0.209f, 0.096f, 0.148f),
            // The D-pad (TAUNT; r = its half extent) and the right stick (r = its body), drawn and handled separately;
            // listed so the editor can move and resize them.
            at("", TAUNT_PAD, SH_CIRCLE, 0.292f, 0.763f, 0.400f, 0.400f),
            at("", RS_PAD, SH_CIRCLE, 0.656f, 0.794f, 0.237f, 0.293f),
            new Btn("HIDE", "", COLLAPSE, 0, true, 0.10f, 0.055f, 0.028f),  // placed 16 dp from the corner
            // The left stick's home spot and size (outer ring 29.3 % of the height at x 13.1 %, y 47.4 %): listed last so
            // the editor can move and resize it too, and saved layouts keep their indices.
            at("", LSTICK, SH_CIRCLE, 0.131f, 0.474f, 0.293f, 0.293f),
    };
    private static final int RS_PAD = 200, COLLAPSE = 201, TAUNT_PAD = 202, LSTICK = 203;  // not gamepad buttons
    // The D-pad's four directions: pressed through press() like any button, never hit-tested as discs.
    private final Btn[] padBtns = {new Btn("", "", UP, 0, false, 0, 0, 0), new Btn("", "", LEFT, 0, false, 0, 0, 0),
            new Btn("", "", RIGHT, 0, false, 0, 0, 0), new Btn("", "", DOWN, 0, false, 0, 0, 0)};
    private static final float[] PAD_DX = {0, -1, 1, 0}, PAD_DY = {-1, 0, 0, 1};  // up, left, right, down
    private int padPointer = -1, padDir = -1;  // padDir: index in padBtns, -1 none
    private Btn byId(int id) {
        for (Btn b : buttons) if (b.id == id) return b;
        throw new IllegalStateException("no control " + id);
    }
    private Btn padBtn() { return byId(TAUNT_PAD); }
    private Btn collapseBtn() { return byId(COLLAPSE); }
    private Btn lstickBtn() { return byId(LSTICK); }
    private float scale = 1f;  // "Button size": small / medium (the design's own sizes) / large
    private boolean collapsed;
    private int collapsePointer = -1;
    private boolean collapseLong;
    private Btn rsBtn() { return byId(RS_PAD); }

    // Movement stick: appears where the left thumb lands (left half, lower part). Right stick: fixed and small.
    private int stickPointer = -1;
    private float stickBaseX, stickBaseY, stickX, stickY, stickR;
    private boolean running;     // stick pushed to the edge
    private boolean runToggled;  // RUN tapped on
    private boolean ltDown;      // what the game currently gets for LT
    private boolean vibrate;
    // Layout editor.
    private boolean editing;
    private Btn editSel, editDrag;
    private int editPointer = -1;
    private float editOffX, editOffY;
    private final RectF[] editBar = new RectF[4];  // −, +, RESET, DONE
    private int rsPointer = -1;
    private float rsCx, rsCy, rsR, rsX, rsY;
    private long rsDownTime;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), ring = new Paint(Paint.ANTI_ALIAS_FLAG),
            text = new Paint(Paint.ANTI_ALIAS_FLAG), small = new Paint(Paint.ANTI_ALIAS_FLAG);
    // Drawing the cached pieces: one Paint for all bitmaps (it carries the opacity setting), one for the pad's pressed arm.
    private final Paint blit = new Paint(Paint.FILTER_BITMAP_FLAG), armLit = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float dp;
    private Bitmap stickBase, stickThumb, stickThumbRun, rsBase, rsThumb, hideTag, showTag;
    // D-pad pieces: 4 arm buttons (normal / pressed: up, left, right, down), the TAUNT tile and one slot ring.
    private final Bitmap[] padArm = new Bitmap[4], padArmDown = new Bitmap[4];
    private Bitmap padTile, padSlot;
    private int shadowLevel;  // "Control shadow": 0 off, 1 soft, 2 strong
    private float stickHomeX, stickHomeY;
    private final RectF hideRect = new RectF();
    private final float alpha;
    private final int mode;  // 0 automatic, 1 always, 2 off
    private final Activity activity;
    private final android.content.SharedPreferences prefs;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean attached, added, shown;
    private boolean editorOnly;  // the launcher's "Edit touch layout": no game, DONE closes the screen

    /** The layout editor on its own, for the launcher (TouchLayoutActivity). */
    static TouchControls editor(Activity activity) {
        android.content.SharedPreferences p = activity.getSharedPreferences("launcher", Context.MODE_PRIVATE);
        TouchControls t = new TouchControls(activity, p, 1, 0.75f);
        t.editorOnly = true;
        t.shown = true;
        t.editing = true;
        t.collapsed = false;
        return t;
    }

    static TouchControls install(Activity activity) {
        android.content.SharedPreferences p = activity.getSharedPreferences("launcher", Context.MODE_PRIVATE);
        int mode = p.getInt("touch_mode", 0);
        if (mode == 2) return null;
        float[] alphas = {0.30f, 0.50f, 0.75f};
        TouchControls t = new TouchControls(activity, p, mode, alphas[Math.max(0, Math.min(2, p.getInt("touch_opacity", 1)))]);
        t.start();
        return t;
    }

    private TouchControls(Activity activity, android.content.SharedPreferences prefs, int mode, float alpha) {
        super(activity);
        this.activity = activity;
        this.prefs = prefs;
        this.vibrate = prefs.getBoolean("touch_vibrate", true);
        this.scale = new float[] {0.85f, 1f, 1.15f}[Math.max(0, Math.min(2, prefs.getInt("touch_size", 1)))];
        this.dp = activity.getResources().getDisplayMetrics().density;
        this.collapsed = prefs.getBoolean("touch_collapsed", false);
        this.shadowLevel = Math.max(0, Math.min(2, prefs.getInt("touch_shadow", 1)));
        loadLayout();
        this.mode = mode;
        this.alpha = alpha;
        ring.setStyle(Paint.Style.STROKE);
        ring.setColor(Color.WHITE);
        text.setColor(Color.WHITE);
        text.setTextAlign(Paint.Align.CENTER);
        text.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        small.setColor(0xCCFFFFFF);
        small.setTextAlign(Paint.Align.CENTER);
        blit.setAlpha((int) (alpha * 255));
        armLit.setColor(BRAND);
        armLit.setAlpha(110);
        setSystemUiVisibility(SYSTEM_UI_FLAG_HIDE_NAVIGATION | SYSTEM_UI_FLAG_FULLSCREEN | SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | SYSTEM_UI_FLAG_LAYOUT_STABLE | SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
    }

    private void start() {
        InputManager im = (InputManager) activity.getSystemService(Context.INPUT_SERVICE);
        im.registerInputDeviceListener(this, handler);
        handler.post(this::tryAttach);
    }

    /** The virtual pad can only be made once the game has started SDL's gamepad support: retry until then. */
    private void tryAttach() {
        if (attached) return;
        try {
            attached = nativeAttach();
        } catch (UnsatisfiedLinkError e) {
            return;  // libmain without touch support
        }
        if (!attached) {
            handler.postDelayed(this::tryAttach, 500);
            return;
        }
        updateVisibility();
    }

    void stop() {
        handler.removeCallbacksAndMessages(null);
        ((InputManager) activity.getSystemService(Context.INPUT_SERVICE)).unregisterInputDeviceListener(this);
        releaseAll();
        if (added) {
            try { activity.getWindowManager().removeView(this); } catch (RuntimeException ignored) { }
            added = false;
        }
        if (attached) {
            nativeDetach();
            attached = false;
        }
    }

    private static boolean controllerConnected() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            if ((s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }

    private void updateVisibility() {
        if (!attached) return;
        boolean want = mode == 1 || !controllerConnected();
        if (want && !added) {
            if (activity.getWindow().getDecorView().getWindowToken() == null) {
                handler.postDelayed(this::updateVisibility, 300);
                return;
            }
            WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                    WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT,
                    WindowManager.LayoutParams.TYPE_APPLICATION_PANEL,
                    WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                            | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS | WindowManager.LayoutParams.FLAG_SPLIT_TOUCH,
                    PixelFormat.TRANSLUCENT);
            lp.token = activity.getWindow().getDecorView().getWindowToken();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            try {
                activity.getWindowManager().addView(this, lp);
                added = true;
            } catch (RuntimeException e) {
                handler.postDelayed(this::updateVisibility, 1000);
                return;
            }
        }
        shown = want;
        setVisibility(want ? VISIBLE : GONE);
        if (!want) releaseAll();
    }

    @Override public void onInputDeviceAdded(int id) { updateVisibility(); }
    @Override public void onInputDeviceRemoved(int id) { updateVisibility(); }
    @Override public void onInputDeviceChanged(int id) { updateVisibility(); }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        place();
        ring.setStrokeWidth(Math.max(2f, h / 360f));
        float bw = 0.16f * h, bh = 0.09f * h, gap = 0.02f * h, x0 = w / 2f - 2 * bw - 1.5f * gap, y0 = 0.40f * h;
        for (int i = 0; i < 4; ++i) editBar[i] = new RectF(x0 + i * (bw + gap), y0, x0 + i * (bw + gap) + bw, y0 + bh);
    }

    /** Screen positions from the fractional layout; the cached pictures are (re)made here when a size changed. */
    private void place() {
        int w = getWidth(), h = getHeight();
        if (h == 0) return;
        for (Btn b : buttons) {
            if (b.id == COLLAPSE) continue;
            float k = scale;
            b.r = b.fr * h * k;
            b.cx = b.center ? w / 2f + b.fx * h * k : b.fromRight ? w - b.fx * h * k : b.fx * h * k;
            b.cy = bottomAnchored(b) ? h - (1f - b.fy) * h * k : b.fy * h * k;
            float half = b.shape == SH_PILL ? b.r / b.pillW : b.r;  // a pill's half height
            b.cx = Math.max(b.r, Math.min(w - b.r, b.cx));  // never off the screen ("Button size" large)
            b.cy = Math.max(half, Math.min(h - half, b.cy));
        }
        Btn rs = rsBtn();
        rsR = rs.r; rsCx = rs.cx; rsCy = rs.cy;
        // Left stick: its listed spot and size (default: outer ring 29.3 % of the height at x 13.1 %, y 47.4 %; the editor
        // moves and resizes it like a button); the ring is stickR * 1.25.
        Btn ls = lstickBtn();
        stickR = ls.r / 1.25f;
        stickHomeX = ls.cx;
        stickHomeY = ls.cy;
        // HIDE: a slanted tag 16 dp from the top and right edges.
        float th = Math.max(28 * dp, 0.056f * h), tw = th * 2.6f;
        hideRect.set(w - 16 * dp - tw, 16 * dp, w - 16 * dp, 16 * dp + th);
        Btn cb = collapseBtn();
        cb.cx = hideRect.centerX(); cb.cy = hideRect.centerY(); cb.r = th / 2f;
        buildPictures(h);
    }

    /** Buttons in the lower part of the screen shrink toward the bottom edge, the others toward the top. */
    private static boolean bottomAnchored(Btn b) { return b.dfy > 0.4f; }

    private void loadLayout() {
        String saved = prefs.getString("touch_layout3", "");
        for (String item : saved.split(";")) {
            String[] kv = item.split(":");
            if (kv.length != 2) continue;
            String[] v = kv[1].split(",");
            try {
                int i = Integer.parseInt(kv[0]);
                if (i < 0 || i >= buttons.length || v.length != 3) continue;
                buttons[i].fx = Float.parseFloat(v[0]);
                buttons[i].fy = Float.parseFloat(v[1]);
                buttons[i].fr = Float.parseFloat(v[2]);
            } catch (NumberFormatException ignored) { }
        }
    }

    private void saveLayout() {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < buttons.length; ++i) {
            Btn b = buttons[i];
            if (b.fx == b.dfx && b.fy == b.dfy && b.fr == b.dfr) continue;
            sb.append(i).append(':').append(b.fx).append(',').append(b.fy).append(',').append(b.fr).append(';');
        }
        prefs.edit().putString("touch_layout3", sb.toString()).apply();
    }

    // ---- input ----

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (!shown) return false;
        int action = e.getActionMasked();
        int idx = e.getActionIndex();
        if (editing) {
            editTouch(e, action, idx);
            invalidate();
            return true;
        }
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
                down(e.getPointerId(idx), e.getX(idx), e.getY(idx));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); ++i) move(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                up(e.getPointerId(idx));
                break;
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                break;
        }
        invalidate();
        return true;
    }

    private Btn hit(float x, float y) {
        Btn best = null;
        float bestD = Float.MAX_VALUE;
        for (Btn b : buttons) {
            if (b.id == RS_PAD || b.id == TAUNT_PAD || b.id == LSTICK || (collapsed && b.id != COLLAPSE && b.id != START)) continue;
            float d = (float) Math.hypot(x - b.cx, y - b.cy);
            if (b.id == COLLAPSE) {
                if (x >= hideRect.left - 8 * dp && x <= hideRect.right + 8 * dp && y >= hideRect.top - 8 * dp
                        && y <= hideRect.bottom + 8 * dp) d = 0;
                else continue;
            }
            if (d < b.r * 1.15f && d < bestD) { best = b; bestD = d; }
        }
        return best;
    }

    private void down(int pid, float x, float y) {
        Btn b = hit(x, y);
        if (b != null && b.id == COLLAPSE) {
            // Tap: collapse / expand. Hold: layout editor.
            collapsePointer = pid;
            collapseLong = false;
            handler.postDelayed(() -> {
                if (collapsePointer != pid) return;
                collapseLong = true;
                releaseAll();
                collapsed = false;
                editing = true;
                editSel = null;
                place();
                if (vibrate) performHapticFeedback(android.view.HapticFeedbackConstants.LONG_PRESS);
                invalidate();
            }, 700);
            return;
        }
        if (collapsed && (b == null || b.id != START)) return;
        if (b == null && padPointer < 0 && inPad(x, y)) {  // TAUNT cross pad
            padPointer = pid;
            updatePad(x, y);
            return;
        }
        if (b != null) {
            if (b.pointer < 0) press(b, true);
            b.pointer = pid;
            return;
        }
        if (rsPointer < 0 && Math.hypot(x - rsCx, y - rsCy) < rsR * 1.6f) {
            rsPointer = pid;
            rsDownTime = System.currentTimeMillis();
            rsX = x; rsY = y;
            sendRs();
            return;
        }
        // The stick: a touch on (or near) its own spot, wherever the layout editor put it, or anywhere in the free lower
        // left (it appears where the thumb lands).
        final boolean nearHome = Math.hypot(x - stickHomeX, y - stickHomeY) < stickR * 1.25f * 1.3f;
        if (stickPointer < 0 && (nearHome || (x < getWidth() * 0.5f && y > getHeight() * 0.35f))) {
            stickPointer = pid;
            if (nearHome) {
                stickBaseX = Math.max(stickR, Math.min(x, getWidth() - stickR));
                stickBaseY = Math.max(stickR, Math.min(y, getHeight() - stickR));
            } else {
                stickBaseX = Math.max(stickR, Math.min(x, getWidth() * 0.5f - stickR));
                stickBaseY = Math.max(getHeight() * 0.35f + stickR * 0.5f, Math.min(y, getHeight() - stickR));
            }
            stickX = x; stickY = y;
            sendStick();
        }
    }

    private void move(int pid, float x, float y) {
        if (pid == stickPointer) {
            stickX = x; stickY = y;
            sendStick();
        } else if (pid == padPointer) {
            updatePad(x, y);
        } else if (pid == rsPointer) {
            rsX = x; rsY = y;
            sendRs();
        } else {
            // Sliding a finger from one button onto another (e.g. STRIKE -> GRAPPLE) switches the press.
            for (Btn b : buttons) {
                if (b.pointer != pid) continue;
                if (Math.hypot(x - b.cx, y - b.cy) > b.r * 1.4f) {
                    Btn other = hit(x, y);
                    press(b, false);
                    b.pointer = -1;
                    if (other != null && other.pointer < 0) { other.pointer = pid; press(other, true); }
                }
                return;
            }
        }
    }

    private void up(int pid) {
        if (pid == collapsePointer) {
            collapsePointer = -1;
            if (!collapseLong) {
                releaseAll();
                collapsed = !collapsed;
                prefs.edit().putBoolean("touch_collapsed", collapsed).apply();
                if (vibrate) performHapticFeedback(android.view.HapticFeedbackConstants.VIRTUAL_KEY);
            }
            return;
        }
        if (pid == padPointer) {
            padPointer = -1;
            setPadDir(-1);
        } else if (pid == stickPointer) {
            stickPointer = -1;
            nativeAxis(AX_LX, 0); nativeAxis(AX_LY, 0);
            setRunning(false);
        } else if (pid == rsPointer) {
            rsPointer = -1;
            boolean tap = System.currentTimeMillis() - rsDownTime < 250 && Math.hypot(rsX - rsCx, rsY - rsCy) < rsR * 0.5f;
            nativeAxis(AX_RX, 0); nativeAxis(AX_RY, 0);
            if (tap) {  // a quick tap clicks the right stick (store a finisher)
                nativeButton(RS, true);
                handler.postDelayed(() -> nativeButton(RS, false), 80);
            }
        }
        for (Btn b : buttons) {
            if (b.pointer == pid) { b.pointer = -1; press(b, false); }
        }
    }

    private void releaseAll() {
        for (Btn b : buttons) if (b.pointer >= 0) { b.pointer = -1; press(b, false); }
        runToggled = false;
        if (padPointer >= 0) { padPointer = -1; setPadDir(-1); }
        if (stickPointer >= 0) { stickPointer = -1; nativeAxis(AX_LX, 0); nativeAxis(AX_LY, 0); }
        if (rsPointer >= 0) { rsPointer = -1; nativeAxis(AX_RX, 0); nativeAxis(AX_RY, 0); }
        setRunning(false);
        invalidate();
    }

    // ---- TAUNT cross pad: four zones by angle from the centre, a dead zone of 20 % in the middle; sliding from one
    // zone to another releases the old direction and presses the new one. ----

    private boolean inPad(float x, float y) {
        Btn p = padBtn();
        return Math.abs(x - p.cx) <= p.r * 1.15f && Math.abs(y - p.cy) <= p.r * 1.15f;
    }

    private void updatePad(float x, float y) {
        Btn p = padBtn();
        float dx = x - p.cx, dy = y - p.cy;
        int dir;
        if (Math.hypot(dx, dy) < p.r * 0.2f) dir = -1;
        else if (Math.abs(dx) > Math.abs(dy)) dir = dx < 0 ? 1 : 2;  // LEFT / RIGHT
        else dir = dy < 0 ? 0 : 3;                                    // UP / DOWN
        setPadDir(dir);
    }

    private void setPadDir(int dir) {
        if (dir == padDir) return;
        if (padDir >= 0) {
            Btn old = padBtns[padDir];
            old.pointer = -1;
            press(old, false);
        }
        padDir = dir;
        if (dir >= 0) {
            Btn now = padBtns[dir];
            now.pointer = padPointer;
            press(now, true);
        }
        invalidate();
    }

    private void press(Btn b, boolean down) {
        if (!attached) return;
        if (!down) {
            // A press must last a few frames, or the game (which reads the pad once a frame) can miss a quick tap.
            long held = System.currentTimeMillis() - b.downTime;
            if (held < 100) {
                handler.postDelayed(() -> { if (b.pointer < 0) press(b, false); }, 100 - held);
                return;
            }
        } else {
            b.downTime = System.currentTimeMillis();
        }
        if (b.id >= TRIGGER) {
            nativeAxis(b.id - TRIGGER, down ? 1f : 0f);
        } else {
            nativeButton(b.id, down);
        }
        if (down && vibrate) performHapticFeedback(android.view.HapticFeedbackConstants.VIRTUAL_KEY);
    }

    private void sendStick() {
        float dx = (stickX - stickBaseX) / stickR, dy = (stickY - stickBaseY) / stickR;
        float len = (float) Math.hypot(dx, dy);
        if (len > 1f) { dx /= len; dy /= len; }
        if (len < 0.12f) { dx = 0; dy = 0; }  // dead zone
        nativeAxis(AX_LX, dx);
        nativeAxis(AX_LY, dy);
        // (no auto-run: the stick only walks; run is LT, held like on a real pad)
    }

    private void setRunning(boolean run) {
        if (run == running) return;
        running = run;
        updateLt();
    }

    /** LT (run) is held while RUN is switched on or the stick is pushed past its ring. */
    private void updateLt() {
        boolean want = runToggled || running;
        if (want == ltDown || !attached) return;
        ltDown = want;
        nativeAxis(AX_LT, want ? 1f : 0f);
        invalidate();
    }

    // ---- layout editor ----

    private void editTouch(MotionEvent e, int action, int idx) {
        float x = e.getX(idx), y = e.getY(idx);
        int pid = e.getPointerId(idx);
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                if (editPointer >= 0) return;
                for (int i = 0; i < 4; ++i) {
                    if (!editBar[i].contains(x, y)) continue;
                    if (i < 2 && editSel != null) {
                        float maxR = editSel.id == TAUNT_PAD || editSel.id == RS_PAD || editSel.id == LSTICK ? 0.32f : 0.22f;
                        editSel.fr = Math.max(0.035f, Math.min(maxR, editSel.fr * (i == 0 ? 0.9f : 1.1f)));
                    } else if (i == 2) {
                        for (Btn b : buttons) { b.fx = b.dfx; b.fy = b.dfy; b.fr = b.dfr; }
                        editSel = null;
                    } else if (i == 3) {
                        editing = false;
                        editSel = null;
                        if (editorOnly) {
                            saveLayout();
                            activity.finish();
                            return;
                        }
                    }
                    saveLayout();
                    place();
                    return;
                }
                Btn best = null;
                float bestD = Float.MAX_VALUE;
                for (Btn b : buttons) {
                    if (b.id == COLLAPSE) continue;
                    float d = (float) Math.hypot(x - b.cx, y - b.cy);
                    if (d < Math.max(b.r * 1.2f, getHeight() * 0.06f) && d < bestD) { best = b; bestD = d; }
                }
                editSel = best;
                editDrag = best;
                if (best != null) {
                    editPointer = pid;
                    editOffX = best.cx - x;
                    editOffY = best.cy - y;
                }
                break;
            }
            case MotionEvent.ACTION_MOVE:
                if (editDrag == null) return;
                for (int i = 0; i < e.getPointerCount(); ++i) {
                    if (e.getPointerId(i) != editPointer) continue;
                    int w = getWidth(), h = getHeight();
                    float cx = Math.max(editDrag.r, Math.min(w - editDrag.r, e.getX(i) + editOffX));
                    float cy = Math.max(editDrag.r, Math.min(h - editDrag.r, e.getY(i) + editOffY));
                    editDrag.fx = (editDrag.center ? cx - w / 2f : editDrag.fromRight ? w - cx : cx) / (h * scale);
                    editDrag.fy = bottomAnchored(editDrag) ? 1f - (h - cy) / (h * scale) : cy / (h * scale);
                    place();
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_CANCEL:
                if (pid == editPointer || action == MotionEvent.ACTION_CANCEL) {
                    editPointer = -1;
                    editDrag = null;
                    saveLayout();
                }
                break;
        }
    }

    private void sendRs() {
        float dx = (rsX - rsCx) / rsR, dy = (rsY - rsCy) / rsR;
        float len = (float) Math.hypot(dx, dy);
        if (len > 1f) { dx /= len; dy /= len; }
        if (len < 0.25f) { dx = 0; dy = 0; }
        nativeAxis(AX_RX, dx);
        nativeAxis(AX_RY, dy);
    }

    // ---- drawing: every piece is a cached Bitmap made in place() (buildPictures); onDraw only places them ----

    @Override
    protected void onDraw(Canvas c) {
        if (!shown) return;
        if (editorOnly) c.drawColor(0xFF1B1B1F);
        if (editing) {
            fill.setColor(Color.BLACK);
            fill.setAlpha(110);
            c.drawRect(0, 0, getWidth(), getHeight(), fill);
        }
        final long now = SystemClock.uptimeMillis(), wall = System.currentTimeMillis();
        boolean animating = false;
        for (Btn b : buttons) {
            if (b.id == RS_PAD || b.id == TAUNT_PAD || b.id == COLLAPSE || b.id == LSTICK) continue;
            if (collapsed && b.id != START) continue;
            if (b.normal == null) continue;
            boolean down = b.pointer >= 0 || (b.id == TRIGGER + AX_LT && ltDown);
            if (!down && b.visPressed) b.visReleased = now;
            if (down && !b.visPressed) b.visReleased = 0;
            b.visPressed = down;
            // Pressed: 0.92 and the strong glow (at least 80 ms), then a spring back over 80 ms.
            float k = 1f;
            Bitmap pic = b.normal;
            long since = now - b.visReleased;
            if (down || (b.visReleased != 0 && wall - b.downTime < 80)) {  // (downTime: press(), wall clock)
                k = 0.92f;
                pic = b.pressed;
                animating = !down;
            } else if (b.visReleased != 0 && since < 80) {
                k = 0.92f + 0.08f * since / 80f;
                animating = true;
            }
            drawCentered(c, b.slotBmp, b.cx, b.cy, 1f);
            drawCentered(c, pic, b.cx, b.cy, k);
            if (editing && b == editSel) {
                ring.setAlpha(255);
                c.drawCircle(b.cx, b.cy, b.r * 1.12f, ring);
            }
        }
        if (!editing && !editorOnly) {
            // HIDE / SHOW (top right): tap to hide or show the buttons, hold to edit the layout. Never fainter than 85 %.
            int a = blit.getAlpha();
            blit.setAlpha(Math.max(a, collapsePointer >= 0 ? 255 : 217));
            Bitmap t = collapsed ? showTag : hideTag;
            if (t != null) c.drawBitmap(t, hideRect.right - t.getWidth() + tagPad(), hideRect.top - tagPad(), blit);
            blit.setAlpha(a);
        }
        if (animating) postInvalidateOnAnimation();
        if (collapsed) return;
        // D-pad (TAUNT): four buttons around the TAUNT tile, each in its slot; the held direction drawn pushed in.
        Btn pad = padBtn();
        if (padTile != null) {
            float o = pad.r * 0.77f;
            drawCentered(c, padSlot, pad.cx, pad.cy, 1f);
            drawCentered(c, padTile, pad.cx, pad.cy, 1f);
            for (int i = 0; i < 4; ++i) {
                float ax = pad.cx + PAD_DX[i] * o, ay = pad.cy + PAD_DY[i] * o;
                drawCentered(c, padSlot, ax, ay, 1f);
                boolean held = padDir == i;
                drawCentered(c, held ? padArmDown[i] : padArm[i], ax, ay, held ? 0.92f : 1f);
            }
            if (editing && pad == editSel) {
                ring.setAlpha(255);
                c.drawCircle(pad.cx, pad.cy, pad.r * 1.2f, ring);
            }
        }
        // Right stick: the thumb follows the finger inside the body and springs back to the centre.
        if (rsBase != null) {
            drawCentered(c, rsBase, rsCx, rsCy, 1f);
            float kx = rsCx, ky = rsCy;
            if (rsPointer >= 0) {
                float dx = rsX - rsCx, dy = rsY - rsCy, len = (float) Math.hypot(dx, dy);
                float max = rsR * 0.5f;
                if (len > max) { dx *= max / len; dy *= max / len; }
                kx += dx; ky += dy;
            }
            drawCentered(c, rsThumb, kx, ky, 1f);
            if (editing && rsBtn() == editSel) {
                ring.setAlpha(255);
                c.drawCircle(rsCx, rsCy, rsR * 1.3f, ring);
            }
        }
        // Movement stick: at its home while free, where the thumb landed while held.
        if (stickBase != null) {
            float bx = stickPointer >= 0 ? stickBaseX : stickHomeX;
            float by = stickPointer >= 0 ? stickBaseY : stickHomeY;
            drawCentered(c, stickBase, bx, by, 1f);
            float sx = bx, sy = by;
            if (stickPointer >= 0) {
                float dx = stickX - bx, dy = stickY - by, len = (float) Math.hypot(dx, dy);
                float max = stickR * 1.25f * 0.42f;  // the thumb stays inside the chrome body
                if (len > max) { dx *= max / len; dy *= max / len; }
                sx += dx; sy += dy;
            }
            drawCentered(c, running ? stickThumbRun : stickThumb, sx, sy, 1f);
        }
        if (editing) {
            String[] labels = {"−  SMALLER", "+  BIGGER", "RESET", "DONE"};
            text.setAlpha(255);
            text.setTextSize(getHeight() * 0.032f);
            for (int i = 0; i < 4; ++i) {
                boolean on = i >= 2 || editSel != null;
                fill.setColor(i == 3 ? GREEN : 0xFF5A5A5A);
                fill.setAlpha(on ? 230 : 90);
                c.drawRoundRect(editBar[i], 16, 16, fill);
                c.drawText(labels[i], editBar[i].centerX(), editBar[i].centerY() + text.getTextSize() * 0.35f, text);
            }
            small.setAlpha(255);
            small.setTextSize(getHeight() * 0.03f);
            c.drawText("Drag a button to move it. Tap one, then − / + to resize. DONE saves.", getWidth() / 2f, editBar[0].top - getHeight() * 0.03f, small);
        }
    }

    private void drawCentered(Canvas c, Bitmap b, float cx, float cy, float k) {
        if (b == null) return;
        if (k == 1f) {
            c.drawBitmap(b, cx - b.getWidth() / 2f, cy - b.getHeight() / 2f, blit);
            return;
        }
        c.save();
        c.scale(k, k, cx, cy);
        c.drawBitmap(b, cx - b.getWidth() / 2f, cy - b.getHeight() / 2f, blit);
        c.restore();
    }

    // ---- the cached pictures ----

    private static final int TAG_RED = 0xFFB0081C, SLOT = 0x4050E66E;  // rgba(80,230,110,.25)
    private int builtHeight, builtShadow = -1;

    private Typeface heavyItalic() {
        Typeface t = Typeface.create("sans-serif-black", Typeface.ITALIC);
        return t != null ? t : Typeface.create(Typeface.DEFAULT, Typeface.BOLD_ITALIC);
    }
    private static Typeface heavy() {
        Typeface t = Typeface.create("sans-serif-black", Typeface.NORMAL);
        return t != null ? t : Typeface.create(Typeface.DEFAULT, Typeface.BOLD);
    }
    private static Typeface heavyCondensed() {
        Typeface t = Typeface.create("sans-serif-condensed", Typeface.BOLD);
        return t != null ? t : Typeface.create(Typeface.DEFAULT, Typeface.BOLD);
    }

    private float tagPad() { return 10 * dp; }

    /** Room around each picture for its shadow (12 dp blur, 4 dp down). */
    private float shadowPad() { return 24 * dp; }

    /** Makes every picture that is missing or no longer matches its size / the shadow setting. Runs from place(). */
    private void buildPictures(int h) {
        boolean all = builtHeight != h || builtShadow != shadowLevel;
        builtHeight = h;
        builtShadow = shadowLevel;
        for (Btn b : buttons) {
            if (b.id == COLLAPSE || b.id == RS_PAD || b.id == TAUNT_PAD || b.id == LSTICK) continue;
            int key = Math.round(b.r);
            if (!all && b.normal != null && b.builtFor == key) continue;
            recycle(b.normal); recycle(b.pressed); recycle(b.slotBmp);
            b.normal = control(b, false);
            b.pressed = control(b, true);
            b.slotBmp = b.shape == SH_PILL ? null : slotRing(b.r * b.slot);
            b.builtFor = key;
        }
        Btn pad = padBtn(), rs = rsBtn();
        int padKey = Math.round(pad.r), rsKey = Math.round(rs.r);
        if (all || padTile == null || pad.builtFor != padKey) {
            recycle(padTile); recycle(padSlot);
            for (int i = 0; i < 4; ++i) { recycle(padArm[i]); recycle(padArmDown[i]); }
            float half = pad.r * 0.24f;  // button 9.6 % of the height for a 40 % pad
            for (int i = 0; i < 4; ++i) {
                padArm[i] = padButton(half, i, false);
                padArmDown[i] = padButton(half, i, true);
            }
            padTile = padTileBitmap(half);
            padSlot = slotRing(pad.r * 0.38f);
            pad.builtFor = padKey;
        }
        if (all || rsBase == null || rs.builtFor != rsKey) {
            recycle(rsBase); recycle(rsThumb);
            rsBase = stickBaseBitmap(rs.r * 1.236f, rs.r);
            rsThumb = thumbBitmap(rs.r * 0.502f, false);
            rs.builtFor = rsKey;
        }
        float ring = stickR * 1.25f;
        if (all || stickBase == null || stickBase.getWidth() != stickSide(ring)) {
            recycle(stickBase); recycle(stickThumb); recycle(stickThumbRun);
            stickBase = stickBaseBitmap(ring, ring * 0.809f);
            stickThumb = thumbBitmap(ring * 0.406f, false);
            stickThumbRun = thumbBitmap(ring * 0.406f, true);
        }
        if (all || hideTag == null) {
            recycle(hideTag); recycle(showTag);
            hideTag = tag("HIDE", hideRect.height(), true, true);
            showTag = tag("SHOW", hideRect.height(), true, false);
        }
    }

    private static void recycle(Bitmap b) { if (b != null) b.recycle(); }

    // ---- shadows: a drop shadow (black 45 %, 12 dp blur, 4 dp down) and a halo (black 30 %, 8 dp blur) under every
    // control; "Strong" 60 % / 40 %; pressed: 8 dp blur, 2 dp down. Drawn from the control's silhouette. ----

    private interface Silhouette { void draw(Canvas cv, Paint p); }

    private void shadow(Canvas cv, Silhouette s, boolean pressedLook) {
        if (shadowLevel == 0) return;
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        float drop = shadowLevel == 2 ? 0.60f : 0.45f, halo = shadowLevel == 2 ? 0.40f : 0.30f;
        p.setColor(Color.argb(Math.round(drop * 255), 0, 0, 0));
        p.setMaskFilter(new BlurMaskFilter((pressedLook ? 8 : 12) * dp, BlurMaskFilter.Blur.NORMAL));
        cv.save();
        cv.translate(0, (pressedLook ? 2 : 4) * dp);
        s.draw(cv, p);
        cv.restore();
        p.setColor(Color.argb(Math.round(halo * 255), 0, 0, 0));
        p.setMaskFilter(new BlurMaskFilter(8 * dp, BlurMaskFilter.Blur.NORMAL));
        s.draw(cv, p);
    }

    /** A thin slot ring (1.5 dp, rgba(80,230,110,.25)) with a 1 dp dark outline just outside it and a light halo. */
    private Bitmap slotRing(float r) {
        int side = (int) Math.ceil(2 * r + 2 * 12 * dp);
        Bitmap bmp = Bitmap.createBitmap(side, side, Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(bmp);
        float c = side / 2f;
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setStyle(Paint.Style.STROKE);
        if (shadowLevel > 0) {
            p.setStrokeWidth(3 * dp);
            p.setColor(Color.argb(shadowLevel == 2 ? 90 : 60, 0, 0, 0));
            p.setMaskFilter(new BlurMaskFilter(4 * dp, BlurMaskFilter.Blur.NORMAL));
            cv.drawCircle(c, c, r, p);
            p.setMaskFilter(null);
        }
        p.setStrokeWidth(dp);
        p.setColor(0x59000000);
        cv.drawCircle(c, c, r + 1.25f * dp, p);
        p.setStrokeWidth(1.5f * dp);
        p.setColor(SLOT);
        cv.drawCircle(c, c, r, p);
        return bmp;
    }

    /** Pressed: the green parts 15 % brighter (greys, chrome and the face letters' colours stay as they are). */
    private static int lit(int color, boolean pressedLook) {
        if (!pressedLook) return color;
        int r = Color.red(color), g = Color.green(color), bl = Color.blue(color);
        if (g <= r || g <= bl) return color;
        return Color.argb(Color.alpha(color), Math.min(255, Math.round(r * 1.15f)), Math.min(255, Math.round(g * 1.15f)),
                Math.min(255, Math.round(bl * 1.15f)));
    }
    private static int[] lit(int[] colors, boolean pressedLook) {
        int[] out = new int[colors.length];
        for (int i = 0; i < colors.length; ++i) out[i] = lit(colors[i], pressedLook);
        return out;
    }

    private static Paint label(int color, Typeface face, float size, float spacingEm) {
        Paint t = new Paint(Paint.ANTI_ALIAS_FLAG);
        t.setColor(color);
        t.setTypeface(face);
        t.setTextSize(size);
        t.setTextAlign(Paint.Align.CENTER);
        t.setLetterSpacing(spacingEm);
        return t;
    }
    /** Green text and coloured letters: black 40 %, 2 dp blur, 1 dp down. */
    private Paint shaded(Paint t) {
        t.setShadowLayer(2 * dp, 0, dp, 0x66000000);
        return t;
    }
    private static void centerText(Canvas cv, String s, float cx, float cy, Paint t, float maxW) {
        if (t.measureText(s) > maxW) t.setTextScaleX(maxW / t.measureText(s));
        Paint.FontMetrics fm = t.getFontMetrics();
        cv.drawText(s, cx, cy - (fm.ascent + fm.descent) / 2f, t);
    }

    /** One control (its slot ring is a separate picture): LT / RT, LB / RB, LS / RS, MENU, BACK / START, Y X A B. */
    private Bitmap control(Btn b, boolean pressedLook) {
        float r = Math.max(4, b.r);
        float hh = b.shape == SH_PILL ? r / b.pillW : r;  // half height
        float pad = shadowPad() + (b.shape == SH_ORB ? 12 * dp : 0);
        int sw = (int) Math.ceil(2 * r + 2 * pad), sh = (int) Math.ceil(2 * hh + 2 * pad);
        Bitmap bmp = Bitmap.createBitmap(sw, sh, Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(bmp);
        float cx = sw / 2f, cy = sh / 2f;
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        switch (b.shape) {
            case SH_SQUARE: {
                float rad = 0.03f * builtHeight * scale;
                RectF box = new RectF(cx - r, cy - r, cx + r, cy + r);
                shadow(cv, (c2, sp) -> c2.drawRoundRect(box, rad, rad, sp), pressedLook);
                p.setShader(new LinearGradient(0, box.top, 0, box.bottom,
                        lit(new int[] {0xFF2A3A2E, 0xFF0E1610, 0xFF040705}, pressedLook), new float[] {0f, 0.55f, 1f},
                        Shader.TileMode.CLAMP));
                cv.drawRoundRect(box, rad, rad, p);
                // glossy highlight over the top third
                cv.save();
                Path clip = new Path();
                clip.addRoundRect(box, rad, rad, Path.Direction.CW);
                cv.clipPath(clip);
                p.setShader(new LinearGradient(0, box.top, 0, box.top + 2 * r / 3f, 0x59FFFFFF, 0x00FFFFFF,
                        Shader.TileMode.CLAMP));
                cv.drawRect(box.left, box.top, box.right, box.top + 2 * r / 3f, p);
                cv.restore();
                p.setShader(null);
                centerText(cv, b.label, cx, cy, shaded(label(lit(NEON, pressedLook), heavyCondensed(), 2 * r * 0.46f, 0f)),
                        2 * r * 0.8f);
                break;
            }
            case SH_PILL: {
                RectF box = new RectF(cx - r, cy - hh, cx + r, cy + hh);
                shadow(cv, (c2, sp) -> c2.drawRoundRect(box, hh, hh, sp), pressedLook);
                p.setShader(new LinearGradient(0, box.top, 0, box.bottom, lit(0xFF1A221C, pressedLook),
                        lit(0xFF050806, pressedLook), Shader.TileMode.CLAMP));
                cv.drawRoundRect(box, hh, hh, p);
                p.setShader(null);
                p.setStyle(Paint.Style.STROKE);
                p.setStrokeWidth(1.5f * dp);
                p.setColor(SLOT);
                cv.drawRoundRect(box, hh, hh, p);
                centerText(cv, b.label, cx, cy, shaded(label(lit(NEON, pressedLook),
                        Typeface.create(Typeface.DEFAULT, Typeface.BOLD), 2 * hh * 0.48f, 0.15f)), 2 * r * 0.8f);
                break;
            }
            case SH_SMALL: {  // LS / RS: silver chrome ring, dark centre, green text
                shadow(cv, (c2, sp) -> c2.drawCircle(cx, cy, r, sp), pressedLook);
                p.setShader(new android.graphics.SweepGradient(cx, cy,
                        SILVER, null));
                cv.drawCircle(cx, cy, r, p);
                p.setShader(null);
                p.setColor(0xFF050806);
                cv.drawCircle(cx, cy, r * 0.80f, p);
                centerText(cv, b.label, cx, cy, shaded(label(lit(NEON, pressedLook),
                        Typeface.create(Typeface.DEFAULT, Typeface.BOLD), 2 * r * 0.38f, 0f)), 2 * r * 0.7f);
                break;
            }
            case SH_ORB: {  // MENU: emerald glow (stronger while pressed), glossy emerald orb
                p.setColor(pressedLook ? 0xD92ECC71 : 0x992ECC71);
                p.setMaskFilter(new BlurMaskFilter(18 * dp, BlurMaskFilter.Blur.NORMAL));
                cv.drawCircle(cx, cy, r, p);
                p.setMaskFilter(null);
                shadow(cv, (c2, sp) -> c2.drawCircle(cx, cy, r, sp), pressedLook);
                p.setShader(new RadialGradient(cx, cy - r * 0.35f, r * 1.45f,
                        lit(new int[] {0xFFE9FFF0, 0xFF2ECC71, 0xFF0B4D24}, pressedLook), new float[] {0f, 0.5f, 1f},
                        Shader.TileMode.CLAMP));
                cv.drawCircle(cx, cy, r, p);
                // glossy highlight over the top 42 %
                RectF hl = new RectF(cx - r * 0.62f, cy - r * 0.92f, cx + r * 0.62f, cy - r * 0.92f + 2 * r * 0.42f);
                p.setShader(new LinearGradient(0, hl.top, 0, hl.bottom, 0xBFFFFFFF, 0x00FFFFFF, Shader.TileMode.CLAMP));
                cv.drawOval(hl, p);
                p.setShader(null);
                centerText(cv, b.label, cx, cy + r * 0.04f, label(INK, Typeface.create(Typeface.DEFAULT, Typeface.BOLD),
                        2 * r * 0.13f, 0.1f), 2 * r * 0.75f);
                break;
            }
            case SH_FACE: {  // Y X A B: silver chrome rim, dark centre, coloured letter, glossy top
                int[] fc = faceColors(b.id);
                shadow(cv, (c2, sp) -> c2.drawCircle(cx, cy, r, sp), pressedLook);
                p.setShader(new android.graphics.SweepGradient(cx, cy,
                        SILVER, null));
                cv.drawCircle(cx, cy, r, p);
                p.setShader(null);
                p.setColor(0xFF060807);
                cv.drawCircle(cx, cy, r * 0.70f, p);
                Paint lt = label(fc[2], heavy(), 2 * r * 0.46f, 0f);
                lt.setShadowLayer(2 * dp, 0, dp, 0x66000000);
                centerText(cv, b.label, cx, cy, lt, 2 * r);
                // glossy highlight over the top 30 %
                cv.save();
                Path clip = new Path();
                clip.addCircle(cx, cy, r, Path.Direction.CW);
                cv.clipPath(clip);
                p.setShader(new LinearGradient(0, cy - r, 0, cy - r + 2 * r * 0.30f, 0xB3FFFFFF, 0x00FFFFFF,
                        Shader.TileMode.CLAMP));
                cv.drawOval(new RectF(cx - r * 0.8f, cy - r, cx + r * 0.8f, cy - r + 2 * r * 0.34f), p);
                cv.restore();
                p.setShader(null);
                break;
            }
            default: {  // SH_CIRCLE: LT / RT
                shadow(cv, (c2, sp) -> c2.drawCircle(cx, cy, r, sp), pressedLook);
                p.setShader(new RadialGradient(cx, cy - r * 0.3f, r * 1.3f, lit(0xFF1F2A22, pressedLook),
                        lit(0xFF050806, pressedLook), Shader.TileMode.CLAMP));
                cv.drawCircle(cx, cy, r, p);
                p.setShader(null);
                // thin white highlight along the top edge (white 18 %)
                p.setStyle(Paint.Style.STROKE);
                p.setStrokeWidth(2 * dp);
                p.setColor(0x2EFFFFFF);
                cv.drawArc(new RectF(cx - r + dp, cy - r + dp, cx + r - dp, cy + r - dp), 200, 140, false, p);
                p.setStyle(Paint.Style.FILL);
                centerText(cv, b.label, cx, cy, shaded(label(lit(NEON, pressedLook), heavy(), 2 * r * 0.40f, 0f)),
                        2 * r * 0.75f);
                break;
            }
        }
        return bmp;
    }

    /** A D-pad button (half = half its side): dark green gradient, a top highlight and bottom shade, a green arrow. */
    private Bitmap padButton(float half, int dir, boolean pressedLook) {
        float pad = shadowPad();
        int side = (int) Math.ceil(2 * half + 2 * pad);
        Bitmap bmp = Bitmap.createBitmap(side, side, Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(bmp);
        float c = side / 2f, rad = 0.022f * builtHeight * scale;
        RectF box = new RectF(c - half, c - half, c + half, c + half);
        shadow(cv, (c2, sp) -> c2.drawRoundRect(box, rad, rad, sp), pressedLook);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setShader(new LinearGradient(0, box.top, 0, box.bottom, lit(0xFF2A3A2E, pressedLook),
                lit(0xFF0E1610, pressedLook), Shader.TileMode.CLAMP));
        cv.drawRoundRect(box, rad, rad, p);
        p.setShader(null);
        cv.save();
        Path clip = new Path();
        clip.addRoundRect(box, rad, rad, Path.Direction.CW);
        cv.clipPath(clip);
        p.setColor(0x33FFFFFF);  // 2 dp inner highlight at the top (white 20 %)
        cv.drawRect(box.left, box.top, box.right, box.top + 2 * dp, p);
        p.setColor(0x66000000);  // 3 dp darker shade at the bottom
        cv.drawRect(box.left, box.bottom - 3 * dp, box.right, box.bottom, p);
        cv.restore();
        // the arrow
        p.setColor(lit(NEON, pressedLook));
        p.setShadowLayer(2 * dp, 0, dp, 0x66000000);
        float a = half * 0.42f, tx = PAD_DX[dir], ty = PAD_DY[dir];
        Path tri = new Path();
        tri.moveTo(c + tx * a, c + ty * a);
        tri.lineTo(c - tx * a * 0.55f + ty * a, c - ty * a * 0.55f + tx * a);
        tri.lineTo(c - tx * a * 0.55f - ty * a, c - ty * a * 0.55f - tx * a);
        tri.close();
        cv.drawPath(tri, p);
        return bmp;
    }

    /** The D-pad's centre tile: near black, "TAUNT" in green (not a button). */
    private Bitmap padTileBitmap(float half) {
        float pad = shadowPad();
        int side = (int) Math.ceil(2 * half + 2 * pad);
        Bitmap bmp = Bitmap.createBitmap(side, side, Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(bmp);
        float c = side / 2f, rad = 0.022f * builtHeight * scale;
        RectF box = new RectF(c - half, c - half, c + half, c + half);
        shadow(cv, (c2, sp) -> c2.drawRoundRect(box, rad, rad, sp), false);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setColor(0xFF050806);
        cv.drawRoundRect(box, rad, rad, p);
        Paint t = label(NEON, Typeface.create(Typeface.DEFAULT, Typeface.BOLD), 2 * half * 0.17f, 0.1f);
        t.setShadowLayer(3 * dp, 0, dp, 0xCC000000);  // labels over the game: black 80 %
        centerText(cv, "TAUNT", c, c, t, 2 * half * 0.86f);
        return bmp;
    }

    private int stickSide(float r) { return (int) Math.ceil(2 * r + 2 * shadowPad()); }

    /** A stick's base: outer ring (1.5 dp green), silver chrome body, dark inner well with a soft inner shadow, a highlight. */
    private Bitmap stickBaseBitmap(float ring, float body) {
        int side = stickSide(ring);
        Bitmap bmp = Bitmap.createBitmap(side, side, Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(bmp);
        float c = side / 2f;
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        shadow(cv, (c2, sp) -> c2.drawCircle(c, c, body, sp), false);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(dp);
        p.setColor(0x59000000);
        cv.drawCircle(c, c, ring + 1.25f * dp, p);
        p.setStrokeWidth(1.5f * dp);
        p.setColor(0x999DFFAE);  // rgba(157,255,174,.6)
        cv.drawCircle(c, c, ring, p);
        p.setStyle(Paint.Style.FILL);
        p.setShader(new android.graphics.SweepGradient(c, c,
                new int[] {0xFF7D858D, 0xFFFFFFFF, 0xFFA8B0B8, 0xFFF2F5F7, 0xFF7D858D}, null));
        cv.drawCircle(c, c, body, p);
        float well = body * 0.89f;
        p.setShader(new RadialGradient(c, c, well, new int[] {0xFF1A2A1E, 0xFF0D1610, 0xFF070C08},
                new float[] {0f, 0.8f, 1f}, Shader.TileMode.CLAMP));
        cv.drawCircle(c, c, well, p);
        p.setShader(null);
        // soft inner shadow along the well's edge
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(4 * dp);
        p.setColor(0x99000000);
        p.setMaskFilter(new BlurMaskFilter(4 * dp, BlurMaskFilter.Blur.NORMAL));
        cv.save();
        Path wc = new Path();
        wc.addCircle(c, c, well, Path.Direction.CW);
        cv.clipPath(wc);
        cv.drawCircle(c, c, well, p);
        cv.restore();
        p.setMaskFilter(null);
        p.setStyle(Paint.Style.FILL);
        p.setColor(0x99FFFFFF);  // small glossy highlight, top left
        cv.drawOval(new RectF(c - body * 0.62f, c - body * 0.78f, c - body * 0.12f, c - body * 0.48f), p);
        return bmp;
    }

    /** A stick's thumb: emerald radial (#A8FFC0 to #1FBF5A), deeper while running, with a soft shadow. */
    private Bitmap thumbBitmap(float r, boolean runningLook) {
        int side = (int) Math.ceil(2 * r + 2 * 16 * dp);
        Bitmap bmp = Bitmap.createBitmap(side, side, Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(bmp);
        float c = side / 2f;
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        if (shadowLevel > 0) {
            p.setColor(0x4D000000);
            p.setMaskFilter(new BlurMaskFilter(5 * dp, BlurMaskFilter.Blur.NORMAL));
            cv.drawCircle(c, c + 2 * dp, r, p);
            p.setMaskFilter(null);
        }
        p.setShader(new RadialGradient(c - r * 0.2f, c - r * 0.25f, r * 1.25f, 0xFFA8FFC0,
                runningLook ? 0xFF12873F : 0xFF1FBF5A, Shader.TileMode.CLAMP));
        cv.drawCircle(c, c, r, p);
        return bmp;
    }

    /** A red slanted tag (skewed -12 degrees); HIDE / SHOW: gradient and a white stripe on the right edge. */
    private Bitmap tag(String label, float h, boolean hide, boolean hideArrow) {
        Paint t = new Paint(Paint.ANTI_ALIAS_FLAG);
        t.setColor(Color.WHITE);
        t.setTypeface(heavyItalic());
        t.setTextSize(h * 0.55f);
        t.setLetterSpacing(0.05f);
        float slant = (float) (h * Math.tan(Math.toRadians(12)));
        float arrowW = hide ? h * 0.42f : 0f;
        float textW = t.measureText(label);
        float w = textW + arrowW + h * 0.9f + slant;
        float pad = tagPad();
        Bitmap bmp = Bitmap.createBitmap((int) Math.ceil(w + 2 * pad), (int) Math.ceil(h + 2 * pad), Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(bmp);
        Path shape = new Path();
        shape.moveTo(pad + slant, pad); shape.lineTo(pad + w, pad); shape.lineTo(pad + w - slant, pad + h);
        shape.lineTo(pad, pad + h); shape.close();
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setColor(0x99000000);
        p.setMaskFilter(new BlurMaskFilter(5 * dp, BlurMaskFilter.Blur.NORMAL));
        cv.save();
        cv.translate(0, 3 * dp);
        cv.drawPath(shape, p);
        cv.restore();
        p.setMaskFilter(null);
        if (hide) p.setShader(new LinearGradient(pad, 0, pad + w, 0, 0xFFF0162F, 0xFF8E0618, Shader.TileMode.CLAMP));
        else p.setColor(TAG_RED);
        cv.drawPath(shape, p);
        p.setShader(null);
        if (hide) {  // the white stripe along the right edge
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(3 * dp);
            p.setColor(Color.WHITE);
            cv.drawLine(pad + w + 2 * dp, pad, pad + w - slant + 2 * dp, pad + h, p);
            p.setStyle(Paint.Style.FILL);
        }
        Paint.FontMetrics fm = t.getFontMetrics();
        float tx = pad + slant + h * 0.35f, ty = pad + h / 2f - (fm.ascent + fm.descent) / 2f;
        cv.drawText(label, tx, ty, t);
        if (hide) {  // a small triangle: up for HIDE, down for SHOW
            float ax = tx + textW + h * 0.12f, s2 = h * 0.30f, cy = pad + h / 2f;
            Path tri = new Path();
            if (hideArrow) { tri.moveTo(ax, cy + s2 / 2); tri.lineTo(ax + s2, cy + s2 / 2); tri.lineTo(ax + s2, cy - s2 / 2); }
            else { tri.moveTo(ax, cy - s2 / 2); tri.lineTo(ax + s2, cy - s2 / 2); tri.lineTo(ax + s2 / 2, cy + s2 / 2); }
            tri.close();
            p.setColor(Color.WHITE);
            cv.drawPath(tri, p);
        }
        return bmp;
    }
}
