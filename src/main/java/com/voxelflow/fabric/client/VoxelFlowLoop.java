package com.voxelflow.fabric.client;

import com.mojang.blaze3d.platform.Window;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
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

    private VoxelFlowLoop() {}

    private static boolean key(ByteBuffer keys, int scancode) {
        return keys != null && scancode >= 0 && scancode < keys.limit() && keys.get(scancode) != 0;
    }

    private static void setGrabbed(long win, boolean grab) {
        if (cursorGrabbed != grab) {
            cursorGrabbed = grab;
            SDLMouse.SDL_SetWindowRelativeMouseMode(win, grab);
            firstMouse = true;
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

        if (quitRequested || vanillaWindow.shouldClose()) {
            System.out.println("[VoxelFlow][Loop] stop(): window close requested");
            VoxelFlowNative.stoneSave();
            VoxelFlowNative.vkShutdown();
            stopGame.run();
            ci.cancel();
            return;
        }

        ByteBuffer keys = SDLKeyboard.SDL_GetKeyboardState();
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

        boolean escDown = key(keys, SDLScancode.SDL_SCANCODE_ESCAPE);
        boolean escEdge = escDown && !prevEsc;
        prevEsc = escDown;
        if (escEdge) {
            if (invOpen) {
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
        if (eDown && !prevE && !devOpen) {
            invOpen = !invOpen;
            if (!invOpen) VoxelFlowNative.stoneCloseContainer();
            firstMouse = true;
        }
        prevE = eDown;

        boolean tildeDown = key(keys, SDLScancode.SDL_SCANCODE_GRAVE);
        if (tildeDown && !prevTilde) {
            devOpen = !devOpen;
            firstMouse = true;
        }
        prevTilde = tildeDown;

        long now = System.nanoTime();
        float dt = Math.min(0.05f, Math.max(0.0005f, (now - lastNs) * 1e-9f));
        lastNs = now;

        int rDist = 16;
        if (devOpen || invOpen) {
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
