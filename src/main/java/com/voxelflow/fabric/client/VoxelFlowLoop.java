package com.voxelflow.fabric.client;

import com.mojang.blaze3d.platform.Window;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
import org.lwjgl.sdl.SDLClipboard;
import org.lwjgl.sdl.SDLEvents;
import org.lwjgl.sdl.SDLKeyboard;
import org.lwjgl.sdl.SDLMouse;
import org.lwjgl.sdl.SDLScancode;
import org.lwjgl.sdl.SDLVideo;
import org.lwjgl.sdl.SDL_Event;
import org.lwjgl.system.MemoryStack;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

import java.io.File;
import java.nio.ByteBuffer;
import java.nio.FloatBuffer;
import java.nio.IntBuffer;
import java.util.concurrent.locks.LockSupport;

/**
 * Pure Vulkan 1.3 + SDL3 main loop, input dispatcher, and frame pacing.
 */
public final class VoxelFlowLoop {
    private static boolean initialized = false;
    private static long vkWin = 0L;
    private static boolean inWorld = false;
    private static boolean firstMouse = true;
    private static boolean prevRmb = false;
    private static boolean prevMmb = false;
    private static boolean prevV = false;
    private static boolean prevQ = false;
    private static boolean prevLBrack = false;
    private static boolean prevRBrack = false;
    private static boolean prevT = false;
    private static boolean prevSlash = false;
    private static boolean consoleTextStarted = false;
    private static boolean consoleJustOpened = false;
    private static boolean consoleConsumedEsc = false;
    private static final byte[] prevConsoleKeys = new byte[512];
    private static int     repeatSc = 0;
    private static long    repeatNextNs = 0L;
    private static boolean prevTilde = false;
    private static boolean prevEsc = false;
    private static boolean cursorGrabbed = false;
    private static boolean menuWaitRelease = false;
    private static boolean devOpen = false;
    private static boolean invOpen = false;
    private static boolean openedFromWorld = false;
    private static boolean spritesUploaded = false;
    private static boolean prevE = false;
    private static boolean prevInvQ = false;
    private static int     prevInvNum = -1;
    private static boolean quitRequested = false;

    private static float yaw = 0.0f;
    private static float pitch = 15.0f;
    private static long  lastNs = 0L;
    private static long  fpsNs = 0L;
    private static int   fpsFrames = 0;
    private static int   curFps = 60;
    private static long  frameStartNs = 0L;

    private static final int[] CONSOLE_POLL_SCANCODES = {
        SDLScancode.SDL_SCANCODE_A, SDLScancode.SDL_SCANCODE_B, SDLScancode.SDL_SCANCODE_C, SDLScancode.SDL_SCANCODE_D,
        SDLScancode.SDL_SCANCODE_E, SDLScancode.SDL_SCANCODE_F, SDLScancode.SDL_SCANCODE_G, SDLScancode.SDL_SCANCODE_H,
        SDLScancode.SDL_SCANCODE_I, SDLScancode.SDL_SCANCODE_J, SDLScancode.SDL_SCANCODE_K, SDLScancode.SDL_SCANCODE_L,
        SDLScancode.SDL_SCANCODE_M, SDLScancode.SDL_SCANCODE_N, SDLScancode.SDL_SCANCODE_O, SDLScancode.SDL_SCANCODE_P,
        SDLScancode.SDL_SCANCODE_Q, SDLScancode.SDL_SCANCODE_R, SDLScancode.SDL_SCANCODE_S, SDLScancode.SDL_SCANCODE_T,
        SDLScancode.SDL_SCANCODE_U, SDLScancode.SDL_SCANCODE_V, SDLScancode.SDL_SCANCODE_W, SDLScancode.SDL_SCANCODE_X,
        SDLScancode.SDL_SCANCODE_Y, SDLScancode.SDL_SCANCODE_Z,
        SDLScancode.SDL_SCANCODE_1, SDLScancode.SDL_SCANCODE_2, SDLScancode.SDL_SCANCODE_3, SDLScancode.SDL_SCANCODE_4,
        SDLScancode.SDL_SCANCODE_5, SDLScancode.SDL_SCANCODE_6, SDLScancode.SDL_SCANCODE_7, SDLScancode.SDL_SCANCODE_8,
        SDLScancode.SDL_SCANCODE_9, SDLScancode.SDL_SCANCODE_0,
        SDLScancode.SDL_SCANCODE_SPACE, SDLScancode.SDL_SCANCODE_MINUS, SDLScancode.SDL_SCANCODE_EQUALS,
        SDLScancode.SDL_SCANCODE_LEFTBRACKET, SDLScancode.SDL_SCANCODE_RIGHTBRACKET, SDLScancode.SDL_SCANCODE_BACKSLASH,
        SDLScancode.SDL_SCANCODE_SEMICOLON, SDLScancode.SDL_SCANCODE_APOSTROPHE, SDLScancode.SDL_SCANCODE_GRAVE,
        SDLScancode.SDL_SCANCODE_COMMA, SDLScancode.SDL_SCANCODE_PERIOD, SDLScancode.SDL_SCANCODE_SLASH,
        SDLScancode.SDL_SCANCODE_RETURN, SDLScancode.SDL_SCANCODE_KP_ENTER, SDLScancode.SDL_SCANCODE_BACKSPACE,
        SDLScancode.SDL_SCANCODE_DELETE, SDLScancode.SDL_SCANCODE_LEFT, SDLScancode.SDL_SCANCODE_RIGHT,
        SDLScancode.SDL_SCANCODE_HOME, SDLScancode.SDL_SCANCODE_END, SDLScancode.SDL_SCANCODE_UP,
        SDLScancode.SDL_SCANCODE_DOWN, SDLScancode.SDL_SCANCODE_TAB, SDLScancode.SDL_SCANCODE_ESCAPE,
        SDLScancode.SDL_SCANCODE_KP_0, SDLScancode.SDL_SCANCODE_KP_1, SDLScancode.SDL_SCANCODE_KP_2,
        SDLScancode.SDL_SCANCODE_KP_3, SDLScancode.SDL_SCANCODE_KP_4, SDLScancode.SDL_SCANCODE_KP_5,
        SDLScancode.SDL_SCANCODE_KP_6, SDLScancode.SDL_SCANCODE_KP_7, SDLScancode.SDL_SCANCODE_KP_8,
        SDLScancode.SDL_SCANCODE_KP_9, SDLScancode.SDL_SCANCODE_KP_PERIOD, SDLScancode.SDL_SCANCODE_KP_MINUS,
        SDLScancode.SDL_SCANCODE_KP_PLUS, SDLScancode.SDL_SCANCODE_KP_DIVIDE, SDLScancode.SDL_SCANCODE_KP_MULTIPLY
    };

    private VoxelFlowLoop() {}

    private static boolean key(ByteBuffer keys, int scancode) {
        return keys != null && scancode >= 0 && scancode < keys.limit() && keys.get(scancode) != 0;
    }

    private static void snapshotConsoleKeys(ByteBuffer keys) {
        if (keys == null) return;
        int n = Math.min(prevConsoleKeys.length, keys.limit());
        for (int i = 0; i < n; i++) prevConsoleKeys[i] = keys.get(i);
    }

    private static int scancodeToAscii(int sc, boolean shift) {
        if (sc >= SDLScancode.SDL_SCANCODE_A && sc <= SDLScancode.SDL_SCANCODE_Z) {
            return (shift ? 'A' : 'a') + (sc - SDLScancode.SDL_SCANCODE_A);
        }
        if (sc >= SDLScancode.SDL_SCANCODE_1 && sc <= SDLScancode.SDL_SCANCODE_9) {
            final String shifted = "!@#$%^&*(";
            return shift ? shifted.charAt(sc - SDLScancode.SDL_SCANCODE_1)
                         : ('1' + (sc - SDLScancode.SDL_SCANCODE_1));
        }
        if (sc == SDLScancode.SDL_SCANCODE_0) return shift ? ')' : '0';
        if (sc == SDLScancode.SDL_SCANCODE_SPACE) return ' ';
        if (sc == SDLScancode.SDL_SCANCODE_MINUS) return shift ? '_' : '-';
        if (sc == SDLScancode.SDL_SCANCODE_EQUALS) return shift ? '+' : '=';
        if (sc == SDLScancode.SDL_SCANCODE_LEFTBRACKET) return shift ? '{' : '[';
        if (sc == SDLScancode.SDL_SCANCODE_RIGHTBRACKET) return shift ? '}' : ']';
        if (sc == SDLScancode.SDL_SCANCODE_BACKSLASH) return shift ? '|' : '\\';
        if (sc == SDLScancode.SDL_SCANCODE_SEMICOLON) return shift ? ':' : ';';
        if (sc == SDLScancode.SDL_SCANCODE_APOSTROPHE) return shift ? '"' : '\'';
        if (sc == SDLScancode.SDL_SCANCODE_GRAVE) return shift ? '~' : '`';
        if (sc == SDLScancode.SDL_SCANCODE_COMMA) return shift ? '<' : ',';
        if (sc == SDLScancode.SDL_SCANCODE_PERIOD) return shift ? '>' : '.';
        if (sc == SDLScancode.SDL_SCANCODE_SLASH) return shift ? '?' : '/';
        if (sc >= SDLScancode.SDL_SCANCODE_KP_1 && sc <= SDLScancode.SDL_SCANCODE_KP_9) {
            return '1' + (sc - SDLScancode.SDL_SCANCODE_KP_1);
        }
        if (sc == SDLScancode.SDL_SCANCODE_KP_0) return '0';
        if (sc == SDLScancode.SDL_SCANCODE_KP_PERIOD) return '.';
        if (sc == SDLScancode.SDL_SCANCODE_KP_MINUS) return '-';
        if (sc == SDLScancode.SDL_SCANCODE_KP_PLUS) return '+';
        if (sc == SDLScancode.SDL_SCANCODE_KP_DIVIDE) return '/';
        if (sc == SDLScancode.SDL_SCANCODE_KP_MULTIPLY) return '*';
        return 0;
    }

    private static int buildMods(int sdlMod, ByteBuffer keys) {
        int m = 0;
        if ((sdlMod & 0x0003) != 0 || key(keys, SDLScancode.SDL_SCANCODE_LSHIFT) || key(keys, SDLScancode.SDL_SCANCODE_RSHIFT)) {
            m |= 1;
        }
        if ((sdlMod & 0x00C0) != 0 || key(keys, SDLScancode.SDL_SCANCODE_LCTRL) || key(keys, SDLScancode.SDL_SCANCODE_RCTRL)) {
            m |= 2;
        }
        if ((sdlMod & 0x0300) != 0 || key(keys, SDLScancode.SDL_SCANCODE_LALT) || key(keys, SDLScancode.SDL_SCANCODE_RALT)) {
            m |= 4;
        }
        return m;
    }

    private static void setGrabbed(long win, boolean grab) {
        if (cursorGrabbed != grab) {
            cursorGrabbed = grab;
            SDLMouse.SDL_SetWindowRelativeMouseMode(win, grab);
            firstMouse = true;
        }
    }

    private static void openConsole(long win, byte prefixChar, ByteBuffer keys) {
        /* 1. Release pointer grab & ensure X11/i3wm focus BEFORE starting SDL3 text input */
        setGrabbed(win, false);
        SDLVideo.SDL_RaiseWindow(win);
        VoxelFlowNative.consoleToggle(1, prefixChar);
        SDLKeyboard.SDL_StartTextInput(win);
        consoleTextStarted = true;
        consoleJustOpened = true;
        repeatSc = 0;
        firstMouse = true;
        snapshotConsoleKeys(keys);
    }

    private static void closeConsole(long win) {
        if (VoxelFlowNative.consoleIsOpen()) {
            VoxelFlowNative.consoleToggle(0, (byte) 0);
        }
        if (consoleTextStarted) {
            SDLKeyboard.SDL_StopTextInput(win);
            consoleTextStarted = false;
        }
        consoleJustOpened = false;
        repeatSc = 0;
        firstMouse = true;
        if (inWorld && !devOpen && !invOpen) {
            setGrabbed(win, true);
        }
    }

    private static void dispatchConsoleScancode(int sc, int mods, boolean gotTextInput) {
        boolean ctrl = (mods & 2) != 0;
        boolean alt = (mods & 4) != 0;
        boolean shift = (mods & 1) != 0;

        if (ctrl && !alt) {
            if (sc == SDLScancode.SDL_SCANCODE_A) {
                VoxelFlowNative.consoleInputEvent(2, 12, mods);
                return;
            } else if (sc == SDLScancode.SDL_SCANCODE_C) {
                String s = VoxelFlowNative.consoleCopySelection(false);
                if (!s.isEmpty()) SDLClipboard.SDL_SetClipboardText(s);
                return;
            } else if (sc == SDLScancode.SDL_SCANCODE_X) {
                String s = VoxelFlowNative.consoleCopySelection(true);
                if (!s.isEmpty()) SDLClipboard.SDL_SetClipboardText(s);
                return;
            } else if (sc == SDLScancode.SDL_SCANCODE_V) {
                String s = SDLClipboard.SDL_GetClipboardText();
                if (s != null && !s.isEmpty()) VoxelFlowNative.consolePasteText(s);
                return;
            }
        }

        int k = 0;
        if (sc == SDLScancode.SDL_SCANCODE_RETURN || sc == SDLScancode.SDL_SCANCODE_KP_ENTER) k = 1;
        else if (sc == SDLScancode.SDL_SCANCODE_BACKSPACE) k = 2;
        else if (sc == SDLScancode.SDL_SCANCODE_DELETE)    k = 3;
        else if (sc == SDLScancode.SDL_SCANCODE_LEFT)      k = 4;
        else if (sc == SDLScancode.SDL_SCANCODE_RIGHT)     k = 5;
        else if (sc == SDLScancode.SDL_SCANCODE_HOME)      k = 6;
        else if (sc == SDLScancode.SDL_SCANCODE_END)       k = 7;
        else if (sc == SDLScancode.SDL_SCANCODE_UP)        k = 8;
        else if (sc == SDLScancode.SDL_SCANCODE_DOWN)      k = 9;
        else if (sc == SDLScancode.SDL_SCANCODE_TAB)       k = 10;
        else if (sc == SDLScancode.SDL_SCANCODE_ESCAPE)    k = 11;

        if (k != 0) {
            if (k == 11) consoleConsumedEsc = true;
            VoxelFlowNative.consoleInputEvent(2, k, mods);
        } else if (!gotTextInput && !ctrl && !alt && !consoleJustOpened) {
            int ch = scancodeToAscii(sc, shift);
            if (ch != 0) VoxelFlowNative.consoleInputEvent(1, ch, mods);
        }
    }

    public static void onRunTick(Minecraft mc, Window vanillaWindow, File gameDirectory, Runnable stopGame, CallbackInfo ci) {
        if (!VoxelFlowAtlasCache.isAtlasReady()) {
            return; /* Let vanilla finish loading resource packs first */
        }

        long vanillaWin = vanillaWindow.handle();
        if (!initialized) {
            SDLVideo.SDL_HideWindow(vanillaWin);
            long created = SDLVideo.SDL_CreateWindow(
                    "VoxelFlow 26.3 (Vulkan 1.3)",
                    1280, 720,
                    SDLVideo.SDL_WINDOW_VULKAN | SDLVideo.SDL_WINDOW_RESIZABLE
            );
            vkWin = (created != 0L) ? created : vanillaWin;
            if (created != 0L) {
                VoxelFlowNative.vkInit(created, 1280, 720);
            }
            SDLMouse.SDL_SetWindowRelativeMouseMode(vkWin, false);
            cursorGrabbed = false;
            VoxelFlowNative.menuSetUiCfgPath(gameDirectory.toPath().resolve("voxelflow_ui.cfg").toAbsolutePath().toString());
            VoxelFlowTextures.uploadMcDirtBg(mc);
            initialized = true;
            lastNs = System.nanoTime();
        }
        long win = vkWin;

        float mxPos, myPos, relDx, relDy;
        int winW, winH, fbW, fbH, mouseMask;

        int[] kdSc = new int[32];
        int[] kdMod = new int[32];
        int kdCount = 0;
        boolean gotTextInput = false;
        boolean conOpenAtPoll = inWorld && VoxelFlowNative.consoleIsOpen();

        try (MemoryStack stack = MemoryStack.stackPush()) {
            SDL_Event ev = SDL_Event.malloc(stack);
            while (SDLEvents.SDL_PollEvent(ev)) {
                int type = ev.type();
                if (type == SDLEvents.SDL_EVENT_QUIT || type == SDLEvents.SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    quitRequested = true;
                } else if (type == SDLEvents.SDL_EVENT_MOUSE_WHEEL) {
                    float dy = ev.wheel().y();
                    if (!inWorld || devOpen || invOpen) {
                        VoxelFlowNative.menuAddScroll(dy);
                    } else if (dy > 0.0f) {
                        VoxelFlowNative.stoneScrollSlot(-1);
                    } else if (dy < 0.0f) {
                        VoxelFlowNative.stoneScrollSlot(1);
                    }
                } else if (conOpenAtPoll) {
                    if (type == SDLEvents.SDL_EVENT_TEXT_INPUT) {
                        if (!consoleJustOpened) {
                            String txt = ev.text().textString();
                            if (txt != null && !txt.isEmpty()) {
                                int textMods = buildMods(0, SDLKeyboard.SDL_GetKeyboardState());
                                for (int i = 0; i < txt.length(); ) {
                                    int cp = txt.codePointAt(i);
                                    if (cp >= 32 && cp != 127) {
                                        VoxelFlowNative.consoleInputEvent(1, cp, textMods);
                                        gotTextInput = true;
                                    }
                                    i += Character.charCount(cp);
                                }
                            }
                        }
                    } else if (type == SDLEvents.SDL_EVENT_KEY_DOWN) {
                        if (kdCount < kdSc.length) {
                            kdSc[kdCount] = ev.key().scancode();
                            kdMod[kdCount] = ev.key().mod() & 0xFFFF;
                            kdCount++;
                        }
                    }
                }
            }

            FloatBuffer mxBuf = stack.mallocFloat(1);
            FloatBuffer myBuf = stack.mallocFloat(1);
            FloatBuffer dxBuf = stack.mallocFloat(1);
            FloatBuffer dyBuf = stack.mallocFloat(1);
            IntBuffer wwBuf = stack.mallocInt(1);
            IntBuffer whBuf = stack.mallocInt(1);
            IntBuffer fwBuf = stack.mallocInt(1);
            IntBuffer fhBuf = stack.mallocInt(1);

            mouseMask = SDLMouse.SDL_GetMouseState(mxBuf, myBuf);
            SDLMouse.SDL_GetRelativeMouseState(dxBuf, dyBuf);
            SDLVideo.SDL_GetWindowSize(win, wwBuf, whBuf);
            SDLVideo.SDL_GetWindowSizeInPixels(win, fwBuf, fhBuf);

            mxPos = mxBuf.get(0);
            myPos = myBuf.get(0);
            relDx = dxBuf.get(0);
            relDy = dyBuf.get(0);
            winW = Math.max(1, wwBuf.get(0));
            winH = Math.max(1, whBuf.get(0));
            fbW  = Math.max(1, fwBuf.get(0));
            fbH  = Math.max(1, fhBuf.get(0));
        }

        ByteBuffer keys = SDLKeyboard.SDL_GetKeyboardState();

        /* Pass 2: SDL_EVENT_KEY_DOWN (+ US-QWERTY fallback on X11 non-Latin / SDL3 #14638) */
        if (conOpenAtPoll) {
            if (kdCount > 0) {
                for (int i = 0; i < kdCount; i++) {
                    int mods = buildMods(kdMod[i], keys);
                    dispatchConsoleScancode(kdSc[i], mods, gotTextInput);
                }
            } else if (!gotTextInput) {
                /* Pass 3: SDL_GetKeyboardState edge + key-repeat fallback if event queue was starved */
                long nowNs = System.nanoTime();
                int mods = buildMods(0, keys);
                for (int sc : CONSOLE_POLL_SCANCODES) {
                    boolean down = key(keys, sc);
                    boolean wasDown = (sc < prevConsoleKeys.length && prevConsoleKeys[sc] != 0);
                    if (down && !wasDown) {
                        dispatchConsoleScancode(sc, mods, false);
                        repeatSc = sc;
                        repeatNextNs = nowNs + 420_000_000L;
                    }
                }
                if (repeatSc != 0) {
                    if (!key(keys, repeatSc)) {
                        repeatSc = 0;
                    } else if (nowNs >= repeatNextNs) {
                        dispatchConsoleScancode(repeatSc, mods, false);
                        repeatNextNs = nowNs + 42_000_000L;
                    }
                }
            }
            snapshotConsoleKeys(keys);
            consoleJustOpened = false;
            if (!VoxelFlowNative.consoleIsOpen()) {
                closeConsole(win);
            }
        }

        if (quitRequested || vanillaWindow.shouldClose()) {
            System.out.println("[VoxelFlow][Loop] stop(): window close requested");
            VoxelFlowNative.stoneSave();
            VoxelFlowNative.vkShutdown();
            stopGame.run();
            ci.cancel();
            return;
        }

        float mx = mxPos * ((float) fbW / (float) winW);
        float my = myPos * ((float) fbH / (float) winH);
        boolean lmbNow = (mouseMask & SDLMouse.SDL_BUTTON_LMASK) != 0;
        boolean rmbNow = (mouseMask & SDLMouse.SDL_BUTTON_RMASK) != 0;
        boolean mmbNow = (mouseMask & SDLMouse.SDL_BUTTON_MMASK) != 0;

        if (!inWorld) {
            tickMainMenu(mc, gameDirectory, stopGame, win, fbW, fbH, mx, my, lmbNow, keys);
        } else {
            boolean exited = tickWorld(win, fbW, fbH, mx, my, relDx, relDy, lmbNow, rmbNow, mmbNow, keys);
            if (exited) {
                ci.cancel();
                return;
            }
        }

        if (inWorld && VoxelFlowNative.vkIsActive()) {
            VoxelFlowNative.vkEndWorldFrame();
        }
        paceFrame();
        ci.cancel();
    }

    private static void tickMainMenu(Minecraft mc, File gameDirectory, Runnable stopGame,
                                     long win, int fbW, int fbH, float mx, float my,
                                     boolean lmbNow, ByteBuffer keys) {
        setGrabbed(win, false);
        int rawDown = lmbNow ? 1 : 0;
        if (menuWaitRelease) {
            if (rawDown == 0) menuWaitRelease = false;
            rawDown = 0;
        }
        int action = VoxelFlowNative.menuRenderMainMenu(fbW, fbH, mx, my, rawDown);
        if (key(keys, SDLScancode.SDL_SCANCODE_RETURN)) action = 2;

        if (action == 1) {
            System.out.println("[VoxelFlow][Loop] stop(): menu action == 1");
            VoxelFlowNative.stoneSave();
            VoxelFlowNative.vkShutdown();
            stopGame.run();
        } else if (action == 2) {
            String savePath = gameDirectory.toPath().resolve("voxelflow_stone_world.bin").toAbsolutePath().toString();
            VoxelFlowNative.stoneInit(1, 2, 0, savePath);
            if (!spritesUploaded) {
                VoxelFlowTextures.uploadMcBlockSprites(mc);
                spritesUploaded = true;
            }
            int[] stages = new int[10];
            for (int i = 0; i < 10; i++) stages[i] = 3 + i;
            VoxelFlowNative.stoneSetDestroyStages(stages);
            VoxelFlowNative.stoneSetExtraTex(13, 14);
            VoxelFlowTextures.uploadMcSkyTextures(mc);
            inWorld = true;
            firstMouse = true;
            prevRmb = false;
            lastNs = System.nanoTime();
            setGrabbed(win, true);
        }
    }

    private static boolean tickWorld(long win, int fbW, int fbH, float mx, float my,
                                     float relDx, float relDy, boolean lmbNow, boolean rmbNow,
                                     boolean mmbNow, ByteBuffer keys) {
        boolean focused = (SDLVideo.SDL_GetWindowFlags(win) & SDLVideo.SDL_WINDOW_INPUT_FOCUS) != 0L;
        if (!focused) {
            setGrabbed(win, false);
            firstMouse = true;
            return false;
        }

        boolean conOpen = VoxelFlowNative.consoleIsOpen();
        if (conOpen && !consoleTextStarted) {
            setGrabbed(win, false);
            SDLVideo.SDL_RaiseWindow(win);
            SDLKeyboard.SDL_StartTextInput(win);
            consoleTextStarted = true;
            snapshotConsoleKeys(keys);
        } else if (!conOpen && consoleTextStarted) {
            closeConsole(win);
        }

        boolean escDown = key(keys, SDLScancode.SDL_SCANCODE_ESCAPE);
        boolean escEdge = escDown && !prevEsc;
        prevEsc = escDown;
        if (consoleConsumedEsc) {
            consoleConsumedEsc = false;
            escEdge = false;
        }
        if (escEdge) {
            if (conOpen) {
                closeConsole(win);
                conOpen = false;
            } else if (invOpen) {
                invOpen = false;
                openedFromWorld = false;
                VoxelFlowNative.stoneCloseContainer();
            } else if (devOpen) {
                devOpen = false;
            } else {
                VoxelFlowNative.stoneSave();
                inWorld = false;
                setGrabbed(win, false);
                return true;
            }
        }

        boolean eDown = key(keys, SDLScancode.SDL_SCANCODE_E);
        if (eDown && !prevE && !devOpen && !conOpen) {
            invOpen = !invOpen;
            if (!invOpen) VoxelFlowNative.stoneCloseContainer();
            firstMouse = true;
        }
        prevE = eDown;

        boolean tildeDown = key(keys, SDLScancode.SDL_SCANCODE_GRAVE);
        if (tildeDown && !prevTilde && !conOpen) {
            devOpen = !devOpen;
            firstMouse = true;
        }
        prevTilde = tildeDown;

        boolean tDown = key(keys, SDLScancode.SDL_SCANCODE_T);
        boolean slashDown = key(keys, SDLScancode.SDL_SCANCODE_SLASH);
        if (!devOpen && !invOpen && !conOpen) {
            if (tDown && !prevT) {
                openConsole(win, (byte) 0, keys);
                conOpen = true;
            } else if (slashDown && !prevSlash) {
                openConsole(win, (byte) '/', keys);
                conOpen = true;
            }
        }
        prevT = tDown;
        prevSlash = slashDown;

        long now = System.nanoTime();
        float dt = Math.min(0.05f, Math.max(0.0005f, (now - lastNs) * 1e-9f));
        lastNs = now;

        int rDist = 16;
        if (devOpen || invOpen || conOpen) {
            setGrabbed(win, false);
            VoxelFlowNative.stoneStep(dt, 0.0f, 0.0f, 0, 0, 0, 0, yaw, pitch, rDist);
        } else {
            setGrabbed(win, true);
            if (firstMouse) {
                firstMouse = false;
            } else {
                yaw += relDx * 0.14f;
                pitch += relDy * 0.14f;
                if (pitch > 89.0f) pitch = 89.0f;
                if (pitch < -89.0f) pitch = -89.0f;
            }

            for (int k = 0; k < 9; k++) {
                if (key(keys, SDLScancode.SDL_SCANCODE_1 + k)) VoxelFlowNative.stoneSelect(k + 1);
            }

            VoxelFlowNative.stoneMineHold(lmbNow ? 1 : 0, dt);
            if (rmbNow && !prevRmb) {
                VoxelFlowNative.stonePlace();
                if (VoxelFlowNative.stoneHasOpenContainer()) {
                    invOpen = true;
                    openedFromWorld = true;
                    firstMouse = true;
                    setGrabbed(win, false);
                }
            }
            if (mmbNow && !prevMmb) VoxelFlowNative.stonePickBlock();
            prevRmb = rmbNow;
            prevMmb = mmbNow;

            float fwd = 0.0f, strafe = 0.0f;
            if (key(keys, SDLScancode.SDL_SCANCODE_W)) fwd += 1.0f;
            if (key(keys, SDLScancode.SDL_SCANCODE_S)) fwd -= 1.0f;
            if (key(keys, SDLScancode.SDL_SCANCODE_D)) strafe += 1.0f;
            if (key(keys, SDLScancode.SDL_SCANCODE_A)) strafe -= 1.0f;
            int up   = key(keys, SDLScancode.SDL_SCANCODE_SPACE) ? 1 : 0;
            int down = key(keys, SDLScancode.SDL_SCANCODE_LSHIFT) ? 1 : 0;
            int fast = key(keys, SDLScancode.SDL_SCANCODE_LCTRL) ? 1 : 0;
            boolean vDown = key(keys, SDLScancode.SDL_SCANCODE_V);
            boolean qDown = key(keys, SDLScancode.SDL_SCANCODE_Q);
            int toggleFly = (vDown && !prevV) ? 1 : 0;
            if (qDown && !prevQ) VoxelFlowNative.stoneThrowItem(yaw, pitch);
            boolean lbDown = key(keys, SDLScancode.SDL_SCANCODE_LEFTBRACKET);
            boolean rbDown = key(keys, SDLScancode.SDL_SCANCODE_RIGHTBRACKET);
            if (lbDown && !prevLBrack) VoxelFlowNative.stoneCycleSlotBlock(-1);
            if (rbDown && !prevRBrack) VoxelFlowNative.stoneCycleSlotBlock(1);
            prevLBrack = lbDown;
            prevRBrack = rbDown;
            prevV = vDown;
            prevQ = qDown;

            VoxelFlowNative.stoneStep(dt, fwd, strafe, up, down, fast, toggleFly, yaw, pitch, rDist);
        }

        fpsFrames++;
        if (fpsNs == 0L) fpsNs = now;
        if (now - fpsNs >= 1_000_000_000L) {
            curFps = fpsFrames;
            fpsFrames = 0;
            fpsNs = now;
        }

        VoxelFlowNative.stoneSetBlur((devOpen || invOpen) ? 1.0f : 0.0f);
        VoxelFlowNative.stoneDraw(fbW, fbH, yaw, pitch, rDist);
        VoxelFlowNative.stoneDrawHud(fbW, fbH, curFps);
        if (conOpen) {
            VoxelFlowNative.menuDrawConsole(fbW, fbH);
        }

        if (devOpen || invOpen) {
            int lmb = lmbNow ? 1 : 0;
            int rmb = rmbNow ? 1 : 0;
            if (devOpen) {
                VoxelFlowNative.menuDrawDevTilde(fbW, fbH, mx, my, lmb);
            } else {
                int shift = (key(keys, SDLScancode.SDL_SCANCODE_LSHIFT) ||
                             key(keys, SDLScancode.SDL_SCANCODE_RSHIFT)) ? 1 : 0;
                int ctrl  = (key(keys, SDLScancode.SDL_SCANCODE_LCTRL) ||
                             key(keys, SDLScancode.SDL_SCANCODE_RCTRL)) ? 1 : 0;
                boolean qNow = key(keys, SDLScancode.SDL_SCANCODE_Q);
                int qEdge = (qNow && !prevInvQ) ? 1 : 0;
                prevInvQ = qNow;
                int numNow = -1;
                for (int k = 0; k < 9; k++) {
                    if (key(keys, SDLScancode.SDL_SCANCODE_1 + k)) { numNow = k; break; }
                }
                int key1to9 = (numNow >= 0 && numNow != prevInvNum) ? numNow : -1;
                prevInvNum = numNow;
                VoxelFlowNative.menuDrawInventory(fbW, fbH, mx, my, lmb, rmb, shift, ctrl, qEdge, key1to9);
                if (openedFromWorld && !VoxelFlowNative.stoneHasOpenContainer()) {
                    invOpen = false;
                    openedFromWorld = false;
                    firstMouse = true;
                }
            }
        }
        return false;
    }

    private static void paceFrame() {
        int fpsCap = VoxelFlowNative.menuGetFpsLimit();
        if (fpsCap > 0) {
            long targetNs = 1_000_000_000L / (long) fpsCap;
            long nowNs = System.nanoTime();
            if (frameStartNs != 0L) {
                long rem = targetNs - (nowNs - frameStartNs);
                if (rem > 1_500_000L) {
                    LockSupport.parkNanos(rem - 1_000_000L);
                }
                while (System.nanoTime() - frameStartNs < targetNs) {
                    Thread.onSpinWait();
                }
            }
            frameStartNs = System.nanoTime();
        } else {
            frameStartNs = 0L;
        }
    }
}
